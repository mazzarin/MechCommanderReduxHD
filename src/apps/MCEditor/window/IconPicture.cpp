#include "stdafx.h"
#include "window/IconPicture.h"
#include "IconPaths.h"

#include <cmath>

namespace
{
    constexpr int32_t PIXEL_BYTES = 4;
    /// <summary>The straight lines a curve is drawn with.</summary>
    constexpr int32_t CURVE_STEPS = 16;
    constexpr float FULL = 255.0f;

    struct Spot
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    struct Line
    {
        Spot from;
        Spot to;
    };

    /// <summary>Reads a path's letters and numbers into straight lines.</summary>
    class PathReader
    {
    public:
        explicit PathReader(const char* text) : _next(text) {}

        std::vector<Line> read()
        {
            std::vector<Line> lines;
            Spot start;
            Spot current;

            while (*_next != 0)
            {
                switch (*_next++)
                {
                    case 'M':
                        start = current = spot();
                        break;
                    case 'L':
                    {
                        const Spot end = spot();
                        lines.push_back({current, end});
                        current = end;
                        break;
                    }

                    case 'C':
                    {
                        const Spot first = spot();
                        const Spot second = spot();
                        const Spot end = spot();
                        addCurve(lines, {current, first, second, end});
                        current = end;
                        break;
                    }

                    case 'Z':
                    {
                        lines.push_back({current, start});
                        current = start;
                        break;
                    }
                    default:
                        // The spaces between points.
                        break;
                }
            }

            return lines;
        }

    private:
        static void addCurve(std::vector<Line>& lines, const std::array<Spot, 4>& points)
        {
            Spot before = points[0];

            for (int32_t step = 1; step <= CURVE_STEPS; step++)
            {
                const float t = static_cast<float>(step) / CURVE_STEPS;
                const float u = 1.0f - t;
                const std::array<float, 4> parts = {u * u * u, 3.0f * u * u * t, 3.0f * u * t * t, t * t * t};
                Spot at;

                for (size_t i = 0; i < parts.size(); i++)
                {
                    at.x += parts[i] * points[i].x;
                    at.y += parts[i] * points[i].y;
                }

                lines.push_back({before, at});
                before = at;
            }
        }

        float number()
        {
            char* end = nullptr;
            const float value = std::strtof(_next, &end);
            _next = end;
            return value;
        }

        Spot spot()
        {
            const float x = number();
            const float y = number();
            return {x, y};
        }

        const char* _next;
    };

    float distanceTo(const Line& line, const Spot& spot)
    {
        const float acrossX = line.to.x - line.from.x;
        const float acrossY = line.to.y - line.from.y;
        const float length = acrossX * acrossX + acrossY * acrossY;
        const float along =
            length > 0.0f ? ((spot.x - line.from.x) * acrossX + (spot.y - line.from.y) * acrossY) / length : 0.0f;
        const float at = std::clamp(along, 0.0f, 1.0f);
        return std::hypot(spot.x - line.from.x - at * acrossX, spot.y - line.from.y - at * acrossY);
    }
}

std::vector<uint8_t> iconPicture(const char* path, float lineWidth, int32_t size)
{
    std::vector<uint8_t> pixels(static_cast<size_t>(size) * static_cast<size_t>(size) * PIXEL_BYTES);
    const std::vector<Line> lines = PathReader(path).read();
    const float scale = static_cast<float>(size) / ICON_GRID_SIZE;
    size_t next = 0;

    for (int32_t y = 0; y < size; y++)
    {
        for (int32_t x = 0; x < size; x++)
        {
            const Spot spot{(static_cast<float>(x) + 0.5f) / scale, (static_cast<float>(y) + 0.5f) / scale};
            float nearest = std::numeric_limits<float>::max();

            for (const Line& line : lines)
            {
                nearest = (std::min)(nearest, distanceTo(line, spot));
            }

            // How much of the pixel the line covers: round ends and joins, as GDI+'s pen has here.
            const float covered = std::clamp((lineWidth / 2.0f - nearest) * scale + 0.5f, 0.0f, 1.0f);

            for (int32_t i = 0; i < PIXEL_BYTES; i++)
            {
                pixels[next++] = static_cast<uint8_t>(std::lround(covered * FULL));
            }
        }
    }

    return pixels;
}
