#pragma once

/// <summary>A small picture with see-through parts, drawn at any size.</summary>
class Thumbnail
{
public:
    /// <summary>No picture.</summary>
    Thumbnail() = default;
    /// <summary>
    /// Takes the picture of <paramref name="bitmap"/>, an 8-bit DIB section whose rows run from the top, and
    /// deletes it. Pixels of
    /// <paramref name="background"/>, if any, are see-through.
    /// </summary>
    Thumbnail(HBITMAP bitmap, int32_t background);

    /// <summary>Whether there is nothing to draw.</summary>
    bool isEmpty() const { return _pixels.empty(); }
    /// <summary>
    /// Draws it as large as fits <paramref name="box"/> (no larger than <paramref name="largest"/> times its size),
    /// its shape kept, in the middle; faint when it isn't <paramref name="enabled"/>.
    /// </summary>
    void draw(HDC dc, const RECT& box, float largest, bool enabled) const;

private:
    /// <summary>The pixels, alpha in the high byte and the colours multiplied by it.</summary>
    std::vector<uint32_t> _pixels;
    int _width = 0;
    int _height = 0;
};
