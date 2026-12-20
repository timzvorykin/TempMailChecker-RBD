#include "AdminDlg.h"
#include "pch.h"
#include "framework.h"
#include "TempMailChecker.h"
#include "TempMailCheckerDlg.h"
#include "LoginDlg.h"
#include "DbArchiveDlg.h"
#include "resource.h"
#include <afxdialogex.h>
#include <windns.h>
#pragma comment(lib, "Dnsapi.lib")


static bool HasValidMxRecord(const CString& domain, bool& outNetworkOffline)
{
    outNetworkOffline = false;
    PDNS_RECORD pDnsRecord = nullptr;
    DNS_STATUS status = DnsQuery_W(domain, DNS_TYPE_MX, DNS_QUERY_STANDARD, nullptr, &pDnsRecord, nullptr);

    if (status == ERROR_SUCCESS && pDnsRecord != nullptr)
    {
        DnsRecordListFree(pDnsRecord, DnsFreeRecordList);
        return true;
    }
    if (pDnsRecord != nullptr)
    {
        DnsRecordListFree(pDnsRecord, DnsFreeRecordList);
    }
    if (status == ERROR_TIMEOUT || status == WSAENETUNREACH || status == WSAEHOSTUNREACH)
    {
        outNetworkOffline = true;
        return true;
    }
    return false;
}


#ifdef _DEBUG
#define new DEBUG_NEW
#endif


static bool IsValidEmailStrict(const CString& email)
{
    int atPos = email.Find(_T('@'));
    if (atPos <= 0 || atPos != email.ReverseFind(_T('@')))
        return false; // Нет '@' или их несколько

    CString local = email.Left(atPos);
    CString domain = email.Mid(atPos + 1);

    if (local.IsEmpty() || domain.GetLength() < 4)
        return false;

    // Запрет пробелов, двойных точек и точек по краям
    if (email.Find(_T(' ')) != -1 || email.Find(_T("..")) != -1)
        return false;
    if (local[0] == _T('.') || local[local.GetLength() - 1] == _T('.'))
        return false;
    if (domain[0] == _T('.') || domain[domain.GetLength() - 1] == _T('.'))
        return false;

    int lastDot = domain.ReverseFind(_T('.'));
    if (lastDot == -1 || domain.GetLength() - lastDot - 1 < 2)
        return false; // Нет доменной зоны или она короче 2 символов

    // Проверка на дублирование доменной зоны (например, mail.ru.ru или https://com.com)
    CString tld = domain.Mid(lastDot); // ".ru"
    CString beforeTld = domain.Left(lastDot);
    if (beforeTld.GetLength() >= tld.GetLength() &&
        beforeTld.Right(tld.GetLength()).CompareNoCase(tld) == 0)
    {
        return false;
    }

    return true;
}


BEGIN_MESSAGE_MAP(CTempMailCheckerDlg, CDialogEx)
    ON_WM_SYSCOMMAND()
    ON_WM_PAINT()
    ON_WM_QUERYDRAGICON()
    ON_BN_CLICKED(IDC_BTN_CHECK_SINGLE, &CTempMailCheckerDlg::OnBnClickedBtnCheckSingle)
    ON_BN_CLICKED(IDC_BTN_LOAD_FILE, &CTempMailCheckerDlg::OnBnClickedBtnLoadFile)
    ON_BN_CLICKED(IDC_BTN_SAVE_FILE, &CTempMailCheckerDlg::OnBnClickedBtnSaveFile)
    ON_BN_CLICKED(IDC_BTN_CLEAR_ALL, &CTempMailCheckerDlg::OnBnClickedBtnClearAll)
    ON_BN_CLICKED(IDC_BTN_ADMIN_PANEL, &CTempMailCheckerDlg::OnBnClickedBtnAddDomain)
    ON_BN_CLICKED(IDC_BTN_DB_ARCHIVE, &CTempMailCheckerDlg::OnBnClickedBtnDbArchive)
    ON_WM_SIZE()
    ON_WM_GETMINMAXINFO()
    ON_BN_CLICKED(IDC_BTN_SWITCH_USER, &CTempMailCheckerDlg::OnBnClickedBtnSwitchUser)

