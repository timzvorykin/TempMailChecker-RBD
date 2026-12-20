#include "pch.h"
#include "RedDbManager.h"

CRedDbManager::CRedDbManager() : m_dbHandle(0L) {
    memset(m_status, 0, sizeof(m_status));
}

CRedDbManager::~CRedDbManager() {
    Disconnect();
}

std::string CRedDbManager::ToUtf8(const CString& str) {
    if (str.IsEmpty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, str, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return "";
    std::string res(len - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, str, -1, &res[0], len, nullptr, nullptr);
    return res;
}

CString CRedDbManager::FromUtf8(const char* utf8Str, int len) {
    if (!utf8Str) return _T("");
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8Str, len, nullptr, 0);
    if (wlen <= 0) return _T("");
    CString res;
    LPWSTR buf = res.GetBuffer(wlen + 1);
    MultiByteToWideChar(CP_UTF8, 0, utf8Str, len, buf, wlen);
    if (len != -1) buf[wlen] = L'\0';
    res.ReleaseBuffer();
    return res;
}

CString CRedDbManager::GetLastFbError() const {
    char msg[1024] = { 0 };
    const ISC_STATUS* pVector = m_status;
    CString fullMsg;
    while (fb_interpret(msg, sizeof(msg), &pVector)) {
        fullMsg += FromUtf8(msg) + _T("\n");
    }
    return fullMsg.IsEmpty() ? _T("Ошибка СУБД Ред База Данных") : fullMsg;
}

std::string CRedDbManager::ComputeSha256Hex(const std::string& input) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    DWORD cbHashObject = 0, cbData = 0, cbHash = 0;

    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
        return "";

    BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, (PBYTE)&cbHashObject, sizeof(DWORD), &cbData, 0);
    BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, (PBYTE)&cbHash, sizeof(DWORD), &cbData, 0);

    std::vector<BYTE> hashObject(cbHashObject);
    std::vector<BYTE> hash(cbHash);

    BCryptCreateHash(hAlg, &hHash, hashObject.data(), cbHashObject, nullptr, 0, 0);
    BCryptHashData(hHash, (PBYTE)input.data(), (ULONG)input.size(), 0);
    BCryptFinishHash(hHash, hash.data(), cbHash, 0);

    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);

    std::ostringstream oss;
    for (BYTE b : hash) {
        oss << std::hex << std::setw(2) << std::setfill('0') << (int)b;
    }
    return oss.str();
}
bool CRedDbManager::ConnectOrCreate(const std::string& connStr, const std::string& dbUser,
    const std::string& dbPass, const CString& initSqlPath, CString& outError) {
    Disconnect();

    char dpb[256];
    char* p = dpb;
    *p++ = isc_dpb_version1;
    *p++ = isc_dpb_user_name; *p++ = (char)dbUser.length(); memcpy(p, dbUser.c_str(), dbUser.length()); p += dbUser.length();
    *p++ = isc_dpb_password;  *p++ = (char)dbPass.length(); memcpy(p, dbPass.c_str(), dbPass.length()); p += dbPass.length();
    std::string charset = "UTF8";
    *p++ = isc_dpb_lc_ctype;  *p++ = (char)charset.length(); memcpy(p, charset.c_str(), charset.length()); p += charset.length();
    short dpbLen = (short)(p - dpb);
    if (isc_attach_database(m_status, (short)connStr.length(), connStr.c_str(), &m_dbHandle, dpbLen, dpb) == 0) {
        return true;
    }

    isc_tr_handle tr = 0L;
    std::string createSql = "CREATE DATABASE '" + connStr + "' USER '" + dbUser +
        "' PASSWORD '" + dbPass + "' PAGE_SIZE 8192 DEFAULT CHARACTER SET UTF8";

    if (isc_dsql_execute_immediate(m_status, &m_dbHandle, &tr, 0, createSql.c_str(), 3, nullptr) != 0) {
        outError = GetLastFbError();
        m_dbHandle = 0L;
        return false;
    }

    if (!InitializeSchemaFromSqlFile(initSqlPath, outError)) {
        return false;
    }

    std::string adminSalt = "0123456789abcdef0123456789abcdef";
    std::string adminHash = ComputeSha256Hex(dbPass + adminSalt);
    ExecuteSimpleDml("UPDATE USERS SET PASSWORD_HASH = '" + adminHash + "' WHERE USERNAME = 'admin'", outError);

    ExecuteSimpleDml(
        "CREATE OR ALTER TRIGGER TRG_DOMAINS_BIU FOR DOMAINS ACTIVE BEFORE INSERT OR UPDATE POSITION 0 "
        "AS BEGIN NEW.DOMAIN_NAME = LOWER(TRIM(NEW.DOMAIN_NAME)); END", outError);

    ExecuteSimpleDml(
        "CREATE OR ALTER TRIGGER TRG_USERS_LOCKOUT FOR USERS ACTIVE BEFORE UPDATE OF FAILED_ATTEMPTS POSITION 0 "
        "AS BEGIN IF (NEW.FAILED_ATTEMPTS >= 5) THEN NEW.IS_ACTIVE = 0; END", outError);

    return true;
}

