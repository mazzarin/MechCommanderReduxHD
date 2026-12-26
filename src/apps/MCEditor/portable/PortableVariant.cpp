#include "PortableVariant.h"

#include <SDL3/SDL_time.h>

#include <algorithm>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <cwchar>
#include <limits>
#include <optional>
#include <utility>

namespace
{
    /// <summary>The digits a Single's and a Double's text has at most.</summary>
    constexpr int SINGLE_DIGITS = 7;
    constexpr int DOUBLE_DIGITS = 15;
    /// <summary>The seconds of a day.</summary>
    constexpr int SECONDS_A_DAY = 24 * 60 * 60;
    /// <summary>Day 0 of a DATE.</summary>
    constexpr std::chrono::sys_days FIRST_DAY =
        std::chrono::year_month_day{std::chrono::year(1899), std::chrono::December, std::chrono::day(30)};
    /// <summary>VT_BOOL's texts.</summary>
    const char* const TRUE_TEXT = "True";
    const char* const FALSE_TEXT = "False";

    /// <summary>A FILETIME's units, and the seconds from its start, 1601, to 1970's.</summary>
    constexpr int64_t TIME_UNITS_A_SECOND = 10'000'000;
    constexpr int64_t SECONDS_TO_1970 = 11'644'473'600;

    std::time_t secondsOf(const FILETIME& time)
    {
        const uint64_t units =
            static_cast<uint64_t>(time.dwHighDateTime) << std::numeric_limits<DWORD>::digits | time.dwLowDateTime;
        return static_cast<std::time_t>(static_cast<int64_t>(units) / TIME_UNITS_A_SECOND - SECONDS_TO_1970);
    }

