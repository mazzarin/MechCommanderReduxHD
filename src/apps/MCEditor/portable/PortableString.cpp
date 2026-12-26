#include "PortableString.h"

#include "PortableResource.h"

#include "../resource.h"

#include <algorithm>
#include <cstring>

namespace
{
    /// <summary>What Trim takes off.</summary>
    const char* const BLANKS = " \t\n\v\f\r";
    /// <summary>The code page of the game's text and FitAbl.mdb's.</summary>
    constexpr UINT TEXT_CODE_PAGE = 1252;

    /// <summary>A string of MCEditor.rc's string table.</summary>
    struct StringResource
    {
        UINT id;
        const char* text;
    };

    /// <summary>The string table (src/cmake/editor_resources.cmake makes the list from MCEditor.rc).</summary>
    const StringResource STRINGS[] = {
#include "EditorStrings.inc"
        // MFC's own that the core shows.
        {AFX_IDS_UNTITLED, "Untitled"},
        {AFX_IDP_FAILED_TO_SAVE_DOC, "Failed to save document."},
    };

    /// <summary><paramref name="character"/>, an ASCII letter in lower case.</summary>
    char lower(char character)
    {
        return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a') : character;
    }

    /// <summary><paramref name="character"/>, an ASCII letter in upper case.</summary>
    char upper(char character)
    {
        return character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character;
    }

    /// <summary><paramref name="text"/>, or an empty string for null.</summary>
    const char* orEmpty(const char* text)
    {
        return text != nullptr ? text : "";
    }

    /// <summary>A find's answer as CString gives it.</summary>
    int indexOf(size_t found)
    {
        return found == std::string::npos ? -1 : static_cast<int>(found);
    }
}

const char* editorString(UINT id)
{
    const auto found = std::ranges::find(STRINGS, id, &StringResource::id);
    return found != std::end(STRINGS) ? found->text : nullptr;
}

int portableLoadString(HINSTANCE, UINT id, char* text, int size)
{
    const char* const string = editorString(id);

    if (string == nullptr || size <= 0)
    {
        return 0;
    }

    std::snprintf(text, static_cast<size_t>(size), "%s", string);
    return static_cast<int>(std::strlen(text));
}

CString::CString(const char* text) : value(orEmpty(text))
{
}

CString::CString(const char* text, int length) : value(text, static_cast<size_t>(length))
{
}

CString::CString(char character, int count) : value(static_cast<size_t>((std::max)(count, 0)), character)
{
}