bool CRedDbManager::InitializeSchemaFromSqlFile(const CString& sqlPath, CString& outError) {
    CT2CA pathAnsi(sqlPath);
    std::ifstream file((const char*)pathAnsi);
    if (!file.is_open()) {
        outError = _T("Не найден скрипт инициализации БД: ") + sqlPath;
        return false;
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string content = buffer.str();

    if (content.size() >= 3 && (unsigned char)content[0] == 0xEF &&
        (unsigned char)content[1] == 0xBB && (unsigned char)content[2] == 0xBF) {
        content = content.substr(3);
    }

    size_t pos = 0;
    while (pos < content.size()) {
        size_t nextSemi = content.find(';', pos);
        if (nextSemi == std::string::npos) break;
        std::string stmt = content.substr(pos, nextSemi - pos);
        pos = nextSemi + 1;

        size_t first = stmt.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) continue;
        stmt = stmt.substr(first);

        if (!ExecuteSimpleDml(stmt, outError)) {
            return false;
        }
    }
    return true;
}

void CRedDbManager::Disconnect() {
    if (m_dbHandle != 0L) {
        isc_detach_database(m_status, &m_dbHandle);
        m_dbHandle = 0L;
    }
}

bool CRedDbManager::ExecuteSimpleDml(const std::string& sql, CString& outError) {
    isc_tr_handle tr = 0L;
    if (isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr)) {
        outError = GetLastFbError();
        return false;
    }
    if (isc_dsql_execute_immediate(m_status, &m_dbHandle, &tr, 0, sql.c_str(), 3, nullptr)) {
        outError = GetLastFbError();
        isc_rollback_transaction(m_status, &tr);
        return false;
    }
    isc_commit_transaction(m_status, &tr);
    return true;
}
bool CRedDbManager::AuthenticateUser(const CString& username, const CString& password, UserSession& outSession, CString& outError) {
    if (!IsConnected()) { outError = _T("Нет соединения с БД."); return false; }

    std::string uUtf8 = ToUtf8(username);
    std::string safeUser;
    for (char c : uUtf8) safeUser += (c == '\'') ? "''" : std::string(1, c);

    isc_tr_handle tr = 0L;
    isc_stmt_handle stmt = 0L;
    isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr);
    isc_dsql_allocate_statement(m_status, &m_dbHandle, &stmt);

    std::string sql =
        "SELECT ID, PASSWORD_HASH, PASSWORD_SALT, COALESCE(FULL_NAME, USERNAME), IS_ACTIVE, FAILED_ATTEMPTS "
        "FROM USERS WHERE USERNAME = '" + safeUser + "'";

    XSQLDA* sqlda = (XSQLDA*)malloc(XSQLDA_LENGTH(6));
    sqlda->version = 1; sqlda->sqln = 6;
    if (isc_dsql_prepare(m_status, &tr, &stmt, 0, sql.c_str(), 3, sqlda)) {
        outError = GetLastFbError(); free(sqlda);
        isc_dsql_free_statement(m_status, &stmt, DSQL_drop); isc_rollback_transaction(m_status, &tr);
        return false;
    }

    int userId = 0; char hashBuf[1024] = { 0 }, saltBuf[1024] = { 0 }, nameBuf[1024] = { 0 };
    short isActive = 0, failedAttempts = 0, ind[6] = { 0 };

    sqlda->sqlvar[0].sqldata = (char*)&userId;         sqlda->sqlvar[0].sqltype = SQL_LONG + 1;  sqlda->sqlvar[0].sqlind = &ind[0];
    sqlda->sqlvar[1].sqldata = hashBuf;                sqlda->sqlvar[1].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[1].sqlind = &ind[1];
    sqlda->sqlvar[2].sqldata = saltBuf;                sqlda->sqlvar[2].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[2].sqlind = &ind[2];
    sqlda->sqlvar[3].sqldata = nameBuf;                sqlda->sqlvar[3].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[3].sqlind = &ind[3];
    sqlda->sqlvar[4].sqldata = (char*)&isActive;       sqlda->sqlvar[4].sqltype = SQL_SHORT + 1; sqlda->sqlvar[4].sqlind = &ind[4];
    sqlda->sqlvar[5].sqldata = (char*)&failedAttempts; sqlda->sqlvar[5].sqltype = SQL_SHORT + 1; sqlda->sqlvar[5].sqlind = &ind[5];

    if (sqlda->sqlvar[1].sqllen > 1000) sqlda->sqlvar[1].sqllen = 1000;
    if (sqlda->sqlvar[2].sqllen > 1000) sqlda->sqlvar[2].sqllen = 1000;
    if (sqlda->sqlvar[3].sqllen > 1000) sqlda->sqlvar[3].sqllen = 1000;

    isc_dsql_execute(m_status, &tr, &stmt, 1, nullptr);
    ISC_STATUS fetchStat = isc_dsql_fetch(m_status, &stmt, 1, sqlda);
    int nameLen = sqlda->sqlvar[3].sqllen;

    free(sqlda);
    isc_dsql_free_statement(m_status, &stmt, DSQL_drop);
    isc_commit_transaction(m_status, &tr);

    if (fetchStat != 0) { outError = _T("Пользователь не найден."); return false; }
    if (isActive == 0) { outError = _T("Учётная запись заблокирована (превышено число попыток входа)."); return false; }

    std::string dbHash(hashBuf);
    size_t hEnd = dbHash.find_last_not_of(" \r\n\t");
    if (hEnd != std::string::npos) dbHash.erase(hEnd + 1); else dbHash.clear();

    std::string dbSalt(saltBuf);
    size_t sEnd = dbSalt.find_last_not_of(" \r\n\t");
    if (sEnd != std::string::npos) dbSalt.erase(sEnd + 1); else dbSalt.clear();

    std::string computed = ComputeSha256Hex(ToUtf8(password) + dbSalt);

    if (dbHash == "INIT_ON_FIRST_LOGIN" && !password.IsEmpty()) {
        CString dummy;
        ExecuteSimpleDml("UPDATE USERS SET PASSWORD_HASH = '" + computed + "' WHERE ID = " + std::to_string(userId), dummy);
        dbHash = computed;
    }

    if (computed != dbHash) {
        int newAttempts = failedAttempts + 1;
        int remaining = 5 - newAttempts;
        CString dummy;
        ExecuteSimpleDml(
            "UPDATE USERS SET FAILED_ATTEMPTS = " + std::to_string(newAttempts) + ", "
            "IS_ACTIVE = CASE WHEN " + std::to_string(newAttempts) + " >= 5 THEN 0 ELSE IS_ACTIVE END "
            "WHERE ID = " + std::to_string(userId), dummy);

        if (remaining > 0) {
            outError.Format(_T("Неверный пароль! Осталось попыток до блокировки: %d."), remaining);
        }
        else {
            outError = _T("Учётная запись заблокирована из-за 5 неудачных попыток входа!\nДля разблокировки нажмите «Сброс (SYSDBA)» или обратитесь к администратору.");
        }
        return false;
    }

    CString dummy;
    ExecuteSimpleDml("UPDATE USERS SET FAILED_ATTEMPTS = 0, LAST_LOGIN = CURRENT_TIMESTAMP WHERE ID = " + std::to_string(userId), dummy);

    outSession.userId = userId;
    outSession.username = username;
    outSession.fullName = FromUtf8(nameBuf, nameLen).Trim();
    outSession.roles.clear();

    isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr);
    isc_dsql_allocate_statement(m_status, &m_dbHandle, &stmt);
    std::string sqlRoles = "SELECT R.ROLE_NAME FROM USER_ROLES UR JOIN ROLES R ON R.ID = UR.ROLE_ID WHERE UR.USER_ID = " + std::to_string(userId);
    XSQLDA* sqldaR = (XSQLDA*)malloc(XSQLDA_LENGTH(1));
    sqldaR->version = 1; sqldaR->sqln = 1;
    isc_dsql_prepare(m_status, &tr, &stmt, 0, sqlRoles.c_str(), 3, sqldaR);

    char roleBuf[512] = { 0 }; short rInd = 0;
    sqldaR->sqlvar[0].sqldata = roleBuf;
    sqldaR->sqlvar[0].sqltype = SQL_TEXT + 1;
    if (sqldaR->sqlvar[0].sqllen > 500) sqldaR->sqlvar[0].sqllen = 500;
    sqldaR->sqlvar[0].sqlind = &rInd;
    isc_dsql_execute(m_status, &tr, &stmt, 1, nullptr);
    while (isc_dsql_fetch(m_status, &stmt, 1, sqldaR) == 0) {
        outSession.roles.push_back(FromUtf8(roleBuf, sqldaR->sqlvar[0].sqllen).Trim());
        memset(roleBuf, 0, sizeof(roleBuf));
    }
    free(sqldaR);
    isc_dsql_free_statement(m_status, &stmt, DSQL_drop);
    isc_commit_transaction(m_status, &tr);
    return true;
}

