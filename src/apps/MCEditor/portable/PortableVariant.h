#pragma once

// Automation's VARIANT with the Var* functions the VB runtime (VbRuntime.cpp) goes through, and MFC's COleVariant and
// COleDateTime. Of Automation's rules, those for the types a FitAbl database's values have: Empty, Null, Byte, Integer,
// Long, Single, Double, Boolean, Date and String. Numbers and dates are written as an American Windows writes them.

#include "PortableHandle.h"
#include "PortableObject.h"

using VARTYPE = unsigned short;
using VARIANT_BOOL = short;
using DATE = double;
using BSTR = wchar_t*;

/// <summary>A variant's type.</summary>
enum VARENUM : VARTYPE
{
    VT_EMPTY = 0,
    VT_NULL = 1,
    VT_I2 = 2,
    VT_I4 = 3,
    VT_R4 = 4,
    VT_R8 = 5,
    VT_CY = 6,
    VT_DATE = 7,
    VT_BSTR = 8,
    VT_BOOL = 11,
    VT_DECIMAL = 14,
    VT_UI1 = 17
};

inline constexpr VARIANT_BOOL VARIANT_TRUE = -1;
inline constexpr VARIANT_BOOL VARIANT_FALSE = 0;
/// <summary>VariantChangeTypeEx's flag: a Boolean's text is True or False, not -1 or 0.</summary>
inline constexpr USHORT VARIANT_ALPHABOOL = 0x02;
/// <summary>VariantChangeTypeEx's flag: the locale's own formats, not those the user chose for it.</summary>
inline constexpr USHORT VARIANT_NOUSEROVERRIDE = 0x04;

// VarCmp's answers.
inline constexpr HRESULT VARCMP_LT = 0;
inline constexpr HRESULT VARCMP_EQ = 1;
inline constexpr HRESULT VARCMP_GT = 2;
inline constexpr HRESULT VARCMP_NULL = 3;

/// <summary>A value with its type; a string is the variant's own (VariantClear frees it).</summary>
struct tagVARIANT
{
    VARTYPE vt;
    union
    {
        BYTE bVal;
        short iVal;
        LONG lVal;
        float fltVal;
        double dblVal;
        VARIANT_BOOL boolVal;
        DATE date;
        BSTR bstrVal;
    };
};

using VARIANT = tagVARIANT;
using LPVARIANT = VARIANT*;

HRESULT VariantClear(VARIANT* value);
/// <summary><paramref name="source"/> as <paramref name="type"/>, into <paramref name="result"/>.</summary>
HRESULT VariantChangeTypeEx(VARIANT* result, const VARIANT* source, LCID locale, USHORT flags, VARTYPE type);
HRESULT VarCat(VARIANT* left, VARIANT* right, VARIANT* result);
HRESULT VarAdd(VARIANT* left, VARIANT* right, VARIANT* result);
HRESULT VarSub(VARIANT* left, VARIANT* right, VARIANT* result);
HRESULT VarMul(VARIANT* left, VARIANT* right, VARIANT* result);
HRESULT VarAbs(VARIANT* value, VARIANT* result);
HRESULT VarAnd(VARIANT* left, VARIANT* right, VARIANT* result);
HRESULT VarOr(VARIANT* left, VARIANT* right, VARIANT* result);
HRESULT VarNot(VARIANT* value, VARIANT* result);
HRESULT VarCmp(VARIANT* left, VARIANT* right, LCID locale, ULONG flags);

/// <summary>A date and time: days since 30 December 1899.</summary>
class COleDateTime
{
public:
    enum DateTimeStatus
    {
        valid = 0,
        invalid = 1,
        null = 2
    };

    COleDateTime() = default;
    COleDateTime(DATE date) : m_dt(date) {}
    COleDateTime(int year, int month, int day, int hour, int minute, int second);
    /// <summary>A file's time, in the local time.</summary>
    COleDateTime(const FILETIME& time);

    /// <summary>Now, in the local time.</summary>
    static COleDateTime GetCurrentTime();
    int GetYear() const;
    int GetMonth() const;
    int GetDay() const;
    /// <summary>The date and the time as the computer's settings have them.</summary>
    CString Format(DWORD flags = 0, LCID locale = 0) const;
    DateTimeStatus GetStatus() const { return m_status; }
    void SetStatus(DateTimeStatus status) { m_status = status; }

    DATE m_dt = 0;
    DateTimeStatus m_status = valid;
};

/// <summary>An Automation call that failed.</summary>
class COleException : public CException
{
public:
    explicit COleException(HRESULT result) : m_sc(result) {}
    BOOL GetErrorMessage(LPTSTR text, UINT size, PUINT helpContext = nullptr) const override;

    HRESULT m_sc;
};

/// <summary>A variant that frees what it holds.</summary>
class COleVariant : public tagVARIANT
{
public:
    COleVariant();
    COleVariant(const COleVariant& other);
    COleVariant(COleVariant&& other) noexcept;
    COleVariant(BYTE value);
    COleVariant(short value, VARTYPE type = VT_I2);
    COleVariant(long value, VARTYPE type = VT_I4);
    COleVariant(float value);
    COleVariant(double value);
    COleVariant(const COleDateTime& value);
    COleVariant(const char* text);
    COleVariant(const CString& text);
    ~COleVariant();

    COleVariant& operator=(const COleVariant& other);
    COleVariant& operator=(COleVariant&& other) noexcept;

    void Clear();
    /// <summary>Makes it a value of <paramref name="type"/>, or throws a COleException*.</summary>
    void ChangeType(VARTYPE type);
};
