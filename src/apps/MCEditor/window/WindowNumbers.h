#pragma once

#include <charconv>
#include <cmath>
#include <concepts>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

// Port-only (Redux HD): numbers read from the window's documents, its command line and its scripts.

/// <summary>The whole number <paramref name="text"/> is; none for anything else.</summary>
template <std::integral Number = int32_t> std::optional<Number> wholeNumberOf(std::string_view text)
{
    Number number{};
    const char* const end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, number);
    return error == std::errc() && stop == end ? std::optional(number) : std::nullopt;
}

/// <summary>The digits of <paramref name="text"/> alone, as a number's field takes them.</summary>
inline std::string digitsOf(std::string text)
{
    std::erase_if(text, [](char letter) { return letter < '0' || letter > '9'; });
    return text;
}

/// <summary>The number <paramref name="text"/> is; none for anything else.</summary>
inline std::optional<float> numberOf(const std::string& text)
{
    // std::from_chars reads no float on the Macs the game runs on.
    char* end = nullptr;
    const float number = std::strtof(text.c_str(), &end);
    return !text.empty() && end == text.c_str() + text.size() && std::isfinite(number) ? std::optional(number)
                                                                                       : std::nullopt;
}
