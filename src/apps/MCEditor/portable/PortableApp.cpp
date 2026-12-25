#include "PortableApp.h"

#include "PortableFile.h"
#include "PortableMessage.h"
#include "PortableResource.h"

const CWinApp* AfxGetApp()
{
    static const CWinApp app;
    return &app;
}

BOOL CDocument::OnNewDocument()
{
    m_strPathName.Empty();
    SetModifiedFlag(FALSE);
    return TRUE;
}

BOOL CDocument::OnOpenDocument(LPCTSTR path)
{
    CFile file;

    if (!file.Open(path, CFile::modeRead | CFile::shareDenyWrite))
    {
        AfxMessageBox(CString(path) + " was not found.", MB_ICONEXCLAMATION);
        return FALSE;
    }

    // MFC reads the document between the two.
    SetModifiedFlag(TRUE);
    SetModifiedFlag(FALSE);
    return TRUE;
}

void CDocument::SetPathName(LPCTSTR path, BOOL)
{
    m_strPathName = path;
    const int separator = (std::max)(m_strPathName.ReverseFind('\\'), m_strPathName.ReverseFind('/'));
    SetTitle(m_strPathName.Mid(separator + 1));
}

int AfxMessageBox(LPCTSTR text, UINT style, UINT)
{
    CString caption;
    caption.LoadString(AFX_IDS_APP_TITLE);
    return showMessageBox(text, caption, style);
}

int AfxMessageBox(UINT text, UINT style, UINT help)
{
    CString string;
    string.LoadString(text);
    return AfxMessageBox(static_cast<LPCTSTR>(string), style, help);
}

void AfxFormatString1(CString& text, UINT format, LPCTSTR value)
{
    text.LoadString(format);
    text.Replace("%1", value);
}
