#include "pch.h"
#include "resource.h"
#include "LoginDlg.h"

BEGIN_MESSAGE_MAP(CLoginDlg, CDialogEx)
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
