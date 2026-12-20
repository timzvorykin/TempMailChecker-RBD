#pragma once
#include "resource.h"
#include "RedDbManager.h"

class CAdminDlg : public CDialogEx {
public:
    CAdminDlg(CRedDbManager* pDb, std::unordered_set<std::string>& domainsRef, CWnd* pParent = nullptr);
    enum { IDD = IDD_ADMIN_DIALOG };

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();
    afx_msg void OnBnClickedCreateUser();
    afx_msg void OnBnClickedDeleteUser();
    afx_msg void OnBnClickedAddDomain();
    afx_msg void OnBnClickedDeleteDomain();
    DECLARE_MESSAGE_MAP()

private:
    void RefreshUsers();
    void RefreshDomains();

    CRedDbManager* m_pDb;
    std::unordered_set<std::string>& m_domainsRef;
    CListCtrl m_listUsers;
    CListCtrl m_listDomains;
    CEdit m_editNewUser;
    CEdit m_editNewPass;
    CComboBox m_comboRole;
    CEdit m_editNewDomain;
};