bool CRedDbManager::LoadActiveDomains(std::unordered_set<std::string>& outDomains, CString& outError) {
    outDomains.clear();
    isc_tr_handle tr = 0L; isc_stmt_handle stmt = 0L;
    isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr);
    isc_dsql_allocate_statement(m_status, &m_dbHandle, &stmt);

    XSQLDA* sqlda = (XSQLDA*)malloc(XSQLDA_LENGTH(1));
    sqlda->version = 1; sqlda->sqln = 1;
    if (isc_dsql_prepare(m_status, &tr, &stmt, 0, "SELECT DOMAIN_NAME FROM DOMAINS WHERE IS_ACTIVE = 1", 3, sqlda)) {
        outError = GetLastFbError(); free(sqlda);
        isc_dsql_free_statement(m_status, &stmt, DSQL_drop); isc_rollback_transaction(m_status, &tr);
        return false;
    }
    char domBuf[2048] = { 0 }; short ind = 0;
    sqlda->sqlvar[0].sqldata = domBuf;
    sqlda->sqlvar[0].sqltype = SQL_TEXT + 1;
    if (sqlda->sqlvar[0].sqllen > 2000) sqlda->sqlvar[0].sqllen = 2000;
    sqlda->sqlvar[0].sqlind = &ind;
    isc_dsql_execute(m_status, &tr, &stmt, 1, nullptr);
    while (isc_dsql_fetch(m_status, &stmt, 1, sqlda) == 0) {
        std::string d(domBuf, sqlda->sqlvar[0].sqllen);
        size_t endpos = d.find_last_not_of(" \r\n\t\0");
        if (endpos != std::string::npos) d.erase(endpos + 1); else d.clear();
        if (!d.empty()) outDomains.insert(d);
        memset(domBuf, 0, sizeof(domBuf));
    }
    free(sqlda);
    isc_dsql_free_statement(m_status, &stmt, DSQL_drop);
    isc_commit_transaction(m_status, &tr);
    return true;
}

