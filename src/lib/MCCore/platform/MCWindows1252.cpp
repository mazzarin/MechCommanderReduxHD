#include "platform/MCWindows1252.h"

namespace
{
    // UTF-8: a character's first byte says how many follow, each of those six bits of it.
    constexpr uint32_t FollowBits = 6;
    constexpr uint8_t FollowMask = 0x3f;
    constexpr uint8_t Follow = 0x80;
    constexpr uint32_t TwoBytes = 0x80;
    constexpr uint32_t ThreeBytes = 0x800;
    constexpr uint8_t LeadOfTwo = 0xc0;
    constexpr uint8_t LeadOfThree = 0xe0;
    constexpr uint8_t LeadOfFour = 0xf0;
}

std::string MCWindows1252::Utf8Of(std::string_view bytes)
{
    std::string text;
    const auto follow = [&](uint32_t bits) { text += static_cast<char>(Follow | (bits & FollowMask)); };

    for (const char letter : bytes)
    {
        // None is past 0xffff.
        const uint32_t point = CodePointOf(static_cast<uint8_t>(letter));

        if (point < TwoBytes)
        {
            text += static_cast<char>(point);
        }
        else if (point < ThreeBytes)
        {
            text += static_cast<char>(LeadOfTwo | (point >> FollowBits));
            follow(point);
        }
        else
        {
            text += static_cast<char>(LeadOfThree | (point >> (FollowBits * 2)));
            follow(point >> FollowBits);
            follow(point);
        }
    }

    return text;
}

std::optional<std::string> MCWindows1252::BytesOf(std::string_view text)
{
    std::string bytes;

    for (size_t i = 0; i < text.size();)
    {
        const auto lead = static_cast<uint8_t>(text[i++]);
        uint32_t point = lead;

        // Four bytes, or a byte that starts no character: nothing the code page has.
        if (lead >= LeadOfFour || (lead >= TwoBytes && lead < LeadOfTwo))
        {
            return std::nullopt;
        }

        if (lead >= LeadOfTwo)
        {
            const int32_t more = lead >= LeadOfThree ? 2 : 1;
            point = lead & (lead >= LeadOfThree ? 0x0fu : 0x1fu);

            for (int32_t j = 0; j < more; j++, i++)
            {
                if (i >= text.size() || (static_cast<uint8_t>(text[i]) & ~FollowMask) != Follow)
                {
                    return std::nullopt;
                }

                point = point << FollowBits | (static_cast<uint8_t>(text[i]) & FollowMask);
            }
        }

        const std::optional<uint8_t> byte = ByteOf(point);

        if (!byte.has_value())
        {
            return std::nullopt;
        }

        bytes += static_cast<char>(*byte);
    }

    return bytes;
}

size_t MCWindows1252::LengthOf(std::string_view text)
{
    const std::optional<std::string> bytes = BytesOf(text);
    return bytes.has_value() ? bytes->size() : text.size();
}
