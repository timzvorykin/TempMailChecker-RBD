#pragma once
#include "RedDbManager.h"

class CLoginDlg : public CDialogEx {
public:
    CLoginDlg(CRedDbManager* pDb, UserSession& session, CWnd* pParent = nullptr);
    enum { IDD = IDD_LOGIN_DIALOG };

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    DECLARE_MESSAGE_MAP()

private:
    CRedDbManager* m_pDb;
    UserSession& m_session;
    CComboBox m_comboUser;
    CEdit m_editPass;
};