bool CRedDbManager::AddDisposableDomain(const CString& domain, const CString& source, CString& outError) {
    std::string sql = "UPDATE OR INSERT INTO DOMAINS (DOMAIN_NAME, SOURCE, IS_ACTIVE) VALUES ('" +
        ToUtf8(domain) + "', '" + ToUtf8(source) + "', 1) MATCHING (DOMAIN_NAME)";
    return ExecuteSimpleDml(sql, outError);
}
bool CRedDbManager::SaveFileBlob(const CString& fileName, const CString& fileType,
    const std::vector<unsigned char>& data, int userId, int& outFileId, CString& outError) {
    outFileId = 0;
    isc_tr_handle tr = 0L; isc_blob_handle blobHandle = 0L; ISC_QUAD blobId;
    memset(&blobId, 0, sizeof(blobId));

    if (isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr)) { outError = GetLastFbError(); return false; }
    if (isc_create_blob2(m_status, &m_dbHandle, &tr, &blobHandle, &blobId, 0, nullptr)) {
        outError = GetLastFbError(); isc_rollback_transaction(m_status, &tr); return false;
    }

    size_t offset = 0;
    while (offset < data.size()) {
        unsigned short chunk = (unsigned short)min((size_t)4096, data.size() - offset);
        if (isc_put_segment(m_status, &blobHandle, chunk, (const char*)(data.data() + offset))) {
            outError = GetLastFbError(); isc_cancel_blob(m_status, &blobHandle); isc_rollback_transaction(m_status, &tr);
            return false;
        }
        offset += chunk;
    }
    isc_close_blob(m_status, &blobHandle);

    std::string rawStr((const char*)data.data(), data.size());
    std::string checksum = ComputeSha256Hex(rawStr);

    isc_stmt_handle stmt = 0L;
    isc_dsql_allocate_statement(m_status, &m_dbHandle, &stmt);
    std::string sql = "INSERT INTO FILES (FILE_NAME, FILE_TYPE, FILE_DATA, FILE_SIZE, SHA256_CHECKSUM, USER_ID) VALUES ('" +
        ToUtf8(fileName) + "', '" + ToUtf8(fileType) + "', ?, " +
        std::to_string(data.size()) + ", '" + checksum + "', " + std::to_string(userId) + ") RETURNING ID";

    XSQLDA* inSqlda = (XSQLDA*)malloc(XSQLDA_LENGTH(1));
    inSqlda->version = 1; inSqlda->sqln = 1; inSqlda->sqld = 1; short blobInd = 0;
    inSqlda->sqlvar[0].sqltype = SQL_BLOB + 1; inSqlda->sqlvar[0].sqllen = sizeof(ISC_QUAD);
    inSqlda->sqlvar[0].sqldata = (char*)&blobId; inSqlda->sqlvar[0].sqlind = &blobInd;

    XSQLDA* outSqlda = (XSQLDA*)malloc(XSQLDA_LENGTH(1));
    outSqlda->version = 1; outSqlda->sqln = 1; outSqlda->sqld = 1; short idInd = 0;
    outSqlda->sqlvar[0].sqltype = SQL_LONG + 1; outSqlda->sqlvar[0].sqllen = sizeof(int);
    outSqlda->sqlvar[0].sqldata = (char*)&outFileId; outSqlda->sqlvar[0].sqlind = &idInd;

    if (isc_dsql_prepare(m_status, &tr, &stmt, 0, sql.c_str(), 3, outSqlda) ||
        isc_dsql_execute2(m_status, &tr, &stmt, 1, inSqlda, outSqlda)) {
        outError = GetLastFbError(); free(inSqlda); free(outSqlda);
        isc_dsql_free_statement(m_status, &stmt, DSQL_drop); isc_rollback_transaction(m_status, &tr);
        return false;
    }
    free(inSqlda); free(outSqlda);
    isc_dsql_free_statement(m_status, &stmt, DSQL_drop);
    isc_commit_transaction(m_status, &tr);
    return true;
}

