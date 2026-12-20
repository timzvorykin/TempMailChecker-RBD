#include "pch.h"
#include "resource.h"
#include "DbArchiveDlg.h"

BEGIN_MESSAGE_MAP(CDbArchiveDlg, CDialogEx)
    ON_BN_CLICKED(IDC_BTN_EXPORT_BLOB, &CDbArchiveDlg::OnBnClickedBtnExportBlob)
    ON_BN_CLICKED(IDC_BTN_DELETE_BLOB, &CDbArchiveDlg::OnBnClickedBtnDeleteBlob)
    ON_BN_CLICKED(IDC_BTN_CLEAR_BLOBS, &CDbArchiveDlg::OnBnClickedBtnClearBlobs)
END_MESSAGE_MAP()

CDbArchiveDlg::CDbArchiveDlg(CRedDbManager* pDb, const UserSession& session, CWnd* pParent)
    : CDialogEx(IDD_DB_ARCHIVE_DIALOG, pParent), m_pDb(pDb), m_session(session) {
}

void CDbArchiveDlg::DoDataExchange(CDataExchange* pDX) {
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_LIST_DB_FILES, m_listFiles);
}

BOOL CDbArchiveDlg::OnInitDialog() {
    CDialogEx::OnInitDialog();
    m_listFiles.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    m_listFiles.InsertColumn(0, _T("ID"), LVCFMT_LEFT, 45);
    m_listFiles.InsertColumn(1, _T("Имя файла"), LVCFMT_LEFT, 210);
    m_listFiles.InsertColumn(2, _T("Тип"), LVCFMT_LEFT, 95);
    m_listFiles.InsertColumn(3, _T("Размер (Б)"), LVCFMT_RIGHT, 85);
    m_listFiles.InsertColumn(4, _T("Дата загрузки"), LVCFMT_LEFT, 140);
    m_listFiles.InsertColumn(5, _T("Автор"), LVCFMT_LEFT, 95);

    // Кнопки удаления доступны только администратору
    BOOL isAdmin = m_session.HasRole(_T("admin")) ? TRUE : FALSE;
    if (GetDlgItem(IDC_BTN_DELETE_BLOB)) GetDlgItem(IDC_BTN_DELETE_BLOB)->EnableWindow(isAdmin);
    if (GetDlgItem(IDC_BTN_CLEAR_BLOBS)) GetDlgItem(IDC_BTN_CLEAR_BLOBS)->EnableWindow(isAdmin);

    RefreshFilesList();
    return TRUE;
}

void CDbArchiveDlg::RefreshFilesList() {
    m_listFiles.DeleteAllItems();
    bool isPrivileged = m_session.HasRole(_T("admin")) || m_session.HasRole(_T("auditor"));
    std::vector<DbFileRecord> files;
    CString err;
    if (m_pDb->GetFilesListFiltered(m_session.userId, isPrivileged, files, err)) {
        for (size_t i = 0; i < files.size(); ++i) {
            CString idStr, sizeStr;
            idStr.Format(_T("%d"), files[i].id);
            sizeStr.Format(_T("%lld"), files[i].fileSize);
            int idx = m_listFiles.InsertItem((int)i, idStr);
            m_listFiles.SetItemText(idx, 1, files[i].fileName);
            m_listFiles.SetItemText(idx, 2, files[i].fileType);
            m_listFiles.SetItemText(idx, 3, sizeStr);
            m_listFiles.SetItemText(idx, 4, files[i].uploadedAt);
            m_listFiles.SetItemText(idx, 5, files[i].author);
        }
    }
}

void CDbArchiveDlg::OnBnClickedBtnExportBlob() {
    int sel = m_listFiles.GetNextItem(-1, LVNI_SELECTED);
    if (sel == -1) {
        MessageBox(_T("Выберите файл в списке!"), _T("Внимание"), MB_OK | MB_ICONINFORMATION);
        return;
    }
    int fileId = _ttoi(m_listFiles.GetItemText(sel, 0));
    CString origName, err;
    std::vector<unsigned char> blobData;

    if (!m_pDb->LoadFileBlob(fileId, origName, blobData, err)) {
        MessageBox(err, _T("Ошибка чтения BLOB"), MB_OK | MB_ICONERROR);
        return;
    }

    CFileDialog dlg(FALSE, _T("txt"), origName, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
        _T("All Files (*.*)|*.*||"), this);
    if (dlg.DoModal() == IDOK) {
        CFile outFile;
        if (outFile.Open(dlg.GetPathName(), CFile::modeCreate | CFile::modeWrite)) {
            if (!blobData.empty()) outFile.Write(blobData.data(), (UINT)blobData.size());
            outFile.Close();
            MessageBox(_T("BLOB-файл успешно выгружен на диск!"), _T("Готово"), MB_OK | MB_ICONINFORMATION);
        }
    }
}

void CDbArchiveDlg::OnBnClickedBtnDeleteBlob() {
    if (!m_session.HasRole(_T("admin"))) return;

    int sel = m_listFiles.GetNextItem(-1, LVNI_SELECTED);
    if (sel == -1) {
        MessageBox(_T("Выберите запись в списке для удаления!"), _T("Внимание"), MB_OK | MB_ICONINFORMATION);
        return;
    }
    int fileId = _ttoi(m_listFiles.GetItemText(sel, 0));
    CString fileName = m_listFiles.GetItemText(sel, 1);

    CString confirmMsg;
    confirmMsg.Format(_T("Удалить BLOB-файл «%s» (ID: %d) из базы данных?"), (LPCTSTR)fileName, fileId);
    if (MessageBox(confirmMsg, _T("Подтверждение удаления"), MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }

    CString err;
    if (m_pDb->DeleteFileBlob(fileId, err)) {
        RefreshFilesList();
    }
    else {
        MessageBox(err, _T("Ошибка удаления"), MB_OK | MB_ICONERROR);
    }
}

void CDbArchiveDlg::OnBnClickedBtnClearBlobs() {
    if (!m_session.HasRole(_T("admin"))) return;

    if (m_listFiles.GetItemCount() == 0) {
        MessageBox(_T("Архив BLOB-файлов уже пуст."), _T("Информация"), MB_OK | MB_ICONINFORMATION);
        return;
    }

    if (MessageBox(_T("Вы уверены, что хотите полностью очистить весь BLOB-архив из базы данных?"),
        _T("Очистка архива"), MB_YESNO | MB_ICONWARNING) != IDYES) {
        return;
    }

    CString err;
    if (m_pDb->ClearAllFileBlobs(err)) {
        RefreshFilesList();
        MessageBox(_T("Весь BLOB-архив успешно очищен."), _T("Готово"), MB_OK | MB_ICONINFORMATION);
    }
    else {
        MessageBox(err, _T("Ошибка очистки"), MB_OK | MB_ICONERROR);
    }
}
