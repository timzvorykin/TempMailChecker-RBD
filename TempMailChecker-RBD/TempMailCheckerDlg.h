#pragma once
#include "RedDbManager.h"

class CTempMailCheckerDlg : public CDialogEx {
public:
    CTempMailCheckerDlg(CWnd* pParent = nullptr);
#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_TEMPMAILCHECKER_DIALOG };
#endif

protected:
    HICON m_hIcon;
    virtual BOOL OnInitDialog();
    afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
    afx_msg void OnPaint();
    afx_msg HCURSOR OnQueryDragIcon();
    virtual void DoDataExchange(CDataExchange* pDX);
    DECLARE_MESSAGE_MAP()
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* lpMMI);
    afx_msg void OnBnClickedBtnSwitchUser();

public:
    std::unordered_set<std::string> m_disposableDomains;
    CRedDbManager m_dbManager;
    UserSession m_currentUser;

    bool IsDisposable(const CString& email) const;
    bool IsValidEmail(const CString& email) const;
    void AppendUtf8Line(std::vector<unsigned char>& buffer, const CString& str);
    CString GetAppDir() const;

    CEdit m_editEmail;
    CListCtrl m_listResults;
    CEdit m_editLog;

    afx_msg void OnBnClickedBtnCheckSingle();
    afx_msg void OnBnClickedBtnLoadFile();
    afx_msg void OnBnClickedBtnSaveFile();
    afx_msg void OnBnClickedBtnClearAll();
    afx_msg void OnBnClickedBtnAddDomain();
    afx_msg void OnBnClickedBtnDbArchive();
    virtual BOOL PreTranslateMessage(MSG* pMsg);

private:
    void ApplyUserPermissions();
};
