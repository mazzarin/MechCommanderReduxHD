#include "PortableApp.h"

namespace
{
    /// <summary><paramref name="message"/> into the buffer a GetErrorMessage was given.</summary>
    BOOL giveMessage(const CString& message, LPTSTR text, UINT size, PUINT helpContext)
    {
        if (helpContext != nullptr)
        {
            *helpContext = 0;
        }

        if (text == nullptr || size == 0)
        {
            return FALSE;
        }

        Checked::tcsncpy_s(text, size, message, _TRUNCATE);
        return TRUE;
    }
}

BOOL CException::GetErrorMessage(LPTSTR text, UINT size, PUINT helpContext) const
{
    giveMessage(CString(), text, size, helpContext);
    return FALSE;
}

CFileException::CFileException(int cause, LONG osError, LPCTSTR fileName)
    : m_cause(cause), m_lOsError(osError), m_strFileName(fileName)
{
}

BOOL CFileException::GetErrorMessage(LPTSTR text, UINT size, PUINT helpContext) const
{
    // MFC's own texts.
    const char* format = nullptr;

    switch (m_cause)
    {
        case none:
            format = "No error occurred.";
            break;
        case fileNotFound:
            format = "%s was not found.";
            break;
        case badPath:
            format = "%s contains an incorrect path.";
            break;
        case tooManyOpenFiles:
            format = "Could not open %s because there are too many open files.";
            break;
        case accessDenied:
            format = "Access to %s was denied.";
            break;
        case badSeek:
            format = "Seek failed on %s";
            break;
        case hardIO:
            format = "A hardware I/O error was reported while accessing %s.";
            break;
        case diskFull:
            format = "Disk full while accessing %s.";
            break;
        case endOfFile:
            format = "An attempt was made to access %s past its end.";
            break;
        default:
            format = "An unknown error occurred while accessing %s.";
            break;
    }

    CString message;
    message.Format(format, m_strFileName.IsEmpty() ? CString("an unnamed file") : m_strFileName);
    return giveMessage(message, text, size, helpContext);
}

CArchiveException::CArchiveException(int cause, LPCTSTR fileName) : m_cause(cause), m_strFileName(fileName)
{
}

BOOL CArchiveException::GetErrorMessage(LPTSTR text, UINT size, PUINT helpContext) const
{
    CString message;
    message.Format(m_cause == endOfFile ? "An attempt was made to access %s past its end."
                                        : "An unknown error occurred while accessing %s.",
                   m_strFileName.IsEmpty() ? CString("an unnamed file") : m_strFileName);
    return giveMessage(message, text, size, helpContext);
}

const CWinApp* AfxGetApp()
{
    static const CWinApp app;
    return &app;
}
