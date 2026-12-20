#pragma once
#include "RedDbManager.h"

class CDbArchiveDlg : public CDialogEx {
public:
    CDbArchiveDlg(CRedDbManager* pDb, const UserSession& session, CWnd* pParent = nullptr);
    enum { IDD = IDD_DB_ARCHIVE_DIALOG };

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();
    afx_msg void OnBnClickedBtnExportBlob();
    afx_msg void OnBnClickedBtnDeleteBlob();
    afx_msg void OnBnClickedBtnClearBlobs();
    DECLARE_MESSAGE_MAP()

private:
    void RefreshFilesList();

    CRedDbManager* m_pDb;
    UserSession m_session;
    CListCtrl m_listFiles;
};
