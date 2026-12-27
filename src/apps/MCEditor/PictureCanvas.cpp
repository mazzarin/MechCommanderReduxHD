#include "stdafx.h"
#include "PictureCanvas.h"
#include "mission/MCDropZone.h"
#include "mission/MCMissionSource.h"
#include "platform/MCWindows1252.h"

#include <array>
#include <cmath>
#include <set>

namespace raster = MCMapPictureRaster;

namespace
{
    /// <summary>The ways a unit faces (MCMissionWords::Facings) on the picture.</summary>
    constexpr std::array<raster::MCPoint, MCMissionWords::Facings.size()> FACINGS = {
        {{1, 0}, {0, -1}, {-1, 0}, {0, 1}}};
    /// <summary>The pixels a name keeps clear around it, and how far it's from what it names.</summary>
    constexpr int32_t NAME_ROOM = 1;
    constexpr int32_t NAME_GAP = 3;
}

PictureCanvas::PictureCanvas(const PictureFont& font) : _font(font)
{
}

void PictureCanvas::start(int32_t width, int32_t height, const PictureBox& frame)
{
    _image = raster::MCImage(width, height);
    _frame = frame;

    for (int32_t y = 0; y < height; y++)
    {
        for (int32_t x = 0; x < width; x++)
        {
            set(x, y, PICTURE_PAPER, 1.0);
        }
    }
}

void PictureCanvas::set(int32_t x, int32_t y, const Rgb& color, double share)
{
    if (x >= 0 && y >= 0 && x < _image.Width && y < _image.Height && share > 0.0)
    {
        raster::PaintPixel(_image, _image.Index(x, y), color, (std::min)(share, 1.0));
    }
}

PictureBox PictureCanvas::around(const Point& at, double radius)
{
    return {static_cast<int32_t>(std::floor(at.X - radius)) - 1, static_cast<int32_t>(std::floor(at.Y - radius)) - 1,
            static_cast<int32_t>(std::ceil(at.X + radius)) + 1, static_cast<int32_t>(std::ceil(at.Y + radius)) + 1};
}

void PictureCanvas::disc(const Point& at, double radius, const Rgb& color, double share)
{
    fill(around(at, radius), color, share, [&](const Point& p) { return raster::CircleDistance(p, at, radius); });
}

void PictureCanvas::ring(const Point& at, double radius, double width, const Rgb& color, double share)
{
    fill(around(at, radius + width), color, share,
         [&](const Point& p) { return std::abs(raster::CircleDistance(p, at, radius)) - width / 2; });
}

void PictureCanvas::line(const Point& a, const Point& b, double width, const Rgb& color, double share)
{
    const PictureBox from = around(a, width);
    const PictureBox to = around(b, width);
    const PictureBox box = {(std::min)(from.left, to.left), (std::min)(from.top, to.top),
                            (std::max)(from.right, to.right), (std::max)(from.bottom, to.bottom)};
    // A long line's box is mostly empty: each row is looked at only beside the stretch of the line that is near it.
    const double reach = width / 2 + 1;
    const auto acrossAt = [&](double down)
    { return a.X + (b.X - a.X) * (std::clamp)((down - a.Y) / (b.Y - a.Y), 0.0, 1.0); };

    for (int32_t row = (std::max)(box.top, _frame.top); row < (std::min)(box.bottom, _frame.bottom); row++)
    {
        const bool isLevel = a.Y == b.Y;
        const double first = isLevel ? a.X : acrossAt(row + 0.5 - reach);
        const double last = isLevel ? b.X : acrossAt(row + 0.5 + reach);
        const PictureBox stretch = {
            (std::max)(box.left, static_cast<int32_t>(std::floor((std::min)(first, last) - reach)) - 1), row,
            (std::min)(box.right, static_cast<int32_t>(std::ceil((std::max)(first, last) + reach)) + 1), row + 1};
        fill(stretch, color, share, [&](const Point& p) { return raster::SegmentDistance(p, a, b) - width / 2; });
    }
}

void PictureCanvas::square(const Point& at, double half, const Rgb& color)
{
    fill(around(at, half), color, 1.0,
         [&](const Point& p) { return (std::max)(std::abs(p.X - at.X), std::abs(p.Y - at.Y)) - half; });
}

void PictureCanvas::unit(const Point& at, double radius, const Rgb& color, int32_t facing)
{
    constexpr double NOSE = 1.7;
    const Point way = facing >= 0 && facing < static_cast<int32_t>(FACINGS.size())
                          ? FACINGS[static_cast<size_t>(facing)]
                          : FACINGS[0];
    const Point nose = {at.X + way.X * radius * NOSE, at.Y + way.Y * radius * NOSE};
    line(at, nose, 4.0, PICTURE_INK);
    disc(at, radius + 1.2, PICTURE_INK);
    disc(at, radius, color);
    line(at, nose, 2.0, PICTURE_TEXT);
}

