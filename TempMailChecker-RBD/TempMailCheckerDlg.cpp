#include "AdminDlg.h"
#include "pch.h"
#include "framework.h"
#include "TempMailChecker.h"
#include "TempMailCheckerDlg.h"
#include "LoginDlg.h"
#include "DbArchiveDlg.h"
#include "resource.h"
#include <afxdialogex.h>
#include <algorithm>
#include <windns.h>
#pragma comment(lib, "Dnsapi.lib")

#define IDC_BTN_OPEN_DB_DIR   5010
#define IDC_LBL_SEARCH_EMAIL  5011
#define IDC_EDIT_SEARCH_EMAIL 5012
#define IDC_LBL_FILTER_STATUS 5013
#define IDC_COMBO_FILTER      5014

enum CheckFilterCategory
{
    CAT_OK = 1,
    CAT_DISPOSABLE = 2,
    CAT_INVALID = 3,
    CAT_NO_MX = 4
};

struct CheckedEmailRow
{
    CString email;
    CString status;
    CString checkedAt;
    int category;
};

static std::vector<CheckedEmailRow> g_checkedRows;
static int g_sortColumn = -1;
static bool g_sortAscending = true;

static CString MakeSortableTimestampKey(const CString& ts)
{
    if (ts.GetLength() >= 19 && ts[2] == _T('.') && ts[5] == _T('.') && ts[10] == _T(' '))
    {
        return ts.Mid(6, 4) + ts.Mid(3, 2) + ts.Mid(0, 2) + ts.Mid(11, 8);
    }
    return ts;
}

static void SortCheckedRowsByColumn(int col)
{
    if (g_sortColumn == col)
        g_sortAscending = !g_sortAscending;
    else
    {
        g_sortColumn = col;
        g_sortAscending = true;
    }

    std::stable_sort(g_checkedRows.begin(), g_checkedRows.end(),
        [col](const CheckedEmailRow& a, const CheckedEmailRow& b) {
            int cmp = 0;
            if (col == 0)
            {
                cmp = a.email.CompareNoCase(b.email);
            }
            else if (col == 1)
            {
                cmp = (a.category < b.category) ? -1 : ((a.category > b.category) ? 1 : a.status.CompareNoCase(b.status));
            }
            else if (col == 2)
            {
                CString ka = MakeSortableTimestampKey(a.checkedAt);
                CString kb = MakeSortableTimestampKey(b.checkedAt);
                cmp = ka.Compare(kb);
            }
            return g_sortAscending ? (cmp < 0) : (cmp > 0);
        });
}

static std::string LocalToUtf8(const CString& str)
{
    if (str.IsEmpty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, str, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return "";
    std::string res(len - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, str, -1, &res[0], len, nullptr, nullptr);
    return res;
}

static CString LocalFromUtf8(const char* utf8Str, int len)
{
    if (!utf8Str || len <= 0) return _T("");
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8Str, len, nullptr, 0);
    if (wlen <= 0) return _T("");
    CString res;
    LPWSTR buf = res.GetBuffer(wlen + 1);
    MultiByteToWideChar(CP_UTF8, 0, utf8Str, len, buf, wlen);
    buf[wlen] = L'\0';
    res.ReleaseBuffer();
    return res;
}
static CString FormatCurrentTimestamp()
{
    CTime now = CTime::GetCurrentTime();
    CString ts;
    ts.Format(_T("%02d.%02d.%04d %02d:%02d:%02d"),
        now.GetDay(), now.GetMonth(), now.GetYear(),
        now.GetHour(), now.GetMinute(), now.GetSecond());
    return ts;
}

static CString GetHistoryFilePath(const CString& appDir)
{
    return appDir + _T("\\checked_history.tsv");
}

static CString SanitizeTsvField(CString value)
{
    value.Replace(_T('\t'), _T(' '));
    value.Replace(_T('\r'), _T(' '));
    value.Replace(_T('\n'), _T(' '));
    return value;
}

static void SaveCheckedHistory(const CString& appDir)
{
    std::string utf8 = "\xEF\xBB\xBF";
    for (const auto& row : g_checkedRows)
    {
        CString line;
        line.Format(_T("%d\t%s\t%s\t%s\r\n"),
            row.category,
            (LPCTSTR)SanitizeTsvField(row.email),
            (LPCTSTR)SanitizeTsvField(row.status),
            (LPCTSTR)SanitizeTsvField(row.checkedAt));
        utf8 += LocalToUtf8(line);
    }

    CFile file;
    if (file.Open(GetHistoryFilePath(appDir), CFile::modeCreate | CFile::modeWrite | CFile::shareDenyWrite))
    {
        if (!utf8.empty())
            file.Write(utf8.data(), static_cast<UINT>(utf8.size()));
        file.Close();
    }
}