    /// <summary>The local date and time <paramref name="time"/> is.</summary>
    COleDateTime localTime(std::time_t time)
    {
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &time);
#else
        localtime_r(&time, &local);
#endif
        return COleDateTime(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min,
                            (std::min)(local.tm_sec, 59));
    }

    /// <summary>A copy of <paramref name="text"/> for a variant to hold.</summary>
    BSTR newString(const wchar_t* text)
    {
        const size_t size = std::wcslen(text) + 1;
        auto* const copy = new wchar_t[size];
        std::wmemcpy(copy, text, size);
        return copy;
    }

    /// <summary>A copy of the Windows-1252 <paramref name="text"/> for a variant to hold.</summary>
    BSTR newString(const char* text)
    {
        const int size = MultiByteToWideChar(CP_ACP, 0, text, -1, nullptr, 0);
        auto* const wide = new wchar_t[static_cast<size_t>(size)];
        MultiByteToWideChar(CP_ACP, 0, text, -1, wide, size);
        return wide;
    }

    /// <summary>A String variant's text in Windows-1252.</summary>
    CString textOf(const VARIANT& value)
    {
        return CString(value.bstrVal);
    }

    /// <summary>
    /// <paramref name="value"/> as Automation writes it with at most <paramref name="precision"/> digits: plainly while
    /// the digits and the zeros before them (or the whole number) fit in that many, else as d.dddE+nn.
    /// </summary>
    std::string numberText(double value, int precision)
    {
        if (value == 0)
        {
            return "0";
        }

        // d.ddddE+nn, all the digits.
        CString scientific;
        scientific.Format("%.*E", precision - 1, std::fabs(value));
        const int mark = scientific.Find('E');
        const int exponent = std::atoi(scientific.Mid(mark + 1));
        CString digits = scientific.Left(mark);
        digits.Remove('.');
        digits.TrimRight('0');
        const int count = digits.GetLength();
        const std::string sign = value < 0 ? "-" : "";
        const int zeros = -exponent - 1;

        if (exponent >= precision || (exponent < 0 && zeros + count > precision))
        {
            CString tail;
            tail.Format("E%c%02d", exponent < 0 ? '-' : '+', std::abs(exponent));
            const CString fraction = count > 1 ? "." + digits.Mid(1) : CString();
            return sign + (digits.Left(1) + fraction + tail).GetString();
        }

        if (exponent < 0)
        {
            return sign + ("0." + CString('0', zeros) + digits).GetString();
        }

        const int whole = exponent + 1;

        if (count <= whole)
        {
            return sign + (digits + CString('0', whole - count)).GetString();
        }

        return sign + (digits.Left(whole) + "." + digits.Mid(whole)).GetString();
    }

    /// <summary>A date's day.</summary>
    std::chrono::year_month_day dayOf(DATE date)
    {
        return std::chrono::year_month_day(FIRST_DAY + std::chrono::days(static_cast<int>(date)));
    }

    /// <summary><paramref name="date"/> as an American Windows writes it: the date, the time, or both.</summary>
    CString dateText(DATE date)
    {
        // A date before day 0 counts its time forwards all the same.
        auto seconds = static_cast<int>(std::lround((std::fabs(date) - std::floor(std::fabs(date))) * SECONDS_A_DAY));

        if (seconds == SECONDS_A_DAY)
        {
            date += 1;
            seconds = 0;
        }

        const bool hasDay = static_cast<int>(date) != 0;
        CString text;

        if (hasDay || seconds == 0)
        {
            const std::chrono::year_month_day day = dayOf(date);
            text.Format("%u/%u/%d", static_cast<unsigned>(day.month()), static_cast<unsigned>(day.day()),
                        static_cast<int>(day.year()));
        }

        if (seconds != 0)
        {
            const int hour = seconds / 3600;
            text.AppendFormat("%s%d:%02d:%02d %s", text.IsEmpty() ? "" : " ", hour % 12 == 0 ? 12 : hour % 12,
                              seconds / 60 % 60, seconds % 60, hour < 12 ? "AM" : "PM");
        }

        return text;
    }

    /// <summary>The number <paramref name="text"/> is, or none.</summary>
    std::optional<double> parseNumber(CString text)
    {
        text.Trim();
        // The thousands' separators count for nothing.
        text.Remove(',');

        if (text.IsEmpty() || std::strspn(text, "+-.0123456789eE") != static_cast<size_t>(text.GetLength()))
        {
            return std::nullopt;
        }

        char* end = nullptr;
        const double number = std::strtod(text, &end);
        return *end == '\0' ? std::optional(number) : std::nullopt;
    }

    /// <summary><paramref name="value"/> as a number (Empty is 0); none for Null or a string that isn't one.</summary>
    std::optional<double> numberOf(const VARIANT& value)
    {
        switch (value.vt)
        {
            case VT_EMPTY:
                return 0;
            case VT_UI1:
                return value.bVal;
            case VT_I2:
                return value.iVal;
            case VT_I4:
                return value.lVal;
            case VT_R4:
                return value.fltVal;
            case VT_R8:
                return value.dblVal;
            case VT_DATE:
                return value.date;
            case VT_BOOL:
                return value.boolVal;
            case VT_BSTR:
                return parseNumber(textOf(value));
            default:
                return std::nullopt;
        }
    }

    /// <summary>Whether <paramref name="value"/>, rounded half to even, lies between the two limits.</summary>
    bool fits(double value, double lowest, double highest)
    {
        const double rounded = std::nearbyint(value);
        return rounded >= lowest && rounded <= highest;
    }

    /// <summary>
    /// Makes <paramref name="result"/> the number <paramref name="value"/> of <paramref name="type"/>, a whole number
    /// rounded half to even.
    /// </summary>
    HRESULT setNumber(VARIANT& result, double value, VARTYPE type)
    {
        VARIANT made{};
        made.vt = type;

        switch (type)
        {
            case VT_UI1:
            {
                if (!fits(value, 0, UCHAR_MAX))
                {
                    return DISP_E_OVERFLOW;
                }

                made.bVal = static_cast<BYTE>(std::nearbyint(value));
                break;
            }
            case VT_I2:
            {
                if (!fits(value, SHRT_MIN, SHRT_MAX))
                {
                    return DISP_E_OVERFLOW;
                }

                made.iVal = static_cast<short>(std::nearbyint(value));
                break;
            }
            case VT_I4:
            {
                if (!fits(value, INT32_MIN, INT32_MAX))
                {
                    return DISP_E_OVERFLOW;
                }

                made.lVal = static_cast<LONG>(std::nearbyint(value));
                break;
            }
            case VT_R4:
            {
                if (std::fabs(value) > FLT_MAX)
                {
                    return DISP_E_OVERFLOW;
                }

                made.fltVal = static_cast<float>(value);
                break;
            }
            case VT_R8:
                made.dblVal = value;
                break;
            case VT_DATE:
                made.date = value;
                break;
            case VT_BOOL:
                made.boolVal = value != 0 ? VARIANT_TRUE : VARIANT_FALSE;
                break;
            default:
                return DISP_E_TYPEMISMATCH;
        }

        VariantClear(&result);
        result = made;
        return S_OK;
    }

    /// <summary>Makes <paramref name="result"/> Null.</summary>
    HRESULT setNull(VARIANT& result)
    {
        VariantClear(&result);
        result.vt = VT_NULL;
        return S_OK;
    }

    /// <summary>Makes <paramref name="result"/> the string <paramref name="text"/>.</summary>
    HRESULT setText(VARIANT& result, const char* text)
    {
        BSTR const made = newString(text);
        VariantClear(&result);
        result.vt = VT_BSTR;
        result.bstrVal = made;
        return S_OK;
    }

    /// <summary>
    /// The type an operation on two numbers first tries: the wider of theirs, a string being a Double and a Single with a
    /// Long too; Booleans and Empty are Integers but beside a Byte's.
    /// </summary>
    VARTYPE widerType(VARTYPE left, VARTYPE right)
    {
        const auto either = [&](VARTYPE type) { return left == type || right == type; };

        if (either(VT_DATE))
        {
            return VT_DATE;
        }

        if (either(VT_R8) || either(VT_BSTR) || (either(VT_R4) && either(VT_I4)))
        {
            return VT_R8;
        }

        if (either(VT_R4))
        {
            return VT_R4;
        }

        if (either(VT_I4))
        {
            return VT_I4;
        }

        if (either(VT_I2) || either(VT_BOOL) || !either(VT_UI1))
        {
            return VT_I2;
        }

        return VT_UI1;
    }

    /// <summary>
    /// Makes <paramref name="result"/> the number <paramref name="value"/> of <paramref name="type"/>, or of the next wider
    /// type that holds it.
    /// </summary>
    HRESULT setWidening(VARIANT& result, double value, VARTYPE type)
    {
        for (;;)
        {
            const HRESULT set = setNumber(result, value, type);

            if (set != DISP_E_OVERFLOW)
            {
                return set;
            }

            switch (type)
            {
                case VT_UI1:
                    type = VT_I2;
                    break;
                case VT_I2:
                    type = VT_I4;
                    break;
                case VT_I4:
                case VT_R4:
                    type = VT_R8;
                    break;
                default:
                    return set;
            }
        }
    }

    /// <summary>Whether either value is Null.</summary>
    bool eitherNull(const VARIANT& left, const VARIANT& right)
    {
        return left.vt == VT_NULL || right.vt == VT_NULL;
    }

    /// <summary>The type a bitwise operation on the two works in.</summary>
    VARTYPE bitwiseType(VARTYPE left, VARTYPE right)
    {
        const auto small = [](VARTYPE type)
        { return type == VT_EMPTY || type == VT_BOOL || type == VT_I2 || type == VT_UI1; };

        if (left == right && (left == VT_BOOL || left == VT_UI1))
        {
            return left;
        }

        return small(left) && small(right) ? VT_I2 : VT_I4;
    }

    /// <summary><paramref name="value"/>'s bits as a Long (a Boolean string counts as one), or the error.</summary>
    HRESULT bitsOf(const VARIANT& value, LONG& bits)
    {
        VARIANT number{};
        HRESULT result = VariantChangeTypeEx(&number, &value, LOCALE_USER_DEFAULT, 0, VT_I4);

        if (FAILED(result) && value.vt == VT_BSTR)
        {
            result = VariantChangeTypeEx(&number, &value, LOCALE_USER_DEFAULT, 0, VT_BOOL);
            number.lVal = number.boolVal;
        }

        bits = number.lVal;
        return result;
    }

    /// <summary>Makes <paramref name="result"/> the whole number <paramref name="bits"/> of <paramref name="type"/>.</summary>
    HRESULT setBits(VARIANT& result, LONG bits, VARTYPE type)
    {
        return setNumber(result, type == VT_UI1 ? static_cast<BYTE>(bits) : bits, type);
    }

    /// <summary>And or Or: <paramref name="combine"/> on both values' bits.</summary>
    template <typename Combine>
    HRESULT bitwise(const VARIANT& left, const VARIANT& right, VARIANT& result, Combine combine)
    {
        LONG first = 0;
        LONG second = 0;

        if (const HRESULT read = bitsOf(left, first); FAILED(read))
        {
            return read;
        }

        if (const HRESULT read = bitsOf(right, second); FAILED(read))
        {
            return read;
        }

        return setBits(result, combine(first, second), bitwiseType(left.vt, right.vt));
    }
}