bool CRedDbManager::GetFilesList(std::vector<DbFileRecord>& outFiles, CString& outError) {
    outFiles.clear();
    isc_tr_handle tr = 0L; isc_stmt_handle stmt = 0L;
    isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr);
    isc_dsql_allocate_statement(m_status, &m_dbHandle, &stmt);

    const char* sql = "SELECT F.ID, F.FILE_NAME, F.FILE_TYPE, F.FILE_SIZE, CAST(F.UPLOADED_AT AS VARCHAR(24)), "
        "COALESCE(U.USERNAME, 'system') FROM FILES F LEFT JOIN USERS U ON U.ID = F.USER_ID ORDER BY F.ID DESC";
    XSQLDA* sqlda = (XSQLDA*)malloc(XSQLDA_LENGTH(6));
    sqlda->version = 1; sqlda->sqln = 6;
    if (isc_dsql_prepare(m_status, &tr, &stmt, 0, sql, 3, sqlda)) {
        outError = GetLastFbError(); free(sqlda);
        isc_dsql_free_statement(m_status, &stmt, DSQL_drop); isc_rollback_transaction(m_status, &tr);
        return false;
    }
    int id = 0; char fName[2048] = { 0 }, fType[256] = { 0 }, dtStr[128] = { 0 }, uName[512] = { 0 };
    ISC_INT64 fSize = 0; short ind[6] = { 0 };
    sqlda->sqlvar[0].sqldata = (char*)&id;    sqlda->sqlvar[0].sqltype = SQL_LONG + 1;  sqlda->sqlvar[0].sqlind = &ind[0];
    sqlda->sqlvar[1].sqldata = fName;         sqlda->sqlvar[1].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[1].sqlind = &ind[1];
    sqlda->sqlvar[2].sqldata = fType;         sqlda->sqlvar[2].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[2].sqlind = &ind[2];
    sqlda->sqlvar[3].sqldata = (char*)&fSize; sqlda->sqlvar[3].sqltype = SQL_INT64 + 1; sqlda->sqlvar[3].sqlind = &ind[3];
    sqlda->sqlvar[4].sqldata = dtStr;         sqlda->sqlvar[4].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[4].sqlind = &ind[4];
    sqlda->sqlvar[5].sqldata = uName;         sqlda->sqlvar[5].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[5].sqlind = &ind[5];

    if (sqlda->sqlvar[1].sqllen > 2000) sqlda->sqlvar[1].sqllen = 2000;
    if (sqlda->sqlvar[2].sqllen > 250)  sqlda->sqlvar[2].sqllen = 250;
    if (sqlda->sqlvar[4].sqllen > 120)  sqlda->sqlvar[4].sqllen = 120;
    if (sqlda->sqlvar[5].sqllen > 500)  sqlda->sqlvar[5].sqllen = 500;

    isc_dsql_execute(m_status, &tr, &stmt, 1, nullptr);
    while (isc_dsql_fetch(m_status, &stmt, 1, sqlda) == 0) {
        DbFileRecord rec;
        rec.id = id;
        rec.fileName = FromUtf8(fName, sqlda->sqlvar[1].sqllen).Trim();
        rec.fileType = FromUtf8(fType, sqlda->sqlvar[2].sqllen).Trim();
        rec.fileSize = fSize;
        rec.uploadedAt = FromUtf8(dtStr, sqlda->sqlvar[4].sqllen).Trim();
        rec.author = FromUtf8(uName, sqlda->sqlvar[5].sqllen).Trim();
        outFiles.push_back(rec);
        memset(fName, 0, sizeof(fName));
        memset(fType, 0, sizeof(fType));
        memset(dtStr, 0, sizeof(dtStr));
        memset(uName, 0, sizeof(uName));
    }
    free(sqlda);
    isc_dsql_free_statement(m_status, &stmt, DSQL_drop);
    isc_commit_transaction(m_status, &tr);
    return true;
}