static bool LoadCheckedHistory(const CString& appDir)
{
    g_checkedRows.clear();
    CFile file;
    if (!file.Open(GetHistoryFilePath(appDir), CFile::modeRead | CFile::shareDenyWrite))
        return false;

    ULONGLONG fileLen = file.GetLength();
    if (fileLen == 0)
    {
        file.Close();
        return false;
    }

    std::string raw(static_cast<size_t>(fileLen), '\0');
    file.Read(&raw[0], static_cast<UINT>(fileLen));
    file.Close();

    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF)
    {
        raw.erase(0, 3);
    }

    size_t pos = 0;
    while (pos < raw.size())
    {
        size_t end = raw.find('\n', pos);
        std::string lineUtf8 = (end == std::string::npos) ? raw.substr(pos) : raw.substr(pos, end - pos);
        pos = (end == std::string::npos) ? raw.size() : end + 1;
        if (!lineUtf8.empty() && lineUtf8.back() == '\r')
            lineUtf8.pop_back();
        if (lineUtf8.empty())
            continue;

        CString line = LocalFromUtf8(lineUtf8.c_str(), static_cast<int>(lineUtf8.size()));
        int t1 = line.Find(_T('\t'));
        int t2 = (t1 != -1) ? line.Find(_T('\t'), t1 + 1) : -1;
        int t3 = (t2 != -1) ? line.Find(_T('\t'), t2 + 1) : -1;
        if (t1 == -1 || t2 == -1 || t3 == -1)
            continue;

        CheckedEmailRow row;
        row.category = _ttoi(line.Left(t1));
        row.email = line.Mid(t1 + 1, t2 - t1 - 1);
        row.status = line.Mid(t2 + 1, t3 - t2 - 1);
        row.checkedAt = line.Mid(t3 + 1);
        if (!row.email.IsEmpty())
            g_checkedRows.push_back(row);
    }

    return !g_checkedRows.empty();
}

static void RefreshFilteredResults(CWnd* pDlg, CListCtrl& listCtrl)
{
    CString query;
    if (CWnd* pSearch = pDlg->GetDlgItem(IDC_EDIT_SEARCH_EMAIL))
        pSearch->GetWindowText(query);
    query.Trim();
    query.MakeLower();

    int filterSel = 0;
    if (CComboBox* pCombo = static_cast<CComboBox*>(pDlg->GetDlgItem(IDC_COMBO_FILTER)))
    {
        int cur = pCombo->GetCurSel();
        if (cur != CB_ERR)
            filterSel = cur;
    }

    listCtrl.SetRedraw(FALSE);
    listCtrl.DeleteAllItems();

    for (const auto& row : g_checkedRows)
    {
        if (filterSel != 0 && row.category != filterSel)
            continue;
        if (!query.IsEmpty())
        {
            CString emailLow = row.email;
            emailLow.MakeLower();
            if (emailLow.Find(query) == -1)
                continue;
        }
        int idx = listCtrl.InsertItem(listCtrl.GetItemCount(), row.email);
        listCtrl.SetItemText(idx, 1, row.status);
        listCtrl.SetItemText(idx, 2, row.checkedAt);
    }

    listCtrl.SetRedraw(TRUE);
    listCtrl.Invalidate();
}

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
        DnsRecordListFree(pDnsRecord, DnsFreeRecordList);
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

class CDbConnectPromptDlg : public CDialogEx {
public:
    CString m_host, m_path, m_user, m_pass;
    CEdit m_editHost, m_editPath, m_editUser, m_editPass;

    CDbConnectPromptDlg(const CString& h, const CString& p, const CString& u, const CString& pw, CWnd* pParent = nullptr)
        : CDialogEx(IDD_ABOUTBOX, pParent), m_host(h), m_path(p), m_user(u), m_pass(pw) {
    }

    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();
        ModifyStyleEx(0, WS_EX_APPWINDOW);
        SetIcon(AfxGetApp()->LoadIcon(IDR_MAINFRAME), TRUE);
        SetWindowText(_T("Настройка подключения к Ред БД"));

        CWnd* pChild = GetWindow(GW_CHILD);
        while (pChild) { pChild->ShowWindow(SW_HIDE); pChild = pChild->GetWindow(GW_HWNDNEXT); }