CString::CString(const wchar_t* wide)
{
    if (wide == nullptr)
    {
        return;
    }

    const int size = WideCharToMultiByte(TEXT_CODE_PAGE, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    value.resize(static_cast<size_t>(size));
    WideCharToMultiByte(TEXT_CODE_PAGE, 0, wide, -1, value.data(), size, nullptr, nullptr);
    value.resize(static_cast<size_t>(size - 1));
}

CString& CString::operator=(const char* text)
{
    // Through a new string: the text may be this one's own.
    value = std::string(orEmpty(text));
    return *this;
}

CString& CString::operator=(char character)
{
    value.assign(1, character);
    return *this;
}

CString& CString::operator+=(const CString& text)
{
    value += text.value;
    return *this;
}

CString& CString::operator+=(const char* text)
{
    value += orEmpty(text);
    return *this;
}

CString& CString::operator+=(char character)
{
    value += character;
    return *this;
}

int CString::Compare(const char* text) const
{
    return std::strcmp(value.c_str(), orEmpty(text));
}

int CString::CompareNoCase(const char* text) const
{
    return _stricmp(value.c_str(), orEmpty(text));
}

CString CString::Mid(int first) const
{
    return Mid(first, GetLength());
}

CString CString::Mid(int first, int count) const
{
    first = std::clamp(first, 0, GetLength());
    count = std::clamp(count, 0, GetLength() - first);
    return CString(value.data() + first, count);
}

CString CString::Left(int count) const
{
    return Mid(0, count);
}

CString CString::Right(int count) const
{
    count = std::clamp(count, 0, GetLength());
    return Mid(GetLength() - count, count);
}

CString CString::SpanExcluding(const char* characters) const
{
    const size_t end = value.find_first_of(characters);
    return end == std::string::npos ? *this : Left(static_cast<int>(end));
}

int CString::Find(const char* text, int start) const
{
    return start < 0 || start > GetLength() ? -1 : indexOf(value.find(text, static_cast<size_t>(start)));
}

int CString::Find(char character, int start) const
{
    return start < 0 || start > GetLength() ? -1 : indexOf(value.find(character, static_cast<size_t>(start)));
}

int CString::ReverseFind(char character) const
{
    return indexOf(value.rfind(character));
}

int CString::FindOneOf(const char* characters) const
{
    return indexOf(value.find_first_of(characters));
}

int CString::Replace(const char* from, const char* to)
{
    const std::string old = orEmpty(from);
    const std::string replacement = orEmpty(to);

    if (old.empty())
    {
        return 0;
    }

    int count = 0;

    for (size_t at = value.find(old); at != std::string::npos; at = value.find(old, at + replacement.size()))
    {
        value.replace(at, old.size(), replacement);
        ++count;
    }

    return count;
}

int CString::Replace(char from, char to)
{
    const auto count = static_cast<int>(std::ranges::count(value, from));
    std::ranges::replace(value, from, to);
    return count;
}

int CString::Remove(char character)
{
    return static_cast<int>(std::erase(value, character));
}

int CString::Insert(int index, const char* text)
{
    value.insert(static_cast<size_t>(std::clamp(index, 0, GetLength())), std::string(orEmpty(text)));
    return GetLength();
}

int CString::Delete(int index, int count)
{
    index = (std::max)(index, 0);

    if (index < GetLength() && count > 0)
    {
        value.erase(static_cast<size_t>(index), static_cast<size_t>(count));
    }

    return GetLength();
}

CString& CString::MakeUpper()
{
    std::ranges::transform(value, value.begin(), upper);
    return *this;
}

CString& CString::MakeLower()
{
    std::ranges::transform(value, value.begin(), lower);
    return *this;
}

CString& CString::Trim()
{
    return Trim(BLANKS);
}

CString& CString::Trim(char character)
{
    const char characters[] = {character, '\0'};
    return Trim(characters);
}

CString& CString::Trim(const char* characters)
{
    TrimRight(characters);
    return TrimLeft(characters);
}

CString& CString::TrimLeft()
{
    return TrimLeft(BLANKS);
}

CString& CString::TrimLeft(const char* characters)
{
    value.erase(0, (std::min)(value.find_first_not_of(characters), value.size()));
    return *this;
}

CString& CString::TrimRight()
{
    return TrimRight(BLANKS);
}

CString& CString::TrimRight(char character)
{
    const char characters[] = {character, '\0'};
    return TrimRight(characters);
}

CString& CString::TrimRight(const char* characters)
{
    const size_t last = value.find_last_not_of(characters);
    value.resize(last == std::string::npos ? 0 : last + 1);
    return *this;
}

BOOL CString::LoadString(UINT id)
{
    const char* const text = editorString(id);
    value = orEmpty(text);
    return text != nullptr ? TRUE : FALSE;
}

char* CString::GetBuffer(int length)
{
    value.resize((std::max)(value.size(), static_cast<size_t>((std::max)(length, 0))));
    return value.data();
}

void CString::ReleaseBuffer(int length)
{
    value.resize(length < 0 ? std::strlen(value.c_str()) : static_cast<size_t>(length));
}

CString operator+(const CString& left, const CString& right)
{
    CString sum = left;
    sum += right;
    return sum;
}

CString operator+(const CString& left, const char* right)
{
    CString sum = left;
    sum += right;
    return sum;
}

CString operator+(const char* left, const CString& right)
{
    CString sum = left;
    sum += right;
    return sum;
}

CString operator+(const CString& left, char right)
{
    CString sum = left;
    sum += right;
    return sum;
}

CString operator+(char left, const CString& right)
{
    CString sum(left);
    sum += right;
    return sum;
}

bool operator==(const CString& left, const CString& right)
{
    return left.Compare(right) == 0;
}

bool operator==(const CString& left, const char* right)
{
    return left.Compare(right) == 0;
}

bool operator==(const char* left, const CString& right)
{
    return right.Compare(left) == 0;
}

bool operator!=(const CString& left, const CString& right)
{
    return left.Compare(right) != 0;
}

bool operator!=(const CString& left, const char* right)
{
    return left.Compare(right) != 0;
}

bool operator!=(const char* left, const CString& right)
{
    return right.Compare(left) != 0;
}

bool operator<(const CString& left, const CString& right)
{
    return left.Compare(right) < 0;
}

bool operator<(const CString& left, const char* right)
{
    return left.Compare(right) < 0;
}

bool operator>(const CString& left, const CString& right)
{
    return left.Compare(right) > 0;
}

int CStringArray::Add(const char* text)
{
    items.emplace_back(text);
    return GetUpperBound();
}

void Checked::tcsncpy_s(char* buffer, size_t size, const char* text, size_t count)
{
    const size_t length = (std::min)({std::strlen(text), count, size - 1});
    std::memcpy(buffer, text, length);
    buffer[length] = '\0';
}