HRESULT VariantClear(VARIANT* value)
{
    if (value->vt == VT_BSTR)
    {
        delete[] value->bstrVal;
    }

    *value = VARIANT{};
    return S_OK;
}

HRESULT VariantChangeTypeEx(VARIANT* result, const VARIANT* source, LCID, USHORT flags, VARTYPE type)
{
    if (source->vt == type)
    {
        VARIANT copy = *source;

        if (type == VT_BSTR)
        {
            copy.bstrVal = newString(source->bstrVal != nullptr ? source->bstrVal : L"");
        }

        VariantClear(result);
        *result = copy;
        return S_OK;
    }

    if (type == VT_BSTR)
    {
        switch (source->vt)
        {
            case VT_EMPTY:
                return setText(*result, "");
            case VT_R4:
                return setText(*result, numberText(source->fltVal, SINGLE_DIGITS).c_str());
            case VT_R8:
                return setText(*result, numberText(source->dblVal, DOUBLE_DIGITS).c_str());
            case VT_DATE:
                return setText(*result, dateText(source->date));
            case VT_BOOL:
            {
                if ((flags & VARIANT_ALPHABOOL) != 0)
                {
                    return setText(*result, source->boolVal != VARIANT_FALSE ? TRUE_TEXT : FALSE_TEXT);
                }

                break;
            }
            default:
                break;
        }

        const std::optional<double> number = numberOf(*source);
        return number ? setText(*result, std::to_string(static_cast<LONG>(*number)).c_str()) : DISP_E_TYPEMISMATCH;
    }

    if (type == VT_BOOL && source->vt == VT_BSTR)
    {
        const CString text = textOf(*source);

        if (text.CompareNoCase(TRUE_TEXT) == 0 || text.CompareNoCase(FALSE_TEXT) == 0)
        {
            return setNumber(*result, text.CompareNoCase(TRUE_TEXT) == 0 ? 1 : 0, VT_BOOL);
        }
    }

    const std::optional<double> number = numberOf(*source);
    return number ? setNumber(*result, *number, type) : DISP_E_TYPEMISMATCH;
}