        MoveWindow(0, 0, 420, 260);
        CenterWindow();

        CFont* pFont = GetFont();
        auto makeLabel = [&](LPCTSTR text, int y) {
            CStatic* lbl = new CStatic();
            lbl->Create(text, WS_CHILD | WS_VISIBLE, CRect(20, y, 140, y + 22), this);
            lbl->SetFont(pFont);
            };

        makeLabel(_T("Сервер (Host):"), 22);
        m_editHost.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, CRect(145, 20, 385, 44), this, 4001);
        m_editHost.SetFont(pFont); m_editHost.SetWindowText(m_host);

        makeLabel(_T("Путь к БД:"), 58);
        m_editPath.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, CRect(145, 56, 385, 80), this, 4002);
        m_editPath.SetFont(pFont); m_editPath.SetWindowText(m_path);

        makeLabel(_T("Логин СУБД:"), 94);
        m_editUser.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, CRect(145, 92, 385, 116), this, 4003);
        m_editUser.SetFont(pFont); m_editUser.SetWindowText(m_user);

        makeLabel(_T("Пароль SYSDBA:"), 130);
        m_editPass.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL, CRect(145, 128, 385, 152), this, 4004);
        m_editPass.SetFont(pFont); m_editPass.SetWindowText(m_pass);

        CButton* btnOk = new CButton();
        btnOk->Create(_T("Подключиться"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, CRect(145, 175, 265, 205), this, IDOK);
        btnOk->SetFont(pFont);
        SetDefID(IDOK);

        CButton* btnCancel = new CButton();
        btnCancel->Create(_T("Отмена"), WS_CHILD | WS_VISIBLE | WS_TABSTOP, CRect(275, 175, 385, 205), this, IDCANCEL);
        btnCancel->SetFont(pFont);

        m_editPass.SetFocus();
        m_editPass.SetSel(0, -1);
        return FALSE;
    }

    void OnOK() override {
        m_editHost.GetWindowText(m_host);
        m_editPath.GetWindowText(m_path);
        m_editUser.GetWindowText(m_user);
        m_editPass.GetWindowText(m_pass);
        CDialogEx::OnOK();
    }
};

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
    ON_BN_CLICKED(IDC_BTN_OPEN_DB_DIR, &CTempMailCheckerDlg::OnBnClickedBtnDbArchive)
    ON_EN_CHANGE(IDC_EDIT_SEARCH_EMAIL, &CTempMailCheckerDlg::OnBnClickedBtnDbArchive)
    ON_CBN_SELCHANGE(IDC_COMBO_FILTER, &CTempMailCheckerDlg::OnBnClickedBtnDbArchive)
    ON_NOTIFY(LVN_COLUMNCLICK, IDC_LIST_RESULTS, reinterpret_cast<void (CCmdTarget::*)(NMHDR*, LRESULT*)>(&CTempMailCheckerDlg::OnBnClickedBtnDbArchive))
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

    g_checkedRows.clear();
    m_listResults.InsertColumn(0, _T("Email"), LVCFMT_LEFT, 290);
    m_listResults.InsertColumn(1, _T("Статус"), LVCFMT_LEFT, 260);
    m_listResults.InsertColumn(2, _T("Дата проверки"), LVCFMT_LEFT, 165);
    m_listResults.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

    CString appDir = GetAppDir();
    SetCurrentDirectory(appDir);
    SetEnvironmentVariable(_T("FIREBIRD"), appDir);

    CString iniPath = appDir + _T("\\config.ini");
    TCHAR buf[512];
    GetPrivateProfileString(_T("Database"), _T("Host"), _T("localhost"), buf, 512, iniPath);
    CString host = buf;
    GetPrivateProfileString(_T("Database"), _T("Port"), _T("3050"), buf, 512, iniPath);
    CString port = buf;
    GetPrivateProfileString(_T("Database"), _T("Path"), _T("TEMPMAIL.FDB"), buf, 512, iniPath);
    CString dbPath = buf;
    if (dbPath.IsEmpty()) dbPath = _T("TEMPMAIL.FDB");

    GetPrivateProfileString(_T("Database"), _T("DbUser"), _T("SYSDBA"), buf, 512, iniPath);
    CString dbUser = buf;
    GetPrivateProfileString(_T("Database"), _T("DbPassword"), _T("admin"), buf, 512, iniPath);
    CString dbPass = buf;

    CString initSql = appDir + _T("\\sql\\init_db.sql");
    CString err;

    while (true) {
        CString realPath = dbPath;
        if (realPath.Find(_T(':')) == -1) {
            CString srcDb = appDir + _T("\\") + realPath;
            bool hasNonAscii = false;
            for (int i = 0; i < srcDb.GetLength(); ++i) {
                if (srcDb[i] > 127) { hasNonAscii = true; break; }
            }
            if (hasNonAscii) {
                CString safeDir = _T("C:\\Users\\Public\\TempMailChecker");
                CreateDirectory(safeDir, nullptr);
                CString safeDb = safeDir + _T("\\") + realPath;
                if (GetFileAttributes(safeDb) == INVALID_FILE_ATTRIBUTES &&
                    GetFileAttributes(srcDb) != INVALID_FILE_ATTRIBUTES) {
                    CopyFile(srcDb, safeDb, TRUE);
                }
                realPath = safeDb;
            }
            else {
                realPath = srcDb;
            }
        }

        CString connCStr;
        host.Trim();
        if (host.IsEmpty()) connCStr = realPath;
        else connCStr.Format(_T("%s/%s:%s"), (LPCTSTR)host, (LPCTSTR)port, (LPCTSTR)realPath);

        CT2CA connAnsi(connCStr), userAnsi(dbUser), passAnsi(dbPass);
        if (m_dbManager.ConnectOrCreate((const char*)connAnsi, (const char*)userAnsi, (const char*)passAnsi, initSql, err)) {
            WritePrivateProfileString(_T("Database"), _T("Host"), host, iniPath);
            WritePrivateProfileString(_T("Database"), _T("Path"), dbPath, iniPath);
            WritePrivateProfileString(_T("Database"), _T("DbUser"), dbUser, iniPath);
            WritePrivateProfileString(_T("Database"), _T("DbPassword"), dbPass, iniPath);
            break;
        }

        AfxMessageBox(_T("Не удалось подключиться к Ред Базе Данных:\n") + err + _T("\n\nПроверьте пароль SYSDBA и параметры подключения."), MB_ICONWARNING);
        CDbConnectPromptDlg promptDlg(host, dbPath, dbUser, dbPass, this);
        if (promptDlg.DoModal() != IDOK) {
            EndDialog(IDCANCEL);
            return FALSE;
        }
        host = promptDlg.m_host;
        dbPath = promptDlg.m_path;
        dbUser = promptDlg.m_user;
        dbPass = promptDlg.m_pass;
    }

    CLoginDlg loginDlg(&m_dbManager, m_currentUser, this);
    if (loginDlg.DoModal() != IDOK) {
        EndDialog(IDCANCEL);
        return FALSE;
    }

    ApplyUserPermissions();

    CFont* pFont = GetFont();

    CStatic* pLblSearch = new CStatic();
    pLblSearch->Create(_T("Поиск:"), WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, CRect(0, 0, 48, 26), this, IDC_LBL_SEARCH_EMAIL);
    pLblSearch->SetFont(pFont);

    CEdit* pEditSearch = new CEdit();
    pEditSearch->CreateEx(WS_EX_CLIENTEDGE, _T("EDIT"), _T(""),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        CRect(0, 0, 220, 26), this, IDC_EDIT_SEARCH_EMAIL);
    pEditSearch->SetFont(pFont);

    CStatic* pLblFilter = new CStatic();
    pLblFilter->Create(_T("Фильтр:"), WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, CRect(0, 0, 52, 26), this, IDC_LBL_FILTER_STATUS);
    pLblFilter->SetFont(pFont);

    CComboBox* pComboFilter = new CComboBox();
    pComboFilter->Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        CRect(0, 0, 210, 180), this, IDC_COMBO_FILTER);
    pComboFilter->SetFont(pFont);
    pComboFilter->AddString(_T("Все"));
    pComboFilter->AddString(_T("Корректная (OK)"));
    pComboFilter->AddString(_T("Временная (ненадёжная)"));
    pComboFilter->AddString(_T("Некорректный формат"));
    pComboFilter->AddString(_T("Нет MX"));
    pComboFilter->SetCurSel(0);

    CButton* pBtnDbDir = new CButton();
    pBtnDbDir->Create(_T("Папка БД"), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        CRect(0, 0, 90, 32), this, IDC_BTN_OPEN_DB_DIR);
    pBtnDbDir->SetFont(pFont);

    CRect rcWin;
    GetWindowRect(&rcWin);
    if (rcWin.Width() < 880)
        SetWindowPos(nullptr, 0, 0, 880, rcWin.Height(), SWP_NOMOVE | SWP_NOZORDER);
    CRect rcCli;
    GetClientRect(&rcCli);
    PostMessage(WM_SIZE, SIZE_RESTORED, MAKELPARAM(rcCli.Width(), rcCli.Height()));

    CString logMsg;
    if (m_dbManager.LoadActiveDomains(m_disposableDomains, err))
        logMsg.Format(_T("[OK] Подключено к Ред БД. Загружено %zu временных доменов.\r\n"), m_disposableDomains.size());
    else
        logMsg = _T("[ОШИБКА] ") + err + _T("\r\n");

    if (LoadCheckedHistory(appDir)) {
        logMsg.AppendFormat(_T("[OK] Восстановлено записей с прошлой сессии: %zu.\r\n"), g_checkedRows.size());
    }
    else {
        static const LPCTSTR kDemoEmails[] = {
            _T("ivan.petrov@mail.ru"),
            _T("elena.smirnova@yandex.ru"),
            _T("andrey.egorov@mivlgu.ru"),
            _T("temp.demo@mailinator.com"),
            _T("anon.demo@10minutemail.com"),
            _T("wrong-email-format.ru"),
            _T("user..dots@gmail.com"),
            _T("demo@nonexistent-domain-xyz123.ru")
        };
        CString nowStr = FormatCurrentTimestamp();
        for (LPCTSTR raw : kDemoEmails) {
            CString email(raw);
            if (!IsValidEmail(email)) {
                m_dbManager.LogCheck(email, _T(""), _T("INVALID"), m_currentUser.userId, 0, err);
                g_checkedRows.push_back({ email, _T("⚠️ НЕКОРРЕКТНЫЙ ФОРМАТ"), nowStr, CAT_INVALID });
                continue;
            }
            CString domain = email.Mid(email.Find(_T('@')) + 1);
            domain.MakeLower();
            bool isTemp = IsDisposable(email);
            bool offline = false;
            bool hasMx = !isTemp ? HasValidMxRecord(domain, offline) : false;
            if (isTemp) {
                m_dbManager.LogCheck(email, domain, _T("DISPOSABLE"), m_currentUser.userId, 0, err);
                g_checkedRows.push_back({ email, _T("❌ НЕНАДЕЖНЫЙ (временный)"), nowStr, CAT_DISPOSABLE });
            }
            else if (!hasMx) {
                m_dbManager.LogCheck(email, domain, _T("NO_MX"), m_currentUser.userId, 0, err);
                g_checkedRows.push_back({ email, _T("⚠️ ДОМЕН НЕ СУЩЕСТВУЕТ (нет MX)"), nowStr, CAT_NO_MX });
            }
            else {
                m_dbManager.LogCheck(email, domain, _T("OK"), m_currentUser.userId, 0, err);
                g_checkedRows.push_back({ email, _T("✅ ОК (постоянный)"), nowStr, CAT_OK });
            }
        }
        SaveCheckedHistory(appDir);
        logMsg.AppendFormat(_T("[DEMO] Таблица была пуста — проверено %zu демонстрационных адресов.\r\n"), g_checkedRows.size());
    }

    RefreshFilteredResults(this, m_listResults);
    m_editLog.SetWindowText(logMsg);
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
    }
    else {
        CDialogEx::OnPaint();
    }
}

