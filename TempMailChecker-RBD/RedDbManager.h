#pragma once
#include "pch.h"

struct UserSession {
    int userId = 0;
    CString username;
    CString fullName;
    std::vector<CString> roles;

    bool HasRole(const CString& roleName) const {
        for (const auto& r : roles) {
            if (r.CompareNoCase(roleName) == 0) return true;
        }
        return false;
    }
};

struct DbFileRecord {
    int id = 0;
    CString fileName;
    CString fileType;
    LONGLONG fileSize = 0;
    CString uploadedAt;
    CString author;
};

class CRedDbManager {
public:
    CRedDbManager();
    ~CRedDbManager();
    static std::string ToUtf8(const CString& str);
    bool ConnectOrCreate(const std::string& connStr, const std::string& dbUser,
                         const std::string& dbPass, const CString& initSqlPath, CString& outError);
    void Disconnect();
    bool IsConnected() const { return m_dbHandle != 0L; }

    static std::string ComputeSha256Hex(const std::string& input);
    bool AuthenticateUser(const CString& username, const CString& password, UserSession& outSession, CString& outError);

    bool LoadActiveDomains(std::unordered_set<std::string>& outDomains, CString& outError);
    bool AddDisposableDomain(const CString& domain, const CString& source, CString& outError);

    bool SaveFileBlob(const CString& fileName, const CString& fileType,
                      const std::vector<unsigned char>& data, int userId, int& outFileId, CString& outError);
    bool GetFilesList(std::vector<DbFileRecord>& outFiles, CString& outError);
    bool LoadFileBlob(int fileId, CString& outFileName, std::vector<unsigned char>& outData, CString& outError);

    bool LogCheck(const CString& email, const CString& domain, const CString& result,
                  int userId, int fileId, CString& outError);
    bool GetUsernames(std::vector<CString>& outUsers, CString& outError);
    bool GetAllUsers(std::vector<UserSession>& outUsers, CString& outError);
    bool CreateUser(const CString& username, const CString& password, const CString& roleName, CString& outError);
    bool DeleteUser(int userId, CString& outError);
    bool UnlockAllUsers(CString& outError);
    bool DeleteDisposableDomain(const CString& domain, CString& outError);
    bool GetFilesListFiltered(int userId, bool isAdminOrAuditor, std::vector<DbFileRecord>& outFiles, CString& outError);
    bool DeleteFileBlob(int fileId, CString& outError);
    bool ClearAllFileBlobs(CString& outError);

private:
    isc_db_handle m_dbHandle = 0L;
    ISC_STATUS m_status[20];

    CString GetLastFbError() const;
    static CString FromUtf8(const char* utf8Str, int len = -1);
    bool ExecuteSimpleDml(const std::string& sql, CString& outError);
    bool InitializeSchemaFromSqlFile(const CString& sqlPath, CString& outError);
};