HRESULT VarCat(VARIANT* left, VARIANT* right, VARIANT* result)
{
    if (left->vt == VT_NULL && right->vt == VT_NULL)
    {
        return setNull(*result);
    }

    CString text;

    for (const VARIANT* const part : {left, right})
    {
        if (part->vt == VT_NULL)
        {
            continue;
        }

        COleVariant string;

        if (const HRESULT changed = VariantChangeTypeEx(&string, part, LOCALE_USER_DEFAULT, VARIANT_ALPHABOOL, VT_BSTR);
            FAILED(changed))
        {
            return changed;
        }

        text += textOf(string);
    }

    return setText(*result, text);
}

HRESULT VarAdd(VARIANT* left, VARIANT* right, VARIANT* result)
{
    if (eitherNull(*left, *right))
    {
        return setNull(*result);
    }

    if (left->vt == VT_BSTR && right->vt == VT_BSTR)
    {
        return VarCat(left, right, result);
    }

    const std::optional<double> first = numberOf(*left);
    const std::optional<double> second = numberOf(*right);
    return first && second ? setWidening(*result, *first + *second, widerType(left->vt, right->vt))
                           : DISP_E_TYPEMISMATCH;
}

HRESULT VarSub(VARIANT* left, VARIANT* right, VARIANT* result)
{
    if (eitherNull(*left, *right))
    {
        return setNull(*result);
    }

    const std::optional<double> first = numberOf(*left);
    const std::optional<double> second = numberOf(*right);
    // The time between two dates is a number of days.
    const VARTYPE type =
        left->vt == VT_DATE && right->vt == VT_DATE ? static_cast<VARTYPE>(VT_R8) : widerType(left->vt, right->vt);
    return first && second ? setWidening(*result, *first - *second, type) : DISP_E_TYPEMISMATCH;
}