bool CRedDbManager::LoadFileBlob(int fileId, CString& outFileName, std::vector<unsigned char>& outData, CString& outError) {
    outData.clear();
    isc_tr_handle tr = 0L; isc_stmt_handle stmt = 0L;
    isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr);
    isc_dsql_allocate_statement(m_status, &m_dbHandle, &stmt);

    std::string sql = "SELECT FILE_NAME, FILE_DATA FROM FILES WHERE ID = " + std::to_string(fileId);
    XSQLDA* sqlda = (XSQLDA*)malloc(XSQLDA_LENGTH(2));
    sqlda->version = 1; sqlda->sqln = 2;
    isc_dsql_prepare(m_status, &tr, &stmt, 0, sql.c_str(), 3, sqlda);

    char fName[2048] = { 0 }; ISC_QUAD blobId; short ind[2] = { 0 };
    sqlda->sqlvar[0].sqldata = fName;          sqlda->sqlvar[0].sqltype = SQL_TEXT + 1; sqlda->sqlvar[0].sqlind = &ind[0];
    sqlda->sqlvar[1].sqldata = (char*)&blobId; sqlda->sqlvar[1].sqltype = SQL_BLOB + 1; sqlda->sqlvar[1].sqlind = &ind[1];
    if (sqlda->sqlvar[0].sqllen > 2000) sqlda->sqlvar[0].sqllen = 2000;

    isc_dsql_execute(m_status, &tr, &stmt, 1, nullptr);
    if (isc_dsql_fetch(m_status, &stmt, 1, sqlda) != 0) {
        outError = _T("Файл не найден."); free(sqlda);
        isc_dsql_free_statement(m_status, &stmt, DSQL_drop); isc_rollback_transaction(m_status, &tr);
        return false;
    }
    outFileName = FromUtf8(fName, sqlda->sqlvar[0].sqllen).Trim();

    isc_blob_handle blobHandle = 0L;
    if (isc_open_blob2(m_status, &m_dbHandle, &tr, &blobHandle, &blobId, 0, nullptr) == 0) {
        char segBuf[4096]; unsigned short actualLen = 0;
        while (isc_get_segment(m_status, &blobHandle, &actualLen, sizeof(segBuf), segBuf) == 0 || m_status[1] == isc_segment) {
            outData.insert(outData.end(), (unsigned char*)segBuf, (unsigned char*)segBuf + actualLen);
        }
        isc_close_blob(m_status, &blobHandle);
    }
    free(sqlda);
    isc_dsql_free_statement(m_status, &stmt, DSQL_drop);
    isc_commit_transaction(m_status, &tr);
    return true;
}

bool CRedDbManager::LogCheck(const CString& email, const CString& domain, const CString& result,
    int userId, int fileId, CString& outError) {
    std::string fileVal = (fileId > 0) ? std::to_string(fileId) : "NULL";
    std::string sql = "INSERT INTO CHECKS (EMAIL, DOMAIN_NAME, RESULT, USER_ID, FILE_ID) VALUES ('" +
        ToUtf8(email) + "', '" + ToUtf8(domain) + "', '" + ToUtf8(result) + "', " +
        std::to_string(userId) + ", " + fileVal + ")";
    return ExecuteSimpleDml(sql, outError);
}
bool CRedDbManager::GetUsernames(std::vector<CString>& outUsers, CString& outError) {
    outUsers.clear();
    isc_tr_handle tr = 0L; isc_stmt_handle stmt = 0L;
    isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr);
    isc_dsql_allocate_statement(m_status, &m_dbHandle, &stmt);

    XSQLDA* sqlda = (XSQLDA*)malloc(XSQLDA_LENGTH(1));
    sqlda->version = 1; sqlda->sqln = 1;
    if (isc_dsql_prepare(m_status, &tr, &stmt, 0, "SELECT USERNAME FROM USERS WHERE IS_ACTIVE = 1 ORDER BY ID", 3, sqlda)) {
        outError = GetLastFbError(); free(sqlda);
        isc_dsql_free_statement(m_status, &stmt, DSQL_drop); isc_rollback_transaction(m_status, &tr);
        return false;
    }
    char uBuf[512] = { 0 }; short ind = 0;
    sqlda->sqlvar[0].sqldata = uBuf; sqlda->sqlvar[0].sqltype = SQL_TEXT + 1; sqlda->sqlvar[0].sqlind = &ind;
    if (sqlda->sqlvar[0].sqllen > 500) sqlda->sqlvar[0].sqllen = 500;

    isc_dsql_execute(m_status, &tr, &stmt, 1, nullptr);
    while (isc_dsql_fetch(m_status, &stmt, 1, sqlda) == 0) {
        CString u = FromUtf8(uBuf, sqlda->sqlvar[0].sqllen).Trim();
        if (!u.IsEmpty()) outUsers.push_back(u);
        memset(uBuf, 0, sizeof(uBuf));
    }
    free(sqlda);
    isc_dsql_free_statement(m_status, &stmt, DSQL_drop);
    isc_commit_transaction(m_status, &tr);
    return true;
}

