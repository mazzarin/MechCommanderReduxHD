#pragma once

#include "terrain/MCMapPictures.h"

#include <atomic>
#include <functional>
#include <string>
#include <thread>

/// <summary>A tactical map in Redux HD's look: 32-bit pixels (0x00RRGGBB) from the top; none when it couldn't be drawn.</summary>
struct HdMap
{
    CSize size = CSize(0, 0);
    std::vector<uint32_t> pixels;
};

/// <summary>
/// Port-only (Redux HD): draws the tactical map in Redux HD's look, as the game shows it, on a thread of its own, so that
/// the editor goes on meanwhile.
/// </summary>
class HdMapDrawer
{
public:
    HdMapDrawer() = default;
    /// <summary>Waits for a drawing under way.</summary>
    ~HdMapDrawer();
    HdMapDrawer(const HdMapDrawer&) = delete;
    HdMapDrawer& operator=(const HdMapDrawer&) = delete;

    /// <summary>A drawing is under way, or done and not taken yet.</summary>
    bool isBusy() const { return _thread.joinable(); }
    /// <summary>One is done and not taken yet.</summary>
    bool isDone() const { return _isDone; }
    /// <summary>
    /// Starts drawing <paramref name="map"/>, whose tiles are in the table <paramref name="tilesFile"/>, over a tactical
    /// picture of <paramref name="size"/>; its thread, which reads the table too, calls <paramref name="whenDone"/> once it
    /// is done. Not while one is under way.
    /// </summary>
    void start(MCMapPictures::MCMapData map, std::string tilesFile, MCMapPictures::MCPictureSize size,
               std::function<void()> whenDone);
    /// <summary>Waits for the drawing under way, if any, and takes it.</summary>
    HdMap take();

private:
    /// <summary>Draws the map: the thread's work.</summary>
    static HdMap draw(const MCMapPictures::MCMapData& map, const std::string& tilesFile,
                      MCMapPictures::MCPictureSize size);

    std::thread _thread;
    /// <summary>What the thread drew: its own until it has ended.</summary>
    HdMap _drawn;
    std::atomic<bool> _isDone = false;
};