HRESULT VarMul(VARIANT* left, VARIANT* right, VARIANT* result)
{
    if (eitherNull(*left, *right))
    {
        return setNull(*result);
    }

    const std::optional<double> first = numberOf(*left);
    const std::optional<double> second = numberOf(*right);
    const VARTYPE wider = widerType(left->vt, right->vt);
    return first && second
               ? setWidening(*result, *first * *second, wider == VT_DATE ? static_cast<VARTYPE>(VT_R8) : wider)
               : DISP_E_TYPEMISMATCH;
}

HRESULT VarAbs(VARIANT* value, VARIANT* result)
{
    if (value->vt == VT_NULL)
    {
        return setNull(*result);
    }

    const std::optional<double> number = numberOf(*value);
    const VARTYPE type = value->vt == VT_BOOL || value->vt == VT_EMPTY ? static_cast<VARTYPE>(VT_I2)
                         : value->vt == VT_BSTR                        ? static_cast<VARTYPE>(VT_R8)
                                                                       : value->vt;
    return number ? setWidening(*result, std::fabs(*number), type) : DISP_E_TYPEMISMATCH;
}

HRESULT VarAnd(VARIANT* left, VARIANT* right, VARIANT* result)
{
    if (eitherNull(*left, *right))
    {
        // Null And something false is that; anything else isn't known.
        const VARIANT& other = left->vt == VT_NULL ? *right : *left;
        LONG bits = 0;

        if (other.vt == VT_NULL)
        {
            return setNull(*result);
        }

        if (const HRESULT read = bitsOf(other, bits); FAILED(read))
        {
            return read;
        }

        return bits == 0 ? setBits(*result, 0, bitwiseType(other.vt, other.vt)) : setNull(*result);
    }

    return bitwise(*left, *right, *result, [](LONG first, LONG second) { return first & second; });
}

HRESULT VarOr(VARIANT* left, VARIANT* right, VARIANT* result)
{
    if (eitherNull(*left, *right))
    {
        // Null Or something true is that; anything else isn't known.
        const VARIANT& other = left->vt == VT_NULL ? *right : *left;
        LONG bits = 0;

        if (other.vt == VT_NULL)
        {
            return setNull(*result);
        }

        if (const HRESULT read = bitsOf(other, bits); FAILED(read))
        {
            return read;
        }

        return bits != 0 ? setBits(*result, bits, bitwiseType(other.vt, other.vt)) : setNull(*result);
    }

    return bitwise(*left, *right, *result, [](LONG first, LONG second) { return first | second; });
}