HCURSOR CTempMailCheckerDlg::OnQueryDragIcon() {
    return static_cast<HCURSOR>(m_hIcon);
}

static bool IsAsciiLetter(wchar_t ch) { return (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z'); }
static bool IsAsciiDigit(wchar_t ch) { return (ch >= L'0' && ch <= L'9'); }
static bool IsAsciiAlnum(wchar_t ch) { return IsAsciiLetter(ch) || IsAsciiDigit(ch); }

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

    CString dotTld = _T(".") + tld;
    CString beforeTld = domain.Left(lastDotPos);
    if (beforeTld.GetLength() >= dotTld.GetLength() &&
        beforeTld.Right(dotTld.GetLength()).CompareNoCase(dotTld) == 0)
        return false;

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

    CString nowStr = FormatCurrentTimestamp();
    if (!IsValidEmail(email)) {
        m_dbManager.LogCheck(email, _T(""), _T("INVALID"), m_currentUser.userId, 0, err);
        g_checkedRows.insert(g_checkedRows.begin(), { email, _T("⚠️ НЕКОРРЕКТНЫЙ ФОРМАТ"), nowStr, CAT_INVALID });
        SaveCheckedHistory(GetAppDir());
        RefreshFilteredResults(this, m_listResults);
        MessageBox(_T("Некорректный формат email-адреса!"), _T("Ошибка"), MB_OK | MB_ICONWARNING);
        return;
    }

    CString domain = email.Mid(email.Find(_T('@')) + 1);
    domain.MakeLower();
    bool isTemp = IsDisposable(email);
    bool offline = false;
    bool hasMx = !isTemp ? HasValidMxRecord(domain, offline) : false;

    CString status, dbResult;
    int category = CAT_OK;
    if (isTemp) {
        status = _T("❌ НЕНАДЕЖНЫЙ (временный)");
        dbResult = _T("DISPOSABLE");
        category = CAT_DISPOSABLE;
    }
    else if (!hasMx) {
        status = _T("⚠️ ДОМЕН НЕ СУЩЕСТВУЕТ (нет MX)");
        dbResult = _T("NO_MX");
        category = CAT_NO_MX;
    }
    else {
        status = _T("✅ ОК (постоянный)");
        dbResult = _T("OK");
        category = CAT_OK;
    }

    m_dbManager.LogCheck(email, domain, dbResult, m_currentUser.userId, 0, err);
    g_checkedRows.insert(g_checkedRows.begin(), { email, status, nowStr, category });
    SaveCheckedHistory(GetAppDir());
    RefreshFilteredResults(this, m_listResults);

    CString logMsg;
    m_editLog.GetWindowText(logMsg);
    logMsg.AppendFormat(_T("✅ Проверен и записан в БД [%s]: %s → %s\r\n"),
        (LPCTSTR)nowStr, (LPCTSTR)email, (LPCTSTR)status);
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

    CStdioFile file;
    if (!file.Open(filePath, CFile::modeRead | CFile::shareDenyWrite)) return;

    std::vector<CheckedEmailRow> batchRows;
    CString line;
    int processedCount = 0, tempCount = 0, invalidCount = 0;
    while (file.ReadString(line)) {
        line.Trim();
        if (line.IsEmpty()) continue;

        CString nowStr = FormatCurrentTimestamp();
        if (!IsValidEmail(line)) {
            batchRows.push_back({ line, _T("⚠️ НЕКОРРЕКТНЫЙ ФОРМАТ"), nowStr, CAT_INVALID });
            m_dbManager.LogCheck(line, _T(""), _T("INVALID"), m_currentUser.userId, dbFileId, err);
            invalidCount++;
            continue;
        }
        CString domain = line.Mid(line.Find(_T('@')) + 1);
        domain.MakeLower();
        bool isTemp = IsDisposable(line);
        if (isTemp) tempCount++;
        batchRows.push_back({
            line,
            isTemp ? _T("❌ НЕНАДЕЖНЫЙ (временный)") : _T("✅ ОК (постоянный)"),
            nowStr,
            isTemp ? CAT_DISPOSABLE : CAT_OK
            });
        m_dbManager.LogCheck(line, domain, isTemp ? _T("DISPOSABLE") : _T("OK"), m_currentUser.userId, dbFileId, err);
        processedCount++;
    }
    file.Close();

    g_checkedRows.insert(g_checkedRows.begin(), batchRows.begin(), batchRows.end());
    SaveCheckedHistory(GetAppDir());
    RefreshFilteredResults(this, m_listResults);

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

    std::vector<unsigned char> reportBuf = { 0xEF, 0xBB, 0xBF };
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
        line.Format(_T("%-4d  %-40s %-28s %s"), i + 1,
            (LPCTSTR)m_listResults.GetItemText(i, 0),
            (LPCTSTR)m_listResults.GetItemText(i, 1),
            (LPCTSTR)m_listResults.GetItemText(i, 2));
        AppendUtf8Line(reportBuf, line);
    }

    CFile file;
    if (file.Open(dlg.GetPathName(), CFile::modeCreate | CFile::modeWrite)) {
        file.Write(reportBuf.data(), (UINT)reportBuf.size());
        file.Close();
    }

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
    const MSG* pMsg = GetCurrentMessage();
    if (pMsg && pMsg->message == WM_NOTIFY && pMsg->lParam != 0) {
        NMLISTVIEW* pLv = reinterpret_cast<NMLISTVIEW*>(pMsg->lParam);
        if (pLv->hdr.idFrom == IDC_LIST_RESULTS && pLv->hdr.code == LVN_COLUMNCLICK) {
            SortCheckedRowsByColumn(pLv->iSubItem);
            RefreshFilteredResults(this, m_listResults);
            return;
        }
    }
    if (pMsg && pMsg->message == WM_COMMAND) {
        UINT ctrlId = LOWORD(pMsg->wParam);
        if (ctrlId == IDC_EDIT_SEARCH_EMAIL || ctrlId == IDC_COMBO_FILTER) {
            RefreshFilteredResults(this, m_listResults);
            return;
        }
        if (ctrlId == IDC_BTN_OPEN_DB_DIR) {
            CString appDir = GetAppDir();
            CString iniPath = appDir + _T("\\config.ini");
            TCHAR buf[512];
            GetPrivateProfileString(_T("Database"), _T("Path"), _T("TEMPMAIL.FDB"), buf, 512, iniPath);
            CString dbPath = buf;
            if (dbPath.IsEmpty()) dbPath = _T("TEMPMAIL.FDB");

            if (dbPath.Find(_T(':')) == -1) {
                CString srcDb = appDir + _T("\\") + dbPath;
                bool hasNonAscii = false;
                for (int i = 0; i < srcDb.GetLength(); ++i) {
                    if (srcDb[i] > 127) { hasNonAscii = true; break; }
                }
                dbPath = hasNonAscii ? (_T("C:\\Users\\Public\\TempMailChecker\\") + dbPath) : srcDb;
            }

            CString param;
            param.Format(_T("/select,\"%s\""), (LPCTSTR)dbPath);
            ShellExecute(NULL, _T("open"), _T("explorer.exe"), param, NULL, SW_SHOWNORMAL);
            return;
        }
    }

    CDbArchiveDlg archiveDlg(&m_dbManager, m_currentUser, this);
    archiveDlg.DoModal();
}

