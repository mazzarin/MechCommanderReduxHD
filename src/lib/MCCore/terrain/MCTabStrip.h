#pragma once

#include "gui/MCGuiObject.h"
#include "iface/MCInterfaceTypes.h"

class MCGuiPort;

/// <summary>
/// The tactical map's tabs, a strip down its right edge under the ridged end that puts the map away: MAP, DATA and
/// BRIEFING, then SALVAGE in single player and CHAT in a match, 1998's four, drawn as the open page's own picture.
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Artillery and salvage"): a co-op mission has both, five tabs
/// closer together, in parts of those same pictures, so in whatever art they are (HD, the expansion's, a fan
/// campaign's). The pictures are loaded with the strip and the parts chosen as a page opens: a frame only copies them.
/// </summary>
class MCTabStrip : public MCGuiObject
{
public:
    /// <summary>The CHAT tab's part that blinks: its rows down the strip, and the first of its picture's shown there.</summary>
    struct MCBlink
    {
        int32_t Top = 0;
        int32_t Rows = 0;
        int32_t From = 0;
    };

    MCTabStrip();
    ~MCTabStrip() override;

    /// <summary>Makes the strip at (<paramref name="xPos"/>, <paramref name="yPos"/>) with the battle's tabs.</summary>
    int32_t Make(int32_t xPos, int32_t yPos);

    /// <summary>Shows <paramref name="page"/>'s tab as the open one.</summary>
    void Open(MCTacmapPage page);

    /// <summary>The page whose tab has the strip's row <paramref name="row"/>; none on its ends.</summary>
    std::optional<MCTacmapPage> TabAt(int32_t row) const;

    /// <summary>Whether <paramref name="row"/> is on the strip's ridged end, which puts the map away.</summary>
    static bool OnRidges(int32_t row);

    /// <summary>Where the CHAT tab blinks.</summary>
    MCBlink ChatBlink() const;

    void Draw() override;

private:
    /// <summary>Rows [<c>Top</c>, <c>Bottom</c>) of the strip: picture <c>Picture</c>'s from its row <c>From</c>.</summary>
    struct MCPart
    {
        size_t Picture = 0;
        int32_t From = 0;
        int32_t Top = 0;
        int32_t Bottom = 0;
    };

    /// <summary>Whether it has both SALVAGE and CHAT.</summary>
    bool _Both = false;
    /// <summary>The pictures <see cref="_Parts"/> are of, loaded when it has both.</summary>
    std::vector<std::unique_ptr<MCGuiPort>> _Pictures;
    /// <summary>What it shows when it has both, from the open page (<see cref="Open"/>).</summary>
    std::vector<MCPart> _Parts;
};