bool CRedDbManager::GetAllUsers(std::vector<UserSession>& outUsers, CString& outError) {
    outUsers.clear();
    isc_tr_handle tr = 0L; isc_stmt_handle stmt = 0L;
    isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr);
    isc_dsql_allocate_statement(m_status, &m_dbHandle, &stmt);

    const char* sql =
        "SELECT U.ID, U.USERNAME, CAST(COALESCE(LIST(TRIM(R.ROLE_NAME), ', '), 'operator') AS VARCHAR(128)) "
        "FROM USERS U "
        "LEFT JOIN USER_ROLES UR ON UR.USER_ID = U.ID "
        "LEFT JOIN ROLES R ON R.ID = UR.ROLE_ID "
        "WHERE U.IS_ACTIVE = 1 "
        "GROUP BY U.ID, U.USERNAME "
        "ORDER BY U.ID";

    XSQLDA* sqlda = (XSQLDA*)malloc(XSQLDA_LENGTH(3));
    sqlda->version = 1; sqlda->sqln = 3;
    if (isc_dsql_prepare(m_status, &tr, &stmt, 0, sql, 3, sqlda)) {
        outError = GetLastFbError(); free(sqlda);
        isc_dsql_free_statement(m_status, &stmt, DSQL_drop); isc_rollback_transaction(m_status, &tr);
        return false;
    }
    int id = 0; char uBuf[512] = { 0 }, rBuf[512] = { 0 }; short ind[3] = { 0 };
    sqlda->sqlvar[0].sqldata = (char*)&id; sqlda->sqlvar[0].sqltype = SQL_LONG + 1; sqlda->sqlvar[0].sqlind = &ind[0];
    sqlda->sqlvar[1].sqldata = uBuf;       sqlda->sqlvar[1].sqltype = SQL_TEXT + 1; sqlda->sqlvar[1].sqlind = &ind[1];
    sqlda->sqlvar[2].sqldata = rBuf;       sqlda->sqlvar[2].sqltype = SQL_TEXT + 1; sqlda->sqlvar[2].sqlind = &ind[2];
    if (sqlda->sqlvar[1].sqllen > 500) sqlda->sqlvar[1].sqllen = 500;
    if (sqlda->sqlvar[2].sqllen > 500) sqlda->sqlvar[2].sqllen = 500;

    isc_dsql_execute(m_status, &tr, &stmt, 1, nullptr);
    while (isc_dsql_fetch(m_status, &stmt, 1, sqlda) == 0) {
        UserSession us;
        us.userId = id;
        us.username = FromUtf8(uBuf, sqlda->sqlvar[1].sqllen).Trim();
        us.roles.push_back(FromUtf8(rBuf, sqlda->sqlvar[2].sqllen).Trim());
        outUsers.push_back(us);
        memset(uBuf, 0, sizeof(uBuf));
        memset(rBuf, 0, sizeof(rBuf));
    }
    free(sqlda);
    isc_dsql_free_statement(m_status, &stmt, DSQL_drop);
    isc_commit_transaction(m_status, &tr);
    return true;
}

bool CRedDbManager::CreateUser(const CString& username, const CString& password, const CString& roleName, CString& outError) {
    std::string uUtf8 = ToUtf8(username);
    std::string rUtf8 = ToUtf8(roleName);
    std::string salt = "salt_" + std::to_string(GetTickCount64());
    std::string hash = ComputeSha256Hex(ToUtf8(password) + salt);

    std::string sqlUser = "UPDATE OR INSERT INTO USERS (USERNAME, PASSWORD_HASH, PASSWORD_SALT, FULL_NAME, IS_ACTIVE, FAILED_ATTEMPTS) "
        "VALUES ('" + uUtf8 + "', '" + hash + "', '" + salt + "', '" + uUtf8 + "', 1, 0) "
        "MATCHING (USERNAME)";
    if (!ExecuteSimpleDml(sqlUser, outError)) return false;

    ExecuteSimpleDml("DELETE FROM USER_ROLES WHERE USER_ID = (SELECT ID FROM USERS WHERE USERNAME = '" + uUtf8 + "')", outError);

    std::string sqlRole = "INSERT INTO USER_ROLES (USER_ID, ROLE_ID) VALUES ("
        "(SELECT ID FROM USERS WHERE USERNAME = '" + uUtf8 + "'), "
        "(SELECT ID FROM ROLES WHERE ROLE_NAME = '" + rUtf8 + "'))";
    return ExecuteSimpleDml(sqlRole, outError);
}

bool CRedDbManager::DeleteUser(int userId, CString& outError) {
    if (userId == 1) {
        outError = _T("Нельзя удалить главного администратора (ID = 1)!");
        return false;
    }
    ExecuteSimpleDml("DELETE FROM USER_ROLES WHERE USER_ID = " + std::to_string(userId), outError);
    return ExecuteSimpleDml("UPDATE USERS SET IS_ACTIVE = 0 WHERE ID = " + std::to_string(userId), outError);
}

bool CRedDbManager::DeleteDisposableDomain(const CString& domain, CString& outError) {
    std::string sql = "DELETE FROM DOMAINS WHERE DOMAIN_NAME = '" + ToUtf8(domain) + "'";
    return ExecuteSimpleDml(sql, outError);
}