void PictureCanvas::zone(const Point& at, double radius, const Rgb& color, int32_t facing)
{
    constexpr double WIDTH = 2.5;
    constexpr double NOSE = 1.7;
    const double arm = radius * 0.5;
    const MCDropZone::Step& way = MCDropZone::Steps[static_cast<size_t>(facing)];
    const double length = std::hypot(way.Columns, way.Rows);
    const auto along = [&](double distance)
    { return Point{at.X + way.Columns / length * distance, at.Y + way.Rows / length * distance}; };
    line(along(radius), along(radius * NOSE), WIDTH + 2, PICTURE_INK, 0.8);
    ring(at, radius, WIDTH + 2, PICTURE_INK, 0.8);
    line({at.X - arm, at.Y}, {at.X + arm, at.Y}, WIDTH + 1, PICTURE_INK, 0.8);
    line({at.X, at.Y - arm}, {at.X, at.Y + arm}, WIDTH + 1, PICTURE_INK, 0.8);
    ring(at, radius, WIDTH, color);
    line(along(radius), along(radius * NOSE), WIDTH, color);
    line({at.X - arm, at.Y}, {at.X + arm, at.Y}, WIDTH - 1, color);
    line({at.X, at.Y - arm}, {at.X, at.Y + arm}, WIDTH - 1, color);
}

void PictureCanvas::write(const std::string& text, int32_t left, int32_t top, const Rgb& color)
{
    _font.draw(text, [&](int32_t across, int32_t down) { set(left + across, top + down, color, 1.0); });
}

void PictureCanvas::writeOver(const std::string& text, int32_t left, int32_t top)
{
    constexpr double EDGE_SHARE = 0.7;
    std::set<std::pair<int32_t, int32_t>> edge;
    _font.draw(text,
               [&](int32_t across, int32_t down)
               {
                   for (int32_t place = 0; place < 9; place++)
                   {
                       edge.insert({left + across + place % 3 - 1, top + down + place / 3 - 1});
                   }
               });

    for (const auto& [x, y] : edge)
    {
        set(x, y, PICTURE_INK, EDGE_SHARE);
    }

    write(text, left, top, PICTURE_TEXT);
}

std::vector<std::string> PictureNames::write(PictureCanvas& canvas)
{
    std::vector<std::string> leftOut;

    for (const Name& name : _names)
    {
        // The font's characters are Windows-1252's, as the game's texts are.
        const std::string text = MCWindows1252::BytesOf(name.text).value_or(name.text);
        const int32_t width = canvas.font().width(text);
        const int32_t height = canvas.font().height();
        const auto& [left, top, right, bottom] = name.thing;
        const int32_t centred = (left + right - width) / 2;
        const int32_t level = (top + bottom - height) / 2;
        const bool fits = right - left > width + 2 * NAME_ROOM && bottom - top > height + 2 * NAME_ROOM;
        // In the thing where there's room, else at its right, left, top or bottom, or a corner of it.
        const std::array<std::pair<int32_t, int32_t>, 9> places = {{{fits ? centred : right + NAME_GAP, level},
                                                                    {right + NAME_GAP, level},
                                                                    {left - NAME_GAP - width, level},
                                                                    {centred, top - NAME_GAP - height},
                                                                    {centred, bottom + NAME_GAP},
                                                                    {right, top - height},
                                                                    {right, bottom},
                                                                    {left - width, top - height},
                                                                    {left - width, bottom}}};
        const auto boxAt = [&](const std::pair<int32_t, int32_t>& place)
        {
            return PictureBox{place.first - NAME_ROOM, place.second - NAME_ROOM, place.first + width + NAME_ROOM,
                              place.second + height + NAME_ROOM};
        };

        const auto isFree = [&](const std::pair<int32_t, int32_t>& place)
        {
            const PictureBox box = boxAt(place);
            return box.isIn(canvas.frame()) &&
                   std::ranges::none_of(_taken, [&box](const PictureBox& taken) { return box.meets(taken); });
        };

        if (const auto free = std::ranges::find_if(places, isFree); free != places.end())
        {
            _taken.push_back(boxAt(*free));
            canvas.writeOver(text, free->first, free->second);
        }
        else
        {
            leftOut.push_back(name.text);
        }
    }

    return leftOut;
}
