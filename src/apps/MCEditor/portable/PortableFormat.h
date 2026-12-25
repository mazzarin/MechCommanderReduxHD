#pragma once

// printf's formats as the editor's Windows build writes them, wherever it runs: MSVC's "l" is 32 bits, and a CString
// may be passed as it is. CString::Format and sprintf_s go through formatText.

#include <cstdint>
#include <initializer_list>
#include <string>
#include <type_traits>

/// <summary>A value passed to a printf format.</summary>
class FormatArgument
{
public:
    /// <summary>An integer, a character or a pointer, by its bits (a negative one sign-extended).</summary>
    template <typename T>
        requires(std::is_integral_v<T> || std::is_enum_v<T>)
    FormatArgument(T value) : integer(static_cast<int64_t>(value))
    {
    }

    FormatArgument(double value) : real(value) {}
    FormatArgument(const char* value) : text(value) {}

    /// <summary>The value, in the member of its kind; the others are empty.</summary>
    int64_t integer = 0;
    double real = 0;
    const char* text = nullptr;
};

/// <summary>What printf writes for <paramref name="format"/> and <paramref name="arguments"/> on Windows.</summary>
std::string formatText(const char* format, std::initializer_list<FormatArgument> arguments);
