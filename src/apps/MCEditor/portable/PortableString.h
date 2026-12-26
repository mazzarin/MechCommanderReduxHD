#pragma once

// MFC's CString and CStringArray (char, as the editor's multibyte build has them) over the standard library.

#include "PortableFormat.h"
#include "PortableTypes.h"

#include <string>
#include <vector>

/// <summary>A string of bytes: the game's text in Windows-1252, a path in UTF-8 (the ANSI code page's on Windows).</summary>
class CString
{
public:
    CString() = default;
    CString(const char* text);
    CString(const char* text, int length);
    explicit CString(char character, int count = 1);
    /// <summary><paramref name="wide"/> in Windows-1252.</summary>
    explicit CString(const wchar_t* wide);

    CString& operator=(const char* text);
    CString& operator=(char character);

    operator const char*() const { return value.c_str(); }
    const char* GetString() const { return value.c_str(); }
    int GetLength() const { return static_cast<int>(value.size()); }
    bool IsEmpty() const { return value.empty(); }
    void Empty() { value.clear(); }
    char operator[](int index) const { return value[static_cast<size_t>(index)]; }
    char GetAt(int index) const { return value[static_cast<size_t>(index)]; }
    void SetAt(int index, char character) { value[static_cast<size_t>(index)] = character; }

    CString& operator+=(const CString& text);
    CString& operator+=(const char* text);
    CString& operator+=(char character);

    int Compare(const char* text) const;
    int CompareNoCase(const char* text) const;

    /// <summary>The characters from <paramref name="first"/> on, at most <paramref name="count"/>.</summary>
    CString Mid(int first) const;
    CString Mid(int first, int count) const;
    CString Left(int count) const;
    CString Right(int count) const;
    /// <summary>The characters before the first of <paramref name="characters"/>.</summary>
    CString SpanExcluding(const char* characters) const;

    /// <summary>Where the text is, from <paramref name="start"/> on, or -1.</summary>
    int Find(const char* text, int start = 0) const;
    int Find(char character, int start = 0) const;
    int ReverseFind(char character) const;
    int FindOneOf(const char* characters) const;

    int Replace(const char* from, const char* to);
    int Replace(char from, char to);
    int Remove(char character);
    int Insert(int index, const char* text);
    int Insert(int index, char character) { return Insert(index, CString(character)); }
    int Delete(int index, int count = 1);
    CString& MakeUpper();
    CString& MakeLower();
    CString& Trim();
    CString& Trim(char character);
    CString& Trim(const char* characters);
    CString& TrimLeft();
    CString& TrimLeft(const char* characters);
    CString& TrimRight();
    CString& TrimRight(char character);
    CString& TrimRight(const char* characters);

    /// <summary>Makes it what printf writes for <paramref name="format"/>.</summary>
    template <typename... Arguments> void Format(const char* format, const Arguments&... arguments)
    {
        value = formatText(format, {FormatArgument(arguments)...});
    }

    /// <summary>Makes it what printf writes for the string resource <paramref name="format"/>.</summary>
    template <typename... Arguments> void Format(UINT format, const Arguments&... arguments)
    {
        CString text;
        text.LoadString(format);
        value = formatText(text, {FormatArgument(arguments)...});
    }

    template <typename... Arguments> void AppendFormat(const char* format, const Arguments&... arguments)
    {
        value += formatText(format, {FormatArgument(arguments)...});
    }

    /// <summary>
    /// Makes it the editor's string <paramref name="id"/> (MCEditor.rc's string table).
    /// </summary>
    /// <returns>False, leaving it empty, when there is none.</returns>
    BOOL LoadString(UINT id);

    /// <summary>Its characters to write in, at least <paramref name="length"/>, until ReleaseBuffer.</summary>
    char* GetBuffer(int length = 0);
    /// <summary>Ends GetBuffer: it is as long as <paramref name="length"/>, or up to its first null.</summary>
    void ReleaseBuffer(int length = -1);

private:
    std::string value;
};

CString operator+(const CString& left, const CString& right);
CString operator+(const CString& left, const char* right);
CString operator+(const char* left, const CString& right);
CString operator+(const CString& left, char right);
CString operator+(char left, const CString& right);

bool operator==(const CString& left, const CString& right);
bool operator==(const CString& left, const char* right);
bool operator==(const char* left, const CString& right);
bool operator!=(const CString& left, const CString& right);
bool operator!=(const CString& left, const char* right);
bool operator!=(const char* left, const CString& right);
bool operator<(const CString& left, const CString& right);
bool operator<(const CString& left, const char* right);
bool operator>(const CString& left, const CString& right);

/// <summary>A growing list of strings.</summary>
class CStringArray
{
public:
    int Add(const char* text);
    int GetSize() const { return static_cast<int>(items.size()); }
    int GetCount() const { return GetSize(); }
    int GetUpperBound() const { return GetSize() - 1; }
    bool IsEmpty() const { return items.empty(); }
    void RemoveAll() { items.clear(); }
    const CString& GetAt(int index) const { return items[static_cast<size_t>(index)]; }
    const CString& operator[](int index) const { return items[static_cast<size_t>(index)]; }
    CString& operator[](int index) { return items[static_cast<size_t>(index)]; }

private:
    std::vector<CString> items;
};

/// <summary>The editor's string <paramref name="id"/> (MCEditor.rc's string table), or null.</summary>
const char* editorString(UINT id);

#ifndef _WIN32

/// <summary>sprintf_s: <paramref name="format"/>'s text into <paramref name="buffer"/>, cut to fit.</summary>
template <size_t Size, typename... Arguments>
int sprintf_s(char (&buffer)[Size], const char* format, const Arguments&... arguments)
{
    return std::snprintf(buffer, Size, "%s", formatText(format, {FormatArgument(arguments)...}).c_str());
}

template <typename... Arguments>
int sprintf_s(char* buffer, size_t size, const char* format, const Arguments&... arguments)
{
    return std::snprintf(buffer, size, "%s", formatText(format, {FormatArgument(arguments)...}).c_str());
}

/// <summary>strcpy_s: <paramref name="text"/> into <paramref name="buffer"/>, cut to fit.</summary>
template <size_t Size> int strcpy_s(char (&buffer)[Size], const char* text)
{
    std::snprintf(buffer, Size, "%s", text);
    return 0;
}

inline int strcpy_s(char* buffer, size_t size, const char* text)
{
    std::snprintf(buffer, size, "%s", text);
    return 0;
}

/// <summary>strncpy_s's count for "as much as fits".</summary>
inline constexpr size_t _TRUNCATE = static_cast<size_t>(-1);

#endif

/// <summary>ATL's checked string copies.</summary>
namespace Checked
{
    /// <summary>Copies <paramref name="text"/> into <paramref name="buffer"/>, cut to fit.</summary>
    void tcsncpy_s(char* buffer, size_t size, const char* text, size_t count);
}

/// <summary>LoadStringA for the editor's strings: <paramref name="id"/>'s into <paramref name="text"/>, cut to fit.</summary>
/// <returns>Its length, 0 when there is none.</returns>
int portableLoadString(HINSTANCE module, UINT id, char* text, int size);
#define LoadStringA portableLoadString

#ifndef _WIN32

/// <summary>wsprintfA, which writes 1024 characters at most.</summary>
template <typename... Arguments> int wsprintfA(char* text, const char* format, const Arguments&... arguments)
{
    constexpr size_t LONGEST = 1024;
    return std::snprintf(text, LONGEST, "%s", formatText(format, {FormatArgument(arguments)...}).c_str());
}

#endif
