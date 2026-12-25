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

/// <summary>What the undo list belongs to.</summary>
class CDocument : public CObject
{
public:
    /// <summary>Whether it changed since it was saved.</summary>
    virtual BOOL IsModified() { return modified; }
    virtual void SetModifiedFlag(BOOL changed = TRUE) { modified = changed; }

private:
    BOOL modified = FALSE;
};