void CTempMailCheckerDlg::OnBnClickedBtnClearAll() {
    if (!g_checkedRows.empty() &&
        MessageBox(_T("Очистить таблицу результатов?"), _T("Подтверждение"), MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    m_editEmail.SetWindowText(_T(""));
    SetDlgItemText(IDC_EDIT_SEARCH_EMAIL, _T(""));
    if (CComboBox* pCombo = static_cast<CComboBox*>(GetDlgItem(IDC_COMBO_FILTER)))
        pCombo->SetCurSel(0);
    g_checkedRows.clear();
    SaveCheckedHistory(GetAppDir());
    m_listResults.DeleteAllItems();
    m_editEmail.SetFocus();
}

void CTempMailCheckerDlg::OnGetMinMaxInfo(MINMAXINFO* lpMMI) {
    lpMMI->ptMinTrackSize.x = 880;
    lpMMI->ptMinTrackSize.y = 500;
    CDialogEx::OnGetMinMaxInfo(lpMMI);
}

void CTempMailCheckerDlg::OnSize(UINT nType, int cx, int cy) {
    CDialogEx::OnSize(nType, cx, cy);
    if (!IsWindow(m_listResults.GetSafeHwnd()) || cx <= 0 || cy <= 0)
        return;

    const int margin = 11, topBarH = 38, filterBarH = 26;
    const int btnW1 = 100, btnW2 = 125, btnW3 = 115, gap = 8;

    int rightBtnsTotal = btnW1 + btnW2 + btnW3 + gap * 3;
    int editW = max(120, cx - margin * 2 - rightBtnsTotal);
    if (CWnd* p = GetDlgItem(IDC_EDIT_EMAIL))       p->MoveWindow(margin, margin, editW, topBarH);
    int xPos = margin + editW + gap;
    if (CWnd* p = GetDlgItem(IDC_BTN_CHECK_SINGLE)) p->MoveWindow(xPos, margin, btnW1, topBarH); xPos += btnW1 + gap;
    if (CWnd* p = GetDlgItem(IDC_BTN_LOAD_FILE))    p->MoveWindow(xPos, margin, btnW2, topBarH); xPos += btnW2 + gap;
    if (CWnd* p = GetDlgItem(IDC_BTN_ADMIN_PANEL))  p->MoveWindow(xPos, margin, btnW3, topBarH);

    int filterY = margin + topBarH + gap;
    int lblSearchW = 46, lblFilterW = 52, comboW = 205;
    int searchW = max(140, cx - margin * 2 - lblSearchW - lblFilterW - comboW - gap * 3);
    int fx = margin;
    if (CWnd* p = GetDlgItem(IDC_LBL_SEARCH_EMAIL))  p->MoveWindow(fx, filterY, lblSearchW, filterBarH); fx += lblSearchW + gap;
    if (CWnd* p = GetDlgItem(IDC_EDIT_SEARCH_EMAIL)) p->MoveWindow(fx, filterY, searchW, filterBarH);    fx += searchW + gap;
    if (CWnd* p = GetDlgItem(IDC_LBL_FILTER_STATUS)) p->MoveWindow(fx, filterY, lblFilterW, filterBarH); fx += lblFilterW + gap;
    if (CWnd* p = GetDlgItem(IDC_COMBO_FILTER))      p->MoveWindow(fx, filterY + 1, comboW, 180);

    int logH = 120, midBarH = 32;
    int logY = cy - margin - logH;
    int midY = logY - gap - midBarH;
    if (CWnd* p = GetDlgItem(IDC_EDIT_LOG)) p->MoveWindow(margin, logY, cx - margin * 2, logH);

    CWnd* pSwitch = GetDlgItem(IDC_BTN_SWITCH_USER);
    CWnd* pDbDir = GetDlgItem(IDC_BTN_OPEN_DB_DIR);
    int bSaveW = 135, bArchW = 135, bDbDirW = pDbDir ? 90 : 0, bSwitchW = pSwitch ? 155 : 0, bClearW = 100;

    if (CWnd* p = GetDlgItem(IDC_BTN_SAVE_FILE))   p->MoveWindow(margin, midY, bSaveW, midBarH);
    if (CWnd* p = GetDlgItem(IDC_BTN_DB_ARCHIVE))  p->MoveWindow(margin + bSaveW + gap, midY, bArchW, midBarH);
    if (pDbDir) pDbDir->MoveWindow(margin + bSaveW + bArchW + gap * 2, midY, bDbDirW, midBarH);
    if (CWnd* p = GetDlgItem(IDC_BTN_CLEAR_ALL))   p->MoveWindow(cx - margin - bClearW, midY, bClearW, midBarH);
    if (pSwitch) pSwitch->MoveWindow(cx - margin - bClearW - gap - bSwitchW, midY, bSwitchW, midBarH);

    int infoX = margin + bSaveW + bArchW + (pDbDir ? (bDbDirW + gap) : 0) + gap * 2;
    int infoW = max(60, cx - margin - bClearW - (pSwitch ? (bSwitchW + gap) : 0) - gap - infoX);
    if (CWnd* p = GetDlgItem(IDC_STATIC_USER_INFO)) p->MoveWindow(infoX, midY + 7, infoW, 20);

    int listY = filterY + filterBarH + gap;
    int listH = max(80, midY - gap - listY);
    int listW = cx - margin * 2;
    m_listResults.MoveWindow(margin, listY, listW, listH, FALSE);

    int col0 = max(220, (listW * 42) / 100);
    int col1 = max(200, (listW * 35) / 100);
    m_listResults.SetColumnWidth(0, col0);
    m_listResults.SetColumnWidth(1, col1);
    m_listResults.SetColumnWidth(2, LVSCW_AUTOSIZE_USEHEADER);

    Invalidate(TRUE);
}

BOOL CTempMailCheckerDlg::PreTranslateMessage(MSG* pMsg) {
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN) {
        if (GetFocus() == GetDlgItem(IDC_EDIT_EMAIL))
            OnBnClickedBtnCheckSingle();
        return TRUE;
    }
    return CDialogEx::PreTranslateMessage(pMsg);
}

void CTempMailCheckerDlg::ApplyUserPermissions() {
    CString rolesStr;
    for (size_t i = 0; i < m_currentUser.roles.size(); ++i) {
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

void CTempMailCheckerDlg::OnBnClickedBtnSwitchUser() {
    UserSession nextUser;
    CLoginDlg loginDlg(&m_dbManager, nextUser, this);
    if (loginDlg.DoModal() == IDOK) {
        m_currentUser = nextUser;
        m_editEmail.SetWindowText(_T(""));
        SetDlgItemText(IDC_EDIT_SEARCH_EMAIL, _T(""));
        if (CComboBox* pCombo = static_cast<CComboBox*>(GetDlgItem(IDC_COMBO_FILTER)))
            pCombo->SetCurSel(0);
        ApplyUserPermissions();
        LoadCheckedHistory(GetAppDir());
        RefreshFilteredResults(this, m_listResults);

        CString logMsg;
        logMsg.Format(_T("[OK] Выполнена смена пользователя на: %s.\r\n"), (LPCTSTR)m_currentUser.username);
        m_editLog.SetWindowText(logMsg);
    }
}