HRESULT VarNot(VARIANT* value, VARIANT* result)
{
    if (value->vt == VT_NULL)
    {
        return setNull(*result);
    }

    LONG bits = 0;

    if (const HRESULT read = bitsOf(*value, bits); FAILED(read))
    {
        return read;
    }

    return setBits(*result, ~bits, bitwiseType(value->vt, value->vt));
}

HRESULT VarCmp(VARIANT* left, VARIANT* right, LCID, ULONG)
{
    if (eitherNull(*left, *right))
    {
        return VARCMP_NULL;
    }

    const auto order = [](auto first, auto second)
    {
        return first < second ? VARCMP_LT : first > second ? VARCMP_GT : VARCMP_EQ;
    };

    if (left->vt == VT_BSTR || right->vt == VT_BSTR)
    {
        if (left->vt == VT_EMPTY || right->vt == VT_EMPTY || left->vt == right->vt)
        {
            const CString first = left->vt == VT_BSTR ? textOf(*left) : CString();
            const CString second = right->vt == VT_BSTR ? textOf(*right) : CString();
            return order(first.Compare(second), 0);
        }

        // A string is above any number, whatever it says.
        return left->vt == VT_BSTR ? VARCMP_GT : VARCMP_LT;
    }

    const std::optional<double> first = numberOf(*left);
    const std::optional<double> second = numberOf(*right);

    if (!first || !second)
    {
        return DISP_E_TYPEMISMATCH;
    }

    // A Single beside a Double: compared as Singles.
    if ((left->vt == VT_R4 && right->vt == VT_R8) || (left->vt == VT_R8 && right->vt == VT_R4))
    {
        return order(static_cast<float>(*first), static_cast<float>(*second));
    }

    return order(*first, *second);
}

COleDateTime::COleDateTime(int year, int month, int day, int hour, int minute, int second)
{
    const std::chrono::year_month_day date{std::chrono::year(year), std::chrono::month(static_cast<unsigned>(month)),
                                           std::chrono::day(static_cast<unsigned>(day))};

    if (!date.ok())
    {
        m_status = invalid;
        return;
    }

    const auto days = (std::chrono::sys_days(date) - FIRST_DAY).count();
    const double time = static_cast<double>((hour * 60 + minute) * 60 + second) / SECONDS_A_DAY;
    m_dt = days < 0 ? days - time : days + time;
}

COleDateTime::COleDateTime(const FILETIME& time) : COleDateTime(localTime(secondsOf(time)))
{
}

COleDateTime COleDateTime::GetCurrentTime()
{
    return localTime(std::time(nullptr));
}

CString COleDateTime::Format(DWORD, LCID) const
{
    SDL_DateFormat dates = SDL_DATE_FORMAT_YYYYMMDD;
    SDL_TimeFormat times = SDL_TIME_FORMAT_24HR;
    // Without the computer's settings, the plainest.
    SDL_GetDateTimeLocalePreferences(&dates, &times);
    const auto secondOfDay = static_cast<int>(std::lround(std::abs(m_dt - std::trunc(m_dt)) * SECONDS_A_DAY));
    const std::chrono::hh_mm_ss time{std::chrono::seconds(secondOfDay)};
    const auto hour = static_cast<int>(time.hours().count());
    const auto minute = static_cast<int>(time.minutes().count());
    const auto second = static_cast<int>(time.seconds().count());
    CString text;

    switch (dates)
    {
        case SDL_DATE_FORMAT_DDMMYYYY:
            text.Format("%d/%d/%d ", GetDay(), GetMonth(), GetYear());
            break;
        case SDL_DATE_FORMAT_MMDDYYYY:
            text.Format("%d/%d/%d ", GetMonth(), GetDay(), GetYear());
            break;
        default:
            text.Format("%d-%02d-%02d ", GetYear(), GetMonth(), GetDay());
            break;
    }

    CString clock;

    if (times == SDL_TIME_FORMAT_12HR)
    {
        const int hourOfHalf = static_cast<int>(std::chrono::make12(time.hours()).count());
        clock.Format("%d:%02d:%02d %s", hourOfHalf, minute, second, std::chrono::is_pm(time.hours()) ? "PM" : "AM");
    }
    else
    {
        clock.Format("%02d:%02d:%02d", hour, minute, second);
    }

    return text + clock;
}

