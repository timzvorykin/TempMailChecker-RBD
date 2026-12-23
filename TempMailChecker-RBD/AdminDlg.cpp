#include "pch.h"
#include "resource.h"
#include "AdminDlg.h"

#define IDC_EDIT_NEW_PASS_CONFIRM 5020

BEGIN_MESSAGE_MAP(CAdminDlg, CDialogEx)
    ON_BN_CLICKED(IDC_BTN_CREATE_USER, &CAdminDlg::OnBnClickedCreateUser)
    ON_BN_CLICKED(IDC_BTN_DELETE_USER, &CAdminDlg::OnBnClickedDeleteUser)
    ON_BN_CLICKED(IDC_BTN_ADMIN_ADD_DOM, &CAdminDlg::OnBnClickedAddDomain)
    ON_BN_CLICKED(IDC_BTN_ADMIN_DEL_DOM, &CAdminDlg::OnBnClickedDeleteDomain)
END_MESSAGE_MAP()

CAdminDlg::CAdminDlg(CRedDbManager* pDb, std::unordered_set<std::string>& domainsRef, CWnd* pParent)
    : CDialogEx(IDD_ADMIN_DIALOG, pParent), m_pDb(pDb), m_domainsRef(domainsRef) {
}

void CAdminDlg::DoDataExchange(CDataExchange* pDX) {
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_LIST_ADMIN_USERS, m_listUsers);
    DDX_Control(pDX, IDC_LIST_ADMIN_DOMAINS, m_listDomains);
    DDX_Control(pDX, IDC_EDIT_NEW_USER, m_editNewUser);
    DDX_Control(pDX, IDC_EDIT_NEW_PASS, m_editNewPass);
    DDX_Control(pDX, IDC_COMBO_NEW_ROLE, m_comboRole);
    DDX_Control(pDX, IDC_EDIT_NEW_DOMAIN, m_editNewDomain);
}

