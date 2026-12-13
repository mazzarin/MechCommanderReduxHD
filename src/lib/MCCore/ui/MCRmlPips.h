#pragma once
// Port-only (Redux HD; SPEC-menus.md): the remade unit cards' health pips (loadout.rcss's .mc-gauges) at whole pixels,
// for the planning screens' cards and the results' alike. RmlUi places each pip at its fractional place and snaps its
// edges, so pips sized in units come out a pixel apart in width and gap (the user's, 13 Dec: "sloppy"); sized in
// pixels, rounded from the units at the window's size, all six come out alike.

#include "ui/MCRmlModel.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>

class MCRmlPips
{
public:
    /// <summary>Binds "pipSide" (a pip's width and height) and "pipGap" (between two) in <paramref name="model"/>.</summary>
    void Bind(MCRmlModel& model)
    {
        model.Value(SideName, _Side);
        model.Value(GapName, _Gap);
    }

    /// <summary>The pips' sizes at <paramref name="unit"/> pixels a unit, <paramref name="model"/> told when they change.</summary>
    void Take(MCRmlModel& model, float unit)
    {
        const std::string side = Pixels(SideUnits * unit);
        const std::string gap = Pixels(GapUnits * unit);

        if (side != _Side)
        {
            _Side = side;
            model.Changed(SideName);
        }

        if (gap != _Gap)
        {
            _Gap = gap;
            model.Changed(GapName);
        }
    }

private:
    static constexpr const char* SideName = "pipSide";
    static constexpr const char* GapName = "pipGap";
    /// <summary>A pip 2 units square, 1 between two (1998's mini card's).</summary>
    static constexpr float SideUnits = 2.0f;
    static constexpr float GapUnits = 1.0f;

    /// <summary><paramref name="pixels"/> rounded to whole ones, at least one.</summary>
    static std::string Pixels(float pixels) { return std::format("{}px", std::max(1L, std::lround(pixels))); }

    std::string _Side = Pixels(SideUnits);
    std::string _Gap = Pixels(GapUnits);
};