int COleDateTime::GetYear() const
{
    return static_cast<int>(dayOf(m_dt).year());
}

int COleDateTime::GetMonth() const
{
    return static_cast<int>(static_cast<unsigned>(dayOf(m_dt).month()));
}

int COleDateTime::GetDay() const
{
    return static_cast<int>(static_cast<unsigned>(dayOf(m_dt).day()));
}

COleVariant::COleVariant() : tagVARIANT{}
{
}

COleVariant::COleVariant(const COleVariant& other) : tagVARIANT(other)
{
    if (vt == VT_BSTR)
    {
        bstrVal = newString(other.bstrVal != nullptr ? other.bstrVal : L"");
    }
}

COleVariant::COleVariant(COleVariant&& other) noexcept : tagVARIANT(other)
{
    static_cast<tagVARIANT&>(other) = tagVARIANT{};
}

COleVariant::COleVariant(BYTE value) : tagVARIANT{}
{
    vt = VT_UI1;
    bVal = value;
}

COleVariant::COleVariant(short value, VARTYPE type) : tagVARIANT{}
{
    vt = type;
    iVal = value;
}

COleVariant::COleVariant(long value, VARTYPE type) : tagVARIANT{}
{
    vt = type;
    lVal = static_cast<LONG>(value);
}

COleVariant::COleVariant(float value) : tagVARIANT{}
{
    vt = VT_R4;
    fltVal = value;
}

COleVariant::COleVariant(double value) : tagVARIANT{}
{
    vt = VT_R8;
    dblVal = value;
}

COleVariant::COleVariant(const COleDateTime& value) : tagVARIANT{}
{
    vt = VT_DATE;
    date = value.m_dt;
}

COleVariant::COleVariant(const char* text) : tagVARIANT{}
{
    vt = VT_BSTR;
    bstrVal = newString(text != nullptr ? text : "");
}

COleVariant::COleVariant(const CString& text) : COleVariant(text.GetString())
{
}

COleVariant::~COleVariant()
{
    VariantClear(this);
}

COleVariant& COleVariant::operator=(const COleVariant& other)
{
    COleVariant copy(other);
    std::swap(static_cast<tagVARIANT&>(*this), static_cast<tagVARIANT&>(copy));
    return *this;
}

COleVariant& COleVariant::operator=(COleVariant&& other) noexcept
{
    std::swap(static_cast<tagVARIANT&>(*this), static_cast<tagVARIANT&>(other));
    return *this;
}

void COleVariant::Clear()
{
    VariantClear(this);
}

void COleVariant::ChangeType(VARTYPE type)
{
    if (const HRESULT changed = VariantChangeTypeEx(this, this, LOCALE_USER_DEFAULT, 0, type); FAILED(changed))
    {
        throw new COleException(changed);
    }
}

BOOL COleException::GetErrorMessage(LPTSTR text, UINT size, PUINT helpContext) const
{
    if (helpContext != nullptr)
    {
        *helpContext = 0;
    }

    if (text == nullptr || size == 0)
    {
        return FALSE;
    }

    Checked::tcsncpy_s(text, size, m_sc == DISP_E_OVERFLOW ? "Out of present range." : "Type mismatch.", _TRUNCATE);
    return TRUE;
}
