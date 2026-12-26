#include "PortableFormat.h"
#include "PortableTypes.h"

#include <cstdio>
#include <cstring>

namespace
{
    /// <summary>What a null string prints as.</summary>
    const char* const NULL_TEXT = "(null)";
    /// <summary>The characters that may stand between a format's % and its length or type.</summary>
    const char* const FLAGS_AND_SIZES = "-+ #0123456789.*";

    /// <summary>What the C library writes for one value.</summary>
    template <typename T> std::string printed(const std::string& format, T value)
    {
        const int size = std::snprintf(nullptr, 0, format.c_str(), value);

        if (size <= 0)
        {
            return {};
        }

        std::string text(static_cast<size_t>(size), '\0');
        std::snprintf(text.data(), text.size() + 1, format.c_str(), value);
        return text;
    }

    /// <summary>How many bytes of an integer a length prefix reads (Windows': "l" is 4).</summary>
    enum class Length
    {
        Byte,
        Short,
        Long,
        LongLong
    };

    /// <summary>The length prefix at <paramref name="p"/>, stepped over.</summary>
    Length readLength(const char*& p)
    {
        Length length = Length::Long;

        if (std::strncmp(p, "I64", 3) == 0)
        {
            p += 3;
            return Length::LongLong;
        }

        if (std::strncmp(p, "I32", 3) == 0)
        {
            p += 3;
            return Length::Long;
        }

        for (;; ++p)
        {
            switch (*p)
            {
                case 'l':
                {
                    if (p[1] == 'l')
                    {
                        length = Length::LongLong;
                        ++p;
                    }

                    break;
                }
                case 'h':
                {
                    length = length == Length::Short ? Length::Byte : Length::Short;
                    break;
                }
                case 'z':
                case 'j':
                case 't':
                    length = Length::LongLong;
                    break;
                case 'w':
                case 'L':
                    break;
                default:
                    return length;
            }
        }
    }

    /// <summary><paramref name="value"/>'s low bytes, as a signed integer of <paramref name="length"/>.</summary>
    long long signedOf(int64_t value, Length length)
    {
        switch (length)
        {
            case Length::Byte:
                return static_cast<int8_t>(value);
            case Length::Short:
                return static_cast<int16_t>(value);
            case Length::Long:
                return static_cast<int32_t>(value);
            default:
                return value;
        }
    }

    /// <summary><paramref name="value"/>'s low bytes, as an unsigned integer of <paramref name="length"/>.</summary>
    unsigned long long unsignedOf(int64_t value, Length length)
    {
        switch (length)
        {
            case Length::Byte:
                return static_cast<uint8_t>(value);
            case Length::Short:
                return static_cast<uint16_t>(value);
            case Length::Long:
                return static_cast<uint32_t>(value);
            default:
                return static_cast<uint64_t>(value);
        }
    }
}

std::string formatText(const char* format, std::initializer_list<FormatArgument> arguments)
{
    std::string text;
    auto next = arguments.begin();
    const FormatArgument none(0);
    auto take = [&]() -> const FormatArgument& { return next != arguments.end() ? *next++ : none; };

    for (const char* p = format; *p != '\0';)
    {
        if (*p != '%')
        {
            text += *p++;
            continue;
        }

        ++p;
        std::string specifier = "%";

        while (*p != '\0' && std::strchr(FLAGS_AND_SIZES, *p) != nullptr)
        {
            if (*p == '*')
            {
                specifier += std::to_string(signedOf(take().integer, Length::Long));
            }
            else
            {
                specifier += *p;
            }

            ++p;
        }

        const Length length = readLength(p);

        switch (*p)
        {
            case '%':
                text += '%';
                break;
            case 'd':
            case 'i':
                text += printed(specifier + "lld", signedOf(take().integer, length));
                break;
            case 'u':
            case 'x':
            case 'X':
            case 'o':
                text += printed(specifier + "ll" + *p, unsignedOf(take().integer, length));
                break;
            case 'c':
                text += printed(specifier + "c", static_cast<int>(take().integer));
                break;
            case 's':
            {
                const char* const value = take().text;
                text += printed(specifier + "s", value != nullptr ? value : NULL_TEXT);
                break;
            }
            case 'e':
            case 'E':
            case 'f':
            case 'F':
            case 'g':
            case 'G':
                text += printed(specifier + *p, take().real);
                break;
            default:
            {
                // Not a type: MSVC writes the character alone.
                if (*p != '\0')
                {
                    text += *p;
                }

                break;
            }
        }

        if (*p != '\0')
        {
            ++p;
        }
    }

    return text;
}