bool CRedDbManager::GetFilesListFiltered(int userId, bool isAdminOrAuditor, std::vector<DbFileRecord>& outFiles, CString& outError) {
    if (isAdminOrAuditor) return GetFilesList(outFiles, outError);

    outFiles.clear();
    isc_tr_handle tr = 0L; isc_stmt_handle stmt = 0L;
    isc_start_transaction(m_status, &tr, 1, &m_dbHandle, 0, nullptr);
    isc_dsql_allocate_statement(m_status, &m_dbHandle, &stmt);

    std::string sql = "SELECT F.ID, F.FILE_NAME, F.FILE_TYPE, F.FILE_SIZE, CAST(F.UPLOADED_AT AS VARCHAR(24)), "
        "COALESCE(U.USERNAME, 'system') FROM FILES F LEFT JOIN USERS U ON U.ID = F.USER_ID "
        "WHERE F.USER_ID = " + std::to_string(userId) + " ORDER BY F.ID DESC";

    XSQLDA* sqlda = (XSQLDA*)malloc(XSQLDA_LENGTH(6));
    sqlda->version = 1; sqlda->sqln = 6;
    if (isc_dsql_prepare(m_status, &tr, &stmt, 0, sql.c_str(), 3, sqlda)) {
        outError = GetLastFbError(); free(sqlda);
        isc_dsql_free_statement(m_status, &stmt, DSQL_drop); isc_rollback_transaction(m_status, &tr);
        return false;
    }
    int id = 0; char fName[2048] = { 0 }, fType[256] = { 0 }, dtStr[128] = { 0 }, uName[512] = { 0 };
    ISC_INT64 fSize = 0; short ind[6] = { 0 };
    sqlda->sqlvar[0].sqldata = (char*)&id;    sqlda->sqlvar[0].sqltype = SQL_LONG + 1;  sqlda->sqlvar[0].sqlind = &ind[0];
    sqlda->sqlvar[1].sqldata = fName;         sqlda->sqlvar[1].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[1].sqlind = &ind[1];
    sqlda->sqlvar[2].sqldata = fType;         sqlda->sqlvar[2].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[2].sqlind = &ind[2];
    sqlda->sqlvar[3].sqldata = (char*)&fSize; sqlda->sqlvar[3].sqltype = SQL_INT64 + 1; sqlda->sqlvar[3].sqlind = &ind[3];
    sqlda->sqlvar[4].sqldata = dtStr;         sqlda->sqlvar[4].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[4].sqlind = &ind[4];
    sqlda->sqlvar[5].sqldata = uName;         sqlda->sqlvar[5].sqltype = SQL_TEXT + 1;  sqlda->sqlvar[5].sqlind = &ind[5];

    if (sqlda->sqlvar[1].sqllen > 2000) sqlda->sqlvar[1].sqllen = 2000;
    if (sqlda->sqlvar[2].sqllen > 250)  sqlda->sqlvar[2].sqllen = 250;
    if (sqlda->sqlvar[4].sqllen > 120)  sqlda->sqlvar[4].sqllen = 120;
    if (sqlda->sqlvar[5].sqllen > 500)  sqlda->sqlvar[5].sqllen = 500;

    isc_dsql_execute(m_status, &tr, &stmt, 1, nullptr);
    while (isc_dsql_fetch(m_status, &stmt, 1, sqlda) == 0) {
        DbFileRecord rec;
        rec.id = id;
        rec.fileName = FromUtf8(fName, sqlda->sqlvar[1].sqllen).Trim();
        rec.fileType = FromUtf8(fType, sqlda->sqlvar[2].sqllen).Trim();
        rec.fileSize = fSize;
        rec.uploadedAt = FromUtf8(dtStr, sqlda->sqlvar[4].sqllen).Trim();
        rec.author = FromUtf8(uName, sqlda->sqlvar[5].sqllen).Trim();
        outFiles.push_back(rec);
        memset(fName, 0, sizeof(fName)); memset(fType, 0, sizeof(fType));
        memset(dtStr, 0, sizeof(dtStr)); memset(uName, 0, sizeof(uName));
    }
    free(sqlda);
    isc_dsql_free_statement(m_status, &stmt, DSQL_drop);
    isc_commit_transaction(m_status, &tr);
    return true;
}

bool CRedDbManager::DeleteFileBlob(int fileId, CString& outError) {
    ExecuteSimpleDml("UPDATE CHECKS SET FILE_ID = NULL WHERE FILE_ID = " + std::to_string(fileId), outError);
    return ExecuteSimpleDml("DELETE FROM FILES WHERE ID = " + std::to_string(fileId), outError);
}

bool CRedDbManager::ClearAllFileBlobs(CString& outError) {
    ExecuteSimpleDml("UPDATE CHECKS SET FILE_ID = NULL WHERE FILE_ID IS NOT NULL", outError);
    return ExecuteSimpleDml("DELETE FROM FILES", outError);
}

bool CRedDbManager::UnlockAllUsers(CString& outError) {
    return ExecuteSimpleDml("UPDATE USERS SET IS_ACTIVE = 1, FAILED_ATTEMPTS = 0", outError);
}
