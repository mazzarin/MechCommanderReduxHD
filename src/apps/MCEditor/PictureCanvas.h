#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "MapPictureGround.h"
#include "PictureFont.h"

/// <summary>The dark behind the map and its words, and the light of its words.</summary>
inline constexpr MCMapPictureRaster::MCRgb PICTURE_PAPER = {30, 32, 34};
inline constexpr MCMapPictureRaster::MCRgb PICTURE_TEXT = {240, 238, 230};

/// <summary>The map command's picture (MapPicture.h) as it's drawn: its pixels, and the shapes, marks and words on them.</summary>
class PictureCanvas
{
public:
    using Point = MCMapPictureRaster::MCPoint;
    using Rgb = MCMapPictureRaster::MCRgb;

    explicit PictureCanvas(const PictureFont& font);

    /// <summary>
    /// Starts the picture, all paper. What's drawn stays in <paramref name="frame"/>, the map's part of it; words
    /// alone go beside it.
    /// </summary>
    void start(int32_t width, int32_t height, const PictureBox& frame);
    void setFrame(const PictureBox& frame) { _frame = frame; }

    const PictureBox& frame() const { return _frame; }
    const PictureFont& font() const { return _font; }
    MCMapPictureRaster::MCImage& image() { return _image; }

    void set(int32_t x, int32_t y, const Rgb& color, double share);
    void disc(const Point& at, double radius, const Rgb& color, double share = 1.0);
    void ring(const Point& at, double radius, double width, const Rgb& color, double share = 1.0);
    void line(const Point& a, const Point& b, double width, const Rgb& color, double share = 1.0);
    void square(const Point& at, double half, const Rgb& color);
    /// <summary>A unit's mark, with its nose the way it faces (MCMissionWords::Facings).</summary>
    void unit(const Point& at, double radius, const Rgb& color, int32_t facing);
    /// <summary>A drop zone's mark, with a nose the way its units face (MCMissionWords::Ways).</summary>
    void zone(const Point& at, double radius, const Rgb& color, int32_t facing);
    /// <summary>Writes <paramref name="text"/>, whose characters are the font's own.</summary>
    void write(const std::string& text, int32_t left, int32_t top, const Rgb& color);
    /// <summary>Writes on the map: light, with a dark edge around each letter.</summary>
    void writeOver(const std::string& text, int32_t left, int32_t top);

    /// <summary>The pixels a mark of <paramref name="radius"/> around <paramref name="at"/> takes.</summary>
    static PictureBox around(const Point& at, double radius);

private:
    /// <summary>
    /// Fills where <paramref name="distance"/> (in pixels, negative inside) is below 0, in <paramref name="box"/> and in
    /// the frame alone, with a soft edge.
    /// </summary>
    template <typename Distance>
    void fill(const PictureBox& box, const Rgb& color, double share, const Distance& distance)
    {
        for (int32_t y = (std::max)(box.top, _frame.top); y < (std::min)(box.bottom, _frame.bottom); y++)
        {
            for (int32_t x = (std::max)(box.left, _frame.left); x < (std::min)(box.right, _frame.right); x++)
            {
                const double inside = 0.5 - distance(Point{x + 0.5, y + 0.5});
                set(x, y, color, (std::clamp)(inside, 0.0, 1.0) * share);
            }
        }
    }

    const PictureFont& _font;
    MCMapPictureRaster::MCImage _image;
    PictureBox _frame;
};

/// <summary>The names on a picture, each in or beside what it names and off the marks and the other names.</summary>
class PictureNames
{
public:
    /// <summary>Keeps names off <paramref name="box"/>.</summary>
    void take(const PictureBox& box) { _taken.push_back(box); }
    /// <summary>Adds a name, in UTF-8, for what's drawn in <paramref name="thing"/>. The first added go first.</summary>
    void add(std::string text, const PictureBox& thing) { _names.push_back({.text = std::move(text), .thing = thing}); }
    /// <summary>Writes the names there's room for.</summary>
    /// <returns>The others.</returns>
    std::vector<std::string> write(PictureCanvas& canvas);

private:
    struct Name
    {
        std::string text;
        PictureBox thing;
    };

    std::vector<Name> _names;
    std::vector<PictureBox> _taken;
};
