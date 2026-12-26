#pragma once

struct MCHdPicture;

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
    /// <summary>
    /// The bitmap resource <paramref name="resource"/>, 32 bits a pixel, its rows from the bottom and its colours
    /// multiplied by its alpha.
    /// </summary>
    static Thumbnail fromResource(UINT resource);
    /// <summary>Takes a picture of the HD art pack, halved until it is no larger than a list needs.</summary>
    explicit Thumbnail(const MCHdPicture& picture);

    /// <summary>Whether there is nothing to draw.</summary>
    bool isEmpty() const { return _pixels.empty(); }
    /// <summary>The picture's size, in its own pixels.</summary>
    CSize size() const { return {_width, _height}; }
    /// <summary>
    /// Draws it as large as fits <paramref name="box"/> (no larger than <paramref name="largest"/> times its size in 1998,
    /// or twice that from the HD art pack), its shape kept, in the middle; faint when it isn't
    /// <paramref name="enabled"/>.
    /// </summary>
    void draw(HDC dc, const RECT& box, float largest, bool enabled) const;
    /// <summary>
    /// Has <paramref name="pictures"/> drawn at one scale in boxes of one size, the scale the largest of them fits at: the
    /// pieces of a wall or road beside each other.
    /// </summary>
    static void shareScale(const std::vector<Thumbnail*>& pictures);
    /// <summary>What its pixels are drawn larger by in a box of this size, as <see cref="draw"/> does.</summary>
    float scaleIn(float boxWidth, float boxHeight, float largest) const;
    /// <summary>Its pixels, rows from the top: alpha in the high byte, then red, green and blue multiplied by it.</summary>
    const std::vector<uint32_t>& pixels() const { return _pixels; }

private:
    /// <summary>The pixels, alpha in the high byte and the colours multiplied by it.</summary>
    std::vector<uint32_t> _pixels;
    int _width = 0;
    int _height = 0;
    /// <summary>How much larger than <see cref="draw"/>'s largest it may be shown, for its own pixels.</summary>
    float _largest = 1.0f;
    /// <summary>The size in its pixels that fits a box, when larger than its own (<see cref="shareScale"/>).</summary>
    float _fitWidth = 0.0f;
    float _fitHeight = 0.0f;
};