END_MESSAGE_MAP()

CTempMailCheckerDlg::CTempMailCheckerDlg(CWnd* pParent)
    : CDialogEx(IDD_TEMPMAILCHECKER_DIALOG, pParent) {
    m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

void CTempMailCheckerDlg::DoDataExchange(CDataExchange* pDX) {
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_EDIT_EMAIL, m_editEmail);
    DDX_Control(pDX, IDC_LIST_RESULTS, m_listResults);
    DDX_Control(pDX, IDC_EDIT_LOG, m_editLog);
}

CString CTempMailCheckerDlg::GetAppDir() const {
    TCHAR szPath[MAX_PATH];
    GetModuleFileName(NULL, szPath, MAX_PATH);
    CString strPath(szPath);
    return strPath.Left(strPath.ReverseFind('\\'));
}

BOOL CTempMailCheckerDlg::OnInitDialog() {
    CDialogEx::OnInitDialog();
    SetIcon(m_hIcon, TRUE);
    SetIcon(m_hIcon, FALSE);

    m_listResults.InsertColumn(0, _T("Email"), LVCFMT_LEFT, 300);
    m_listResults.InsertColumn(1, _T("Статус"), LVCFMT_LEFT, 240);
    m_listResults.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

    CString appDir = GetAppDir();
    SetCurrentDirectory(appDir);
    SetEnvironmentVariable(_T("FIREBIRD"), appDir);

    CString iniPath = appDir + _T("\\config.ini");
    TCHAR buf[512];
    GetPrivateProfileString(_T("Database"), _T("Host"), _T(""), buf, 512, iniPath);
    CString host = buf;
    GetPrivateProfileString(_T("Database"), _T("Port"), _T("3050"), buf, 512, iniPath);
    CString port = buf;
    GetPrivateProfileString(_T("Database"), _T("Path"), _T("TEMPMAIL.FDB"), buf, 512, iniPath);
    CString dbPath = buf;
    if (dbPath.IsEmpty()) dbPath = _T("TEMPMAIL.FDB");

    // Если путь к базе относительный, проверяем, нет ли кириллицы в папке приложения
    if (dbPath.Find(_T(':')) == -1) {
        CString srcDb = appDir + _T("\\") + dbPath;
        bool hasNonAscii = false;
        for (int i = 0; i < srcDb.GetLength(); ++i) {
            if (srcDb[i] > 127) { hasNonAscii = true; break; }
        }
        if (hasNonAscii) {
            CString safeDir = _T("C:\\Users\\Public\\TempMailChecker");
            CreateDirectory(safeDir, nullptr);
            CString safeDb = safeDir + _T("\\") + dbPath;
            if (GetFileAttributes(safeDb) == INVALID_FILE_ATTRIBUTES &&
                GetFileAttributes(srcDb) != INVALID_FILE_ATTRIBUTES) {
                CopyFile(srcDb, safeDb, TRUE);
            }
            dbPath = safeDb;
        }
        else {
            dbPath = srcDb;
        }
    }

    GetPrivateProfileString(_T("Database"), _T("DbUser"), _T("SYSDBA"), buf, 512, iniPath);
    CString dbUser = buf;
    GetPrivateProfileString(_T("Database"), _T("DbPassword"), _T("masterkey"), buf, 512, iniPath);
    CString dbPass = buf;

    CString connCStr;
    host.Trim();
    if (host.IsEmpty()) {
        connCStr = dbPath; // Передаётся короткое имя "TEMPMAIL.FDB" без кириллицы
    }
    else {
        connCStr.Format(_T("%s/%s:%s"), (LPCTSTR)host, (LPCTSTR)port, (LPCTSTR)dbPath);
    }

    CT2CA connAnsi(connCStr), userAnsi(dbUser), passAnsi(dbPass);
    CString initSql = appDir + _T("\\sql\\init_db.sql");

    CString err;
    if (!m_dbManager.ConnectOrCreate((const char*)connAnsi, (const char*)userAnsi, (const char*)passAnsi, initSql, err)) {
        MessageBox(_T("Ошибка подключения к Ред Базе Данных:\n") + err, _T("Критическая ошибка БД"), MB_OK | MB_ICONERROR);
        EndDialog(IDCANCEL);
        return FALSE;
    }

    // Модальная авторизация пользователя
    CLoginDlg loginDlg(&m_dbManager, m_currentUser, this);
    if (loginDlg.DoModal() != IDOK) {
        EndDialog(IDCANCEL);
        return FALSE;
    }

    ApplyUserPermissions();


    // Загрузка активного справочника временных доменов из Ред БД
    if (m_dbManager.LoadActiveDomains(m_disposableDomains, err)) {
        CString logMsg;
        logMsg.Format(_T("[OK] Подключено к Ред БД. Загружено %zu временных доменов.\r\n"), m_disposableDomains.size());
        m_editLog.SetWindowText(logMsg);
    } else {
        m_editLog.SetWindowText(_T("[ОШИБКА] ") + err);
    }

    return TRUE;
}

