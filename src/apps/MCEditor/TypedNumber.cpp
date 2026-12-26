#include "stdafx.h"
#include "TypedNumber.h"

#include <cerrno>
#include <cstdlib>
#include <utility>

namespace
{
    constexpr char NOT_A_NUMBER[] = "Enter an integer.";
    constexpr char NOT_IN_RANGE[] = "Enter an integer between %d and %d.";
}

std::optional<int32_t> checkedNumber(CString typed)
{
    constexpr int DECIMAL = 10;
    typed.Trim();
    char* end = nullptr;
    errno = 0;
    const long number = std::strtol(typed, &end, DECIMAL);
    const bool isNumber = !typed.IsEmpty() && *end == '\0' && errno == 0;
    return isNumber && std::in_range<int32_t>(number) ? std::optional(static_cast<int32_t>(number)) : std::nullopt;
}

std::expected<int32_t, CString> checkedNumber(const CString& typed, int32_t least, int32_t most)
{
    const std::optional<int32_t> number = checkedNumber(typed);

    if (!number.has_value())
    {
        return std::unexpected(CString(NOT_A_NUMBER));
    }

    if (*number < least || *number > most)
    {
        CString why;
        why.Format(NOT_IN_RANGE, least, most);
        return std::unexpected(why);
    }

    return *number;
}
