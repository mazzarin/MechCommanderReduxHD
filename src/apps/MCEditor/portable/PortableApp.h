#pragma once

// MFC's application and document as the editor's core asks them of anything: a setting kept from the last time, and who
// is told that the map changed.

#include "PortableObject.h"

/// <summary>The application: no settings are kept, so each is what the core falls back on.</summary>
class CWinApp
{
public:
    CString GetProfileString(LPCTSTR, LPCTSTR, LPCTSTR fallback) const { return fallback; }
    BOOL WriteProfileString(LPCTSTR, LPCTSTR, LPCTSTR) const { return TRUE; }
};

/// <summary>The application.</summary>
const CWinApp* AfxGetApp();

/// <summary>A document: its path and title, whether it changed since it was saved, and starting it afresh.</summary>
class CDocument : public CObject
{
public:
    /// <summary>Empties it: no path, not changed.</summary>
    /// <returns>True.</returns>
    virtual BOOL OnNewDocument();
    /// <summary>Checks that <paramref name="path"/> opens, and says so in a message when it doesn't.</summary>
    virtual BOOL OnOpenDocument(LPCTSTR path);
    const CString& GetPathName() const { return m_strPathName; }
    /// <summary>Names it <paramref name="path"/>, its title the file's name; no list of recent files is kept.</summary>
    virtual void SetPathName(LPCTSTR path, BOOL addToRecentFiles = TRUE);
    const CString& GetTitle() const { return m_strTitle; }
    virtual void SetTitle(LPCTSTR title) { m_strTitle = title; }
    /// <summary>Whether it changed since it was saved.</summary>
    virtual BOOL IsModified() { return modified; }
    virtual void SetModifiedFlag(BOOL changed = TRUE) { modified = changed; }

protected:
    CString m_strPathName;
    CString m_strTitle;

private:
    BOOL modified = FALSE;
};

/// <summary>Shows <paramref name="text"/> under the application's name.</summary>
/// <returns>The answer.</returns>
int AfxMessageBox(LPCTSTR text, UINT style = MB_OK, UINT help = 0);
int AfxMessageBox(UINT text, UINT style = MB_OK, UINT help = 0);
/// <summary>Makes <paramref name="text"/> the string <paramref name="format"/>, its %1 <paramref name="value"/>.</summary>
void AfxFormatString1(CString& text, UINT format, LPCTSTR value);