void CTempMailCheckerDlg::OnSysCommand(UINT nID, LPARAM lParam) {
    CDialogEx::OnSysCommand(nID, lParam);
}

void CTempMailCheckerDlg::OnPaint() {
    if (IsIconic()) {
        CPaintDC dc(this);
        SendMessage(WM_ICONERASEBKGND, reinterpret_cast<WPARAM>(dc.GetSafeHdc()), 0);
        int cxIcon = GetSystemMetrics(SM_CXICON), cyIcon = GetSystemMetrics(SM_CYICON);
        CRect rect;
        GetClientRect(&rect);
        dc.DrawIcon((rect.Width() - cxIcon + 1) / 2, (rect.Height() - cyIcon + 1) / 2, m_hIcon);
    } else {
        CDialogEx::OnPaint();
    }
}

HCURSOR CTempMailCheckerDlg::OnQueryDragIcon() {
    return static_cast<HCURSOR>(m_hIcon);
}

static bool IsAsciiLetter(wchar_t ch) { return (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z'); }
static bool IsAsciiDigit(wchar_t ch)  { return (ch >= L'0' && ch <= L'9'); }
static bool IsAsciiAlnum(wchar_t ch)  { return IsAsciiLetter(ch) || IsAsciiDigit(ch); }

bool CTempMailCheckerDlg::IsValidEmail(const CString& email) const {
    CString str = email;
    str.Trim();
    if (str.IsEmpty() || str.Find(_T("..")) != -1) return false;
    for (int i = 0; i < str.GetLength(); i++) if (str[i] > 127) return false;
    int atPos = str.Find(_T('@'));
    if (atPos <= 0 || atPos == str.GetLength() - 1 || str.Find(_T('@'), atPos + 1) != -1) return false;

    CString localPart = str.Left(atPos);
    if (localPart.IsEmpty() || localPart.GetLength() > 64) return false;
    for (int i = 0; i < localPart.GetLength(); i++) {
        wchar_t ch = localPart[i];
        if (!IsAsciiAlnum(ch) && ch != L'.' && ch != L'-' && ch != L'_' && ch != L'+') return false;
    }
    if (localPart[0] == L'.' || localPart[localPart.GetLength() - 1] == L'.') return false;

    CString domain = str.Mid(atPos + 1);
    if (domain.IsEmpty() || domain.GetLength() > 255) return false;
    int dotPos = domain.Find(_T('.'));
    if (dotPos <= 0 || dotPos == domain.GetLength() - 1) return false;
    for (int i = 0; i < domain.GetLength(); i++) {
        wchar_t ch = domain[i];
        if (!IsAsciiAlnum(ch) && ch != L'.' && ch != L'-') return false;
    }
    if (domain[0] == L'-' || domain[0] == L'.' || domain[domain.GetLength() - 1] == L'-' || domain[domain.GetLength() - 1] == L'.') return false;

    int lastDotPos = domain.ReverseFind(_T('.'));
    CString tld = domain.Mid(lastDotPos + 1);
    if (tld.GetLength() < 2) return false;
    for (int i = 0; i < tld.GetLength(); i++) if (!IsAsciiLetter(tld[i])) return false;

    // Запрет дублирующейся доменной зоны (например, mail.ru.ru или com.com)
    CString dotTld = _T(".") + tld;
    CString beforeTld = domain.Left(lastDotPos);
    if (beforeTld.GetLength() >= dotTld.GetLength() &&
        beforeTld.Right(dotTld.GetLength()).CompareNoCase(dotTld) == 0) {
        return false;
    }

    return true;
}


bool CTempMailCheckerDlg::IsDisposable(const CString& email) const {
    int atPos = email.Find(_T('@'));
    if (atPos == -1) return false;
    CString domain = email.Mid(atPos + 1);
    domain.MakeLower();
    CT2CA pszConverted(domain);
    return m_disposableDomains.find(std::string(pszConverted)) != m_disposableDomains.end();
}

void CTempMailCheckerDlg::AppendUtf8Line(std::vector<unsigned char>& buffer, const CString& str) {
    int nLength = WideCharToMultiByte(CP_UTF8, 0, str, -1, NULL, 0, NULL, NULL);
    if (nLength > 1) {
        std::vector<char> tmp(nLength);
        WideCharToMultiByte(CP_UTF8, 0, str, -1, tmp.data(), nLength, NULL, NULL);
        buffer.insert(buffer.end(), (unsigned char*)tmp.data(), (unsigned char*)tmp.data() + (nLength - 1));
    }
    buffer.push_back('\r');
    buffer.push_back('\n');
}

void CTempMailCheckerDlg::OnBnClickedBtnCheckSingle() {
    CString email, err;
    m_editEmail.GetWindowText(email);
    email.Trim();
    if (email.IsEmpty()) {
        MessageBox(_T("Введите email для проверки!"), _T("Внимание"), MB_OK | MB_ICONINFORMATION);
        return;
    }

    if (!IsValidEmail(email)) {
        m_dbManager.LogCheck(email, _T(""), _T("INVALID"), m_currentUser.userId, 0, err);
        MessageBox(_T("Некорректный формат email-адреса!"), _T("Ошибка"), MB_OK | MB_ICONWARNING);
        return;
    }

    CString domain = email.Mid(email.Find(_T('@')) + 1);
    domain.MakeLower();
    bool isTemp = IsDisposable(email);
    bool offline = false;
    bool hasMx = !isTemp ? HasValidMxRecord(domain, offline) : false;

    CString status, dbResult;
    if (isTemp) {
        status = _T("❌ НЕНАДЕЖНЫЙ (временный)");
        dbResult = _T("DISPOSABLE");
    }
    else if (!hasMx) {
        status = _T("⚠️ ДОМЕН НЕ СУЩЕСТВУЕТ (нет MX)");
        dbResult = _T("NO_MX");
    }
    else {
        status = _T("✅ ОК (постоянный)");
        dbResult = _T("OK");
    }

    m_dbManager.LogCheck(email, domain, dbResult, m_currentUser.userId, 0, err);

    int index = m_listResults.InsertItem(0, email);
    m_listResults.SetItemText(index, 1, status);

    CString logMsg;
    m_editLog.GetWindowText(logMsg);
    logMsg.AppendFormat(_T("✅ Проверен и записан в БД: %s → %s\r\n"), (LPCTSTR)email, (LPCTSTR)status);
    m_editLog.SetWindowText(logMsg);
    m_editEmail.SetWindowText(_T(""));
    m_editEmail.SetFocus();
}

void CTempMailCheckerDlg::OnBnClickedBtnLoadFile() {
    CFileDialog dlg(TRUE, _T("*.txt"), NULL, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST,
                    _T("Text Files (*.txt)|*.txt|CSV Files (*.csv)|*.csv|All Files (*.*)|*.*||"), this);
    if (dlg.DoModal() != IDOK) return;

    CString filePath = dlg.GetPathName();
    CString fileName = dlg.GetFileName();

    // Сохранение исходного файла в таблицу FILES в поле BLOB
    CFile rawFile;
    int dbFileId = 0;
    CString err;
    if (rawFile.Open(filePath, CFile::modeRead | CFile::shareDenyWrite)) {
        ULONGLONG len = rawFile.GetLength();
        std::vector<unsigned char> rawBytes((size_t)len);
        if (len > 0) rawFile.Read(rawBytes.data(), (UINT)len);
        rawFile.Close();
        m_dbManager.SaveFileBlob(fileName, _T("INPUT_LIST"), rawBytes, m_currentUser.userId, dbFileId, err);
    }

    m_listResults.DeleteAllItems();
    CStdioFile file;
    if (!file.Open(filePath, CFile::modeRead | CFile::shareDenyWrite)) return;

    CString line;
    int processedCount = 0, tempCount = 0, invalidCount = 0;
    while (file.ReadString(line)) {
        line.Trim();
        if (line.IsEmpty()) continue;

        if (!IsValidEmail(line)) {
            int idx = m_listResults.InsertItem(m_listResults.GetItemCount(), line);
            m_listResults.SetItemText(idx, 1, _T("⚠️ НЕКОРРЕКТНЫЙ ФОРМАТ"));
            m_dbManager.LogCheck(line, _T(""), _T("INVALID"), m_currentUser.userId, dbFileId, err);
            invalidCount++;
            continue;
        }
        CString domain = line.Mid(line.Find(_T('@')) + 1);
        domain.MakeLower();
        bool isTemp = IsDisposable(line);
        if (isTemp) tempCount++;
        int idx = m_listResults.InsertItem(m_listResults.GetItemCount(), line);
        m_listResults.SetItemText(idx, 1, isTemp ? _T("❌ НЕНАДЕЖНЫЙ") : _T("✅ ОК"));
        m_dbManager.LogCheck(line, domain, isTemp ? _T("DISPOSABLE") : _T("OK"), m_currentUser.userId, dbFileId, err);
        processedCount++;
    }
    file.Close();

    CString logMsg;
    logMsg.Format(_T("[OK] Файл сохранён в BLOB (ID=%d) и обработан: корректных %d, временных %d, ошибок %d.\r\n"),
                  dbFileId, processedCount, tempCount, invalidCount);
    m_editLog.SetWindowText(logMsg);
}

void CTempMailCheckerDlg::OnBnClickedBtnSaveFile() {
    if (m_listResults.GetItemCount() == 0) {
        MessageBox(_T("Нет данных для сохранения!"), _T("Внимание"), MB_OK | MB_ICONINFORMATION);
        return;
    }

    CFileDialog dlg(FALSE, _T("txt"), _T("email_check_report"), OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
                    _T("Text Files (*.txt)|*.txt|All Files (*.*)|*.*||"), this);
    if (dlg.DoModal() != IDOK) return;

    std::vector<unsigned char> reportBuf = { 0xEF, 0xBB, 0xBF }; // UTF-8 BOM
    AppendUtf8Line(reportBuf, _T("================================================================================"));
    AppendUtf8Line(reportBuf, _T("                    ОТЧЁТ ПРОВЕРКИ EMAIL АДРЕСОВ (РЕД БД)"));
    AppendUtf8Line(reportBuf, _T("================================================================================"));
    AppendUtf8Line(reportBuf, _T(""));

    CTime currentTime = CTime::GetCurrentTime();
    CString dateStr;
    dateStr.Format(_T("Дата создания: %02d.%02d.%d %02d:%02d:%02d | Оператор: %s"),
                   currentTime.GetDay(), currentTime.GetMonth(), currentTime.GetYear(),
                   currentTime.GetHour(), currentTime.GetMinute(), currentTime.GetSecond(),
                   (LPCTSTR)m_currentUser.username);
    AppendUtf8Line(reportBuf, dateStr);
    AppendUtf8Line(reportBuf, _T("--------------------------------------------------------------------------------"));

    int count = m_listResults.GetItemCount();
    for (int i = 0; i < count; i++) {
        CString line;
        line.Format(_T("%-4d  %-45s %s"), i + 1,
                    (LPCTSTR)m_listResults.GetItemText(i, 0),
                    (LPCTSTR)m_listResults.GetItemText(i, 1));
        AppendUtf8Line(reportBuf, line);
    }

    // 1. Запись на диск
    CFile file;
    if (file.Open(dlg.GetPathName(), CFile::modeCreate | CFile::modeWrite)) {
        file.Write(reportBuf.data(), (UINT)reportBuf.size());
        file.Close();
    }

    // 2. Сохранение в таблицу FILES в поле BLOB
    int reportId = 0;
    CString err;
    if (m_dbManager.SaveFileBlob(dlg.GetFileName(), _T("REPORT"), reportBuf, m_currentUser.userId, reportId, err)) {
        CString msg;
        msg.Format(_T("Отчёт сохранён на диск и записан в Ред БД (BLOB ID = %d)!"), reportId);
        MessageBox(msg, _T("Успех"), MB_OK | MB_ICONINFORMATION);
    }
}

void CTempMailCheckerDlg::OnBnClickedBtnAddDomain() {
    CAdminDlg adminDlg(&m_dbManager, m_disposableDomains, this);
    adminDlg.DoModal();
    CString logMsg;
    logMsg.Format(_T("[OK] Справочник обновлён. Активных временных доменов: %zu.\r\n"), m_disposableDomains.size());
    m_editLog.SetWindowText(logMsg);
}

void CTempMailCheckerDlg::OnBnClickedBtnDbArchive() {
    CDbArchiveDlg archiveDlg(&m_dbManager, m_currentUser, this);
    archiveDlg.DoModal();
}


void CTempMailCheckerDlg::OnBnClickedBtnClearAll() {
    if (m_listResults.GetItemCount() > 0 &&
        MessageBox(_T("Очистить таблицу результатов?"), _T("Подтверждение"), MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    m_editEmail.SetWindowText(_T(""));
    m_listResults.DeleteAllItems();
    m_editEmail.SetFocus();
}
void CTempMailCheckerDlg::OnGetMinMaxInfo(MINMAXINFO* lpMMI)
{
    lpMMI->ptMinTrackSize.x = 760; // Минимальная ширина окна (все кнопки помещаются)
    lpMMI->ptMinTrackSize.y = 480; // Минимальная высота окна
    CDialogEx::OnGetMinMaxInfo(lpMMI);
}

void CTempMailCheckerDlg::OnSize(UINT nType, int cx, int cy)
{
    CDialogEx::OnSize(nType, cx, cy);
    if (!IsWindow(m_listResults.GetSafeHwnd()) || cx <= 0 || cy <= 0)
        return;

    const int margin = 11;
    const int topBarH = 38;
    const int btnW1 = 100, btnW2 = 125, btnW3 = 115;
    const int gap = 8;

    // 1. Верхняя панель
    int rightBtnsTotal = btnW1 + btnW2 + btnW3 + gap * 3;
    int editW = max(120, cx - margin * 2 - rightBtnsTotal);
    if (CWnd* p = GetDlgItem(IDC_EDIT_EMAIL))       p->MoveWindow(margin, margin, editW, topBarH);
    int xPos = margin + editW + gap;
    if (CWnd* p = GetDlgItem(IDC_BTN_CHECK_SINGLE)) p->MoveWindow(xPos, margin, btnW1, topBarH); xPos += btnW1 + gap;
    if (CWnd* p = GetDlgItem(IDC_BTN_LOAD_FILE))    p->MoveWindow(xPos, margin, btnW2, topBarH); xPos += btnW2 + gap;
    if (CWnd* p = GetDlgItem(IDC_BTN_ADMIN_PANEL))  p->MoveWindow(xPos, margin, btnW3, topBarH);

    // 2. Нижняя панель
    int logH = 120;
    int midBarH = 32;
    int logY = cy - margin - logH;
    int midY = logY - gap - midBarH;

    if (CWnd* p = GetDlgItem(IDC_EDIT_LOG)) p->MoveWindow(margin, logY, cx - margin * 2, logH);

    CWnd* pSwitch = GetDlgItem(IDC_BTN_SWITCH_USER);
    int bSaveW = 135, bArchW = 135, bSwitchW = pSwitch ? 155 : 0, bClearW = 100;

    if (CWnd* p = GetDlgItem(IDC_BTN_SAVE_FILE))  p->MoveWindow(margin, midY, bSaveW, midBarH);
    if (CWnd* p = GetDlgItem(IDC_BTN_DB_ARCHIVE)) p->MoveWindow(margin + bSaveW + gap, midY, bArchW, midBarH);
    if (CWnd* p = GetDlgItem(IDC_BTN_CLEAR_ALL))  p->MoveWindow(cx - margin - bClearW, midY, bClearW, midBarH);
    if (pSwitch) pSwitch->MoveWindow(cx - margin - bClearW - gap - bSwitchW, midY, bSwitchW, midBarH);

    int infoX = margin + bSaveW + bArchW + gap * 2;
    int infoW = max(60, cx - margin - bClearW - (pSwitch ? (bSwitchW + gap) : 0) - gap - infoX);
    if (CWnd* p = GetDlgItem(IDC_STATIC_USER_INFO)) p->MoveWindow(infoX, midY + 7, infoW, 20);

    // 3. Таблица результатов
    int listY = margin + topBarH + gap;
    int listH = max(80, midY - gap - listY);
    m_listResults.MoveWindow(margin, listY, cx - margin * 2, listH, FALSE);

    Invalidate(TRUE);
}


BOOL CTempMailCheckerDlg::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN)
    {
        if (GetFocus() == GetDlgItem(IDC_EDIT_EMAIL))
        {
            OnBnClickedBtnCheckSingle();
        }
        return TRUE; // Блокируем закрытие диалога по Enter
    }
    return CDialogEx::PreTranslateMessage(pMsg);
}

void CTempMailCheckerDlg::ApplyUserPermissions()
{
    CString rolesStr;
    for (size_t i = 0; i < m_currentUser.roles.size(); ++i)
    {
        if (i > 0) rolesStr += _T(", ");
        rolesStr += m_currentUser.roles[i];
    }
    CString userBanner;
    userBanner.Format(_T("%s [%s]"), (LPCTSTR)m_currentUser.username, (LPCTSTR)rolesStr);
    SetDlgItemText(IDC_STATIC_USER_INFO, userBanner);

    BOOL isAdmin = m_currentUser.HasRole(_T("admin")) ? TRUE : FALSE;
    BOOL canCheck = (isAdmin || m_currentUser.HasRole(_T("operator"))) ? TRUE : FALSE;

    GetDlgItem(IDC_BTN_ADMIN_PANEL)->EnableWindow(isAdmin);
    GetDlgItem(IDC_BTN_CHECK_SINGLE)->EnableWindow(canCheck);
    GetDlgItem(IDC_BTN_LOAD_FILE)->EnableWindow(canCheck);
    GetDlgItem(IDC_EDIT_EMAIL)->EnableWindow(canCheck);
}

void CTempMailCheckerDlg::OnBnClickedBtnSwitchUser()
{
    UserSession nextUser;
    CLoginDlg loginDlg(&m_dbManager, nextUser, this);
    if (loginDlg.DoModal() == IDOK)
    {
        m_currentUser = nextUser;
        m_listResults.DeleteAllItems();
        m_editEmail.SetWindowText(_T(""));
        ApplyUserPermissions();

        CString logMsg;
        logMsg.Format(_T("[OK] Выполнена смена пользователя на: %s.\r\n"), (LPCTSTR)m_currentUser.username);
        m_editLog.SetWindowText(logMsg);
    }
}