BOOL CAdminDlg::OnInitDialog() {
    CDialogEx::OnInitDialog();

    m_listUsers.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    m_listUsers.InsertColumn(0, _T("ID"), LVCFMT_LEFT, 40);
    m_listUsers.InsertColumn(1, _T("Логин"), LVCFMT_LEFT, 130);
    m_listUsers.InsertColumn(2, _T("Роль"), LVCFMT_LEFT, 110);

    m_listDomains.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    m_listDomains.InsertColumn(0, _T("Домен"), LVCFMT_LEFT, 260);

    m_comboRole.AddString(_T("operator"));
    m_comboRole.AddString(_T("auditor"));
    m_comboRole.AddString(_T("admin"));
    m_comboRole.SetCurSel(0);

    CFont* pFont = GetFont();
    auto makeLabel = [&](LPCTSTR text, const CRect& rc) {
        CStatic* pLbl = new CStatic();
        pLbl->Create(text, WS_CHILD | WS_VISIBLE, rc, this);
        pLbl->SetFont(pFont);
        };

    const int lblH = 15;
    const int rowGap = 6;

    // Укорачиваем оба списка снизу, чтобы освободить место под подписи
    for (CListCtrl* pList : { &m_listUsers, &m_listDomains }) {
        CRect rc;
        pList->GetWindowRect(&rc);
        ScreenToClient(&rc);
        rc.bottom -= (lblH + 2);
        pList->MoveWindow(rc);
    }

    CRect rcUser, rcPass, rcDom;
    m_editNewUser.GetWindowRect(&rcUser);   ScreenToClient(&rcUser);
    m_editNewPass.GetWindowRect(&rcPass);   ScreenToClient(&rcPass);
    m_editNewDomain.GetWindowRect(&rcDom);  ScreenToClient(&rcDom);

    // Постоянные текстовые подписи над верхними полями
    makeLabel(_T("Логин:"), CRect(rcUser.left, rcUser.top - lblH, rcUser.right, rcUser.top - 1));
    makeLabel(_T("Пароль:"), CRect(rcPass.left, rcPass.top - lblH, rcPass.right, rcPass.top - 1));
    makeLabel(_T("Домен:"), CRect(rcDom.left, rcDom.top - lblH, rcDom.right, rcDom.top - 1));

    // Подпись и поле подтверждения пароля с тем же стилем рамки WS_EX_CLIENTEDGE
    CRect rcConfLbl(rcPass.left, rcPass.bottom + rowGap, rcPass.right, rcPass.bottom + rowGap + lblH);
    makeLabel(_T("Повтор пароля:"), rcConfLbl);

    CRect rcConfirm(rcPass.left, rcConfLbl.bottom + 1, rcPass.right, rcConfLbl.bottom + 1 + rcPass.Height());
    CEdit* pConfirm = new CEdit();
    pConfirm->CreateEx(WS_EX_CLIENTEDGE, _T("EDIT"), _T(""),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL,
        rcConfirm, this, IDC_EDIT_NEW_PASS_CONFIRM);
    pConfirm->SetFont(pFont);
    pConfirm->SetWindowPos(&m_editNewPass, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

    // Сдвигаем роль и кнопки левой колонки под поле подтверждения
    const int shiftY = (rcConfirm.bottom + rowGap + 2) - (rcPass.bottom + rowGap);
    for (UINT id : { (UINT)IDC_COMBO_NEW_ROLE, (UINT)IDC_BTN_CREATE_USER, (UINT)IDC_BTN_DELETE_USER }) {
        if (CWnd* p = GetDlgItem(id)) {
            CRect rc;
            p->GetWindowRect(&rc);
            ScreenToClient(&rc);
            rc.OffsetRect(0, shiftY);
            p->MoveWindow(rc);
        }
    }

    // Расширяем обе рамки GroupBox вниз
    CWnd* pChild = GetWindow(GW_CHILD);
    while (pChild) {
        TCHAR cls[32] = { 0 };
        GetClassName(pChild->GetSafeHwnd(), cls, 32);
        if (_tcsicmp(cls, _T("Button")) == 0 && (pChild->GetStyle() & BS_TYPEMASK) == BS_GROUPBOX) {
            CRect rc;
            pChild->GetWindowRect(&rc);
            ScreenToClient(&rc);
            rc.bottom += shiftY;
            pChild->MoveWindow(rc);
        }
        pChild = pChild->GetWindow(GW_HWNDNEXT);
    }

    // Увеличиваем высоту окна и опускаем кнопку «Закрыть»
    CRect rcWin;
    GetWindowRect(&rcWin);
    MoveWindow(rcWin.left, rcWin.top, rcWin.Width(), rcWin.Height() + shiftY);
    if (CWnd* pClose = GetDlgItem(IDOK)) {
        CRect rc;
        pClose->GetWindowRect(&rc);
        ScreenToClient(&rc);
        rc.OffsetRect(0, shiftY);
        pClose->MoveWindow(rc);
    }

    RefreshUsers();
    RefreshDomains();
    return TRUE;
}

void CAdminDlg::RefreshUsers() {
    m_listUsers.DeleteAllItems();
    std::vector<UserSession> users;
    CString err;
    if (m_pDb->GetAllUsers(users, err)) {
        for (size_t i = 0; i < users.size(); ++i) {
            CString idStr;
            idStr.Format(_T("%d"), users[i].userId);
            int idx = m_listUsers.InsertItem((int)i, idStr);
            m_listUsers.SetItemText(idx, 1, users[i].username);
            m_listUsers.SetItemText(idx, 2, users[i].roles.empty() ? _T("operator") : users[i].roles[0]);
        }
    }
}

void CAdminDlg::RefreshDomains() {
    m_listDomains.DeleteAllItems();
    CString err;
    if (m_pDb->LoadActiveDomains(m_domainsRef, err)) {
        int i = 0;
        for (const auto& d : m_domainsRef) {
            CString domW(d.c_str());
            m_listDomains.InsertItem(i++, domW);
        }
    }
}
void CAdminDlg::OnBnClickedCreateUser() {
    CString login, pass, confirmPass, role, err;
    m_editNewUser.GetWindowText(login);
    m_editNewPass.GetWindowText(pass);
    GetDlgItemText(IDC_EDIT_NEW_PASS_CONFIRM, confirmPass);
    login.Trim();

    int rSel = m_comboRole.GetCurSel();
    if (rSel != CB_ERR) m_comboRole.GetLBText(rSel, role);

    if (login.IsEmpty() || pass.IsEmpty() || confirmPass.IsEmpty()) {
        MessageBox(_T("Введите логин, пароль и подтверждение пароля!"), _T("Внимание"), MB_OK | MB_ICONWARNING);
        return;
    }

    if (pass != confirmPass) {
        MessageBox(_T("Пароли не совпадают! Проверьте ввод."), _T("Ошибка"), MB_OK | MB_ICONWARNING);
        if (CWnd* p = GetDlgItem(IDC_EDIT_NEW_PASS_CONFIRM)) {
            p->SetWindowText(_T(""));
            p->SetFocus();
        }
        return;
    }

    if (m_pDb->CreateUser(login, pass, role, err)) {
        m_editNewUser.SetWindowText(_T(""));
        m_editNewPass.SetWindowText(_T(""));
        SetDlgItemText(IDC_EDIT_NEW_PASS_CONFIRM, _T(""));
        RefreshUsers();
        MessageBox(_T("Пользователь успешно создан!"), _T("Готово"), MB_OK | MB_ICONINFORMATION);
    }
    else {
        MessageBox(err, _T("Ошибка создания"), MB_OK | MB_ICONERROR);
    }
}

void CAdminDlg::OnBnClickedDeleteUser() {
    int sel = m_listUsers.GetNextItem(-1, LVNI_SELECTED);
    if (sel == -1) return;
    int uid = _ttoi(m_listUsers.GetItemText(sel, 0));
    CString err;
    if (m_pDb->DeleteUser(uid, err)) {
        RefreshUsers();
    }
    else {
        MessageBox(err, _T("Ошибка"), MB_OK | MB_ICONWARNING);
    }
}

void CAdminDlg::OnBnClickedAddDomain() {
    CString dom, err;
    m_editNewDomain.GetWindowText(dom);
    dom.Trim();
    dom.MakeLower();
    if (dom.IsEmpty() || dom.Find(_T('@')) != -1 || dom.Find(_T('.')) == -1) {
        MessageBox(_T("Введите домен без @ (например: tempmail.org)"), _T("Подсказка"), MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (m_pDb->AddDisposableDomain(dom, _T("admin_panel"), err)) {
        m_editNewDomain.SetWindowText(_T(""));
        RefreshDomains();
    }
    else {
        MessageBox(err, _T("Ошибка"), MB_OK | MB_ICONERROR);
    }
}

void CAdminDlg::OnBnClickedDeleteDomain() {
    int sel = m_listDomains.GetNextItem(-1, LVNI_SELECTED);
    if (sel == -1) return;
    CString dom = m_listDomains.GetItemText(sel, 0);
    CString err;
    if (m_pDb->DeleteDisposableDomain(dom, err)) {
        RefreshDomains();
    }
    else {
        MessageBox(err, _T("Ошибка"), MB_OK | MB_ICONERROR);
    }
}
