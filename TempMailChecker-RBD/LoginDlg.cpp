#include "pch.h"
#include "resource.h"
#include "LoginDlg.h"

#define IDC_BTN_UNLOCK_SYSDBA 5001

class CSysdbaUnlockDlg : public CDialogEx {
public:
    CString m_sysdbaPass;
    CEdit m_editPass;

    CSysdbaUnlockDlg(CWnd* pParent = nullptr) : CDialogEx(IDD_ABOUTBOX, pParent) {}

    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();
        SetIcon(AfxGetApp()->LoadIcon(IDR_MAINFRAME), TRUE);
        SetWindowText(_T("Разблокировка учётных записей"));

        CWnd* pChild = GetWindow(GW_CHILD);
        while (pChild) { pChild->ShowWindow(SW_HIDE); pChild = pChild->GetWindow(GW_HWNDNEXT); }

        MoveWindow(0, 0, 360, 165);
        CenterWindow();

        CFont* pFont = GetFont();
        CStatic* lbl = new CStatic();
        lbl->Create(_T("Введите пароль SYSDBA от Ред БД:"), WS_CHILD | WS_VISIBLE, CRect(20, 18, 330, 38), this);
        lbl->SetFont(pFont);

        m_editPass.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL,
            CRect(20, 44, 325, 68), this, 5002);
        m_editPass.SetFont(pFont);

        CButton* btnOk = new CButton();
        btnOk->Create(_T("Разблокировать"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            CRect(105, 84, 225, 112), this, IDOK);
        btnOk->SetFont(pFont);
        SetDefID(IDOK);

        CButton* btnCancel = new CButton();
        btnCancel->Create(_T("Отмена"), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            CRect(235, 84, 325, 112), this, IDCANCEL);
        btnCancel->SetFont(pFont);

        m_editPass.SetFocus();
        return FALSE;
    }

    void OnOK() override {
        m_editPass.GetWindowText(m_sysdbaPass);
        CDialogEx::OnOK();
    }
};

BEGIN_MESSAGE_MAP(CLoginDlg, CDialogEx)
    ON_BN_CLICKED(IDC_BTN_UNLOCK_SYSDBA, &CLoginDlg::OnOK)
END_MESSAGE_MAP()

CLoginDlg::CLoginDlg(CRedDbManager* pDb, UserSession& session, CWnd* pParent)
    : CDialogEx(IDD_LOGIN_DIALOG, pParent), m_pDb(pDb), m_session(session) {
}

void CLoginDlg::DoDataExchange(CDataExchange* pDX) {
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_COMBO_LOGIN_USER, m_comboUser);
    DDX_Control(pDX, IDC_EDIT_LOGIN_PASS, m_editPass);
}

BOOL CLoginDlg::OnInitDialog() {
    CDialogEx::OnInitDialog();
    SetIcon(AfxGetApp()->LoadIcon(IDR_MAINFRAME), TRUE);

    CRect rcOk(130, 88, 230, 116);
    if (CWnd* pOk = GetDlgItem(IDOK)) {
        pOk->GetWindowRect(&rcOk);
        ScreenToClient(&rcOk);
    }

    CButton* pBtnUnlock = new CButton();
    pBtnUnlock->Create(_T("Сброс (SYSDBA)"), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        CRect(16, rcOk.top, rcOk.left - 8, rcOk.bottom),
        this, IDC_BTN_UNLOCK_SYSDBA);
    pBtnUnlock->SetFont(GetFont());

    std::vector<CString> users;
    CString err;
    if (m_pDb->GetUsernames(users, err)) {
        for (const auto& u : users) {
            m_comboUser.AddString(u);
        }
    }
    if (m_comboUser.GetCount() == 0) {
        m_comboUser.AddString(_T("admin"));
    }
    m_comboUser.SetCurSel(0);
    m_editPass.SetFocus();
    return FALSE;
}

void CLoginDlg::OnOK() {
    if (GetFocus() == GetDlgItem(IDC_BTN_UNLOCK_SYSDBA)) {
        CSysdbaUnlockDlg dlg(this);
        if (dlg.DoModal() == IDOK) {
            TCHAR szPath[MAX_PATH], buf[512];
            GetModuleFileName(NULL, szPath, MAX_PATH);
            CString iniPath(szPath);
            iniPath = iniPath.Left(iniPath.ReverseFind('\\')) + _T("\\config.ini");
            GetPrivateProfileString(_T("Database"), _T("DbPassword"), _T("admin"), buf, 512, iniPath);

            if (dlg.m_sysdbaPass == CString(buf)) {
                CString err;
                if (m_pDb->UnlockAllUsers(err)) {
                    m_comboUser.ResetContent();
                    std::vector<CString> users;
                    if (m_pDb->GetUsernames(users, err)) {
                        for (const auto& u : users) m_comboUser.AddString(u);
                    }
                    if (m_comboUser.GetCount() > 0) m_comboUser.SetCurSel(0);
                    MessageBox(_T("Все заблокированные учётные записи успешно разблокированы!"),
                        _T("Доступ восстановлен"), MB_OK | MB_ICONINFORMATION);
                }
            }
            else {
                MessageBox(_T("Неверный пароль SYSDBA!"), _T("Ошибка"), MB_OK | MB_ICONERROR);
            }
        }
        m_editPass.SetFocus();
        return;
    }

    CString user, pass, err;
    int sel = m_comboUser.GetCurSel();
    if (sel != CB_ERR) m_comboUser.GetLBText(sel, user);
    m_editPass.GetWindowText(pass);
    user.Trim();

    if (user.IsEmpty() || pass.IsEmpty()) {
        MessageBox(_T("Выберите пользователя и введите пароль!"), _T("Внимание"), MB_OK | MB_ICONWARNING);
        return;
    }

    if (m_pDb->AuthenticateUser(user, pass, m_session, err)) {
        CDialogEx::OnOK();
    }
    else {
        MessageBox(err, _T("Ошибка авторизации"), MB_OK | MB_ICONERROR);
        m_editPass.SetWindowText(_T(""));
        m_editPass.SetFocus();
    }
}
