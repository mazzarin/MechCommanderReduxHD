#pragma once

#include "HdMapDrawer.h"

class MapDocument;

/// <summary>
/// Port-only (Redux HD): the tactical map as the game shows it in Redux HD, for every system's pane of it. The pane has it
/// drawn a moment after the last change (<see cref="DELAY"/>), not in the middle of a drag nor while it's hidden. The last
/// one stays until the next is drawn; before the first, and where it can't be drawn, there is none and 1998's map shows.
/// </summary>
class HdTacticalMap
{
public:
    /// <summary>How long the map has been still when it's drawn, in milliseconds.</summary>
    static constexpr uint32_t DELAY = 600;

    /// <summary>The map drawn, if any.</summary>
    const HdMap& picture() const { return _picture; }
    bool isDrawn() const { return !_picture.pixels.empty(); }
    /// <summary>Whether the map changed since the last drawing began.</summary>
    bool isStale() const { return _isStale; }
    /// <summary>Whether a drawing is under way, or done and not taken yet, and whether it's done.</summary>
    bool isBusy() const { return _drawer.isBusy(); }
    bool isDone() const { return _drawer.isDone(); }

    void mapChanged() { _isStale = true; }
    /// <summary>The map is another, or about to be: what was drawn of it goes.</summary>
    void drop();
    /// <summary>
    /// Starts drawing the map of <paramref name="document"/>, whose tactical map is <paramref name="size"/>. Its thread
    /// calls <paramref name="whenDone"/>, and then the pane takes it. Not while one is under way.
    /// </summary>
    /// <returns>Whether it started: if not there is none now.</returns>
    bool start(MapDocument& document, const SIZE& size, std::function<void()> whenDone);
    /// <summary>Waits for the drawing under way, if any, and takes it.</summary>
    /// <returns>Whether there's another picture, or none, now; not after one of a map that has gone.</returns>
    bool take();

private:
    HdMapDrawer _drawer;
    HdMap _picture;
    bool _isStale = true;
    /// <summary>The drawing under way is of a map no longer shown.</summary>
    bool _isDropped = false;
};
