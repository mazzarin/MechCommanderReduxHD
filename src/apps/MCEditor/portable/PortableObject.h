#pragma once

// MFC's CObject and exceptions, with the macros its classes are declared with.

#include "PortableString.h"

#include <cassert>

/// <summary>The base MFC's classes share.</summary>
class CObject
{
public:
    CObject() = default;
    CObject(const CObject&) = delete;
    CObject& operator=(const CObject&) = delete;
    virtual ~CObject() = default;
};

/// <summary>An exception thrown as a pointer; whoever catches it calls Delete.</summary>
class CException : public CObject
{
public:
    /// <summary>Its message into <paramref name="text"/> (<paramref name="size"/> characters).</summary>
    /// <returns>False when it has none.</returns>
    virtual BOOL GetErrorMessage(LPTSTR text, UINT size, PUINT helpContext = nullptr) const;
    /// <summary>Frees it.</summary>
    void Delete() { delete this; }
};

/// <summary>A file call that failed.</summary>
class CFileException : public CException
{
public:
    /// <summary>What failed.</summary>
    enum Cause
    {
        none,
        genericException,
        fileNotFound,
        badPath,
        tooManyOpenFiles,
        accessDenied,
        invalidFile,
        removeCurrentDir,
        directoryFull,
        badSeek,
        hardIO,
        sharingViolation,
        lockViolation,
        diskFull,
        endOfFile
    };

    explicit CFileException(int cause = none, LONG osError = -1, LPCTSTR fileName = nullptr);
    BOOL GetErrorMessage(LPTSTR text, UINT size, PUINT helpContext = nullptr) const override;

    int m_cause;
    LONG m_lOsError;
    CString m_strFileName;
};

/// <summary>An archive read past its end or badly.</summary>
class CArchiveException : public CException
{
public:
    enum Cause
    {
        none,
        genericException,
        readOnly,
        endOfFile,
        writeOnly
    };

    explicit CArchiveException(int cause = none, LPCTSTR fileName = nullptr);
    BOOL GetErrorMessage(LPTSTR text, UINT size, PUINT helpContext = nullptr) const override;

    int m_cause;
    CString m_strFileName;
};

// The library asks for no runtime class: dynamic_cast does.
#define DECLARE_DYNAMIC(name)
#define IMPLEMENT_DYNAMIC(name, base)

#ifndef ASSERT
#define ASSERT(condition) assert(condition)
#endif

/// <summary>TRACE's text goes to the debugger on Windows; here to the standard error stream.</summary>
template <typename... Arguments> void TRACE(const char* format, const Arguments&... arguments)
{
    std::fputs(formatText(format, {FormatArgument(arguments)...}).c_str(), stderr);
}
