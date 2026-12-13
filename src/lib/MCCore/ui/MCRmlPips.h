#pragma once
// Port-only (Redux HD; SPEC-menus.md): the remade screens' health pips at whole pixels, the mini cards' (loadout.rcss's
// .mc-gauges), the larger ones' (the unit cards, the foot row, the store's MechWarriors), for the planning screens
// and the results alike, and the battle deck's DATA page's, wide under its portrait. RmlUi places each pip at its fractional place and snaps its
// edges, so pips sized in units come out a pixel apart in width and gap (the user's, 13 Dec: "sloppy"); sized in
// pixels, cut from the units at the window's size, all six come out alike.

#include "ui/MCRmlModel.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>

class MCRmlPips
{
public:
    /// <summary>
    /// Binds "pipSide" (a mini card's pip's width and height) and "pipGap" (between two), "bigPipSide" and "bigPipGap"
    /// (the larger pips'), "widePipWidth" and "widePipHeight" (DATA's, 1 apart too) in <paramref name="model"/>.
    /// </summary>
    void Bind(MCRmlModel& model)
    {
        model.Value(SideName, _Side);
        model.Value(GapName, _Gap);
        model.Value(BigSideName, _BigSide);
        model.Value(BigGapName, _BigGap);
        model.Value(WideWidthName, _WideWidth);
        model.Value(WideHeightName, _WideHeight);
    }

    /// <summary>The pips' sizes at <paramref name="unit"/> pixels a unit, <paramref name="model"/> told when they change.</summary>
    void Take(MCRmlModel& model, float unit)
    {
        Keep(model, SideName, _Side, Pixels(SideUnits * unit));
        Keep(model, GapName, _Gap, Pixels(GapUnits * unit));
        Keep(model, BigSideName, _BigSide, Pixels(BigSideUnits * unit));
        Keep(model, BigGapName, _BigGap, Pixels(GapUnits * unit));
        Keep(model, WideWidthName, _WideWidth, Pixels(WideWidthUnits * unit));
        Keep(model, WideHeightName, _WideHeight, Pixels(WideHeightUnits * unit));
    }

private:
    static constexpr const char* SideName = "pipSide";
    static constexpr const char* GapName = "pipGap";
    static constexpr const char* BigSideName = "bigPipSide";
    static constexpr const char* BigGapName = "bigPipGap";
    static constexpr const char* WideWidthName = "widePipWidth";
    static constexpr const char* WideHeightName = "widePipHeight";
    /// <summary>A mini card's pip 2 units square, a larger one 3, 1 between two.</summary>
    static constexpr float SideUnits = 2.0f;
    static constexpr float BigSideUnits = 3.0f;
    static constexpr float GapUnits = 1.0f;
    /// <summary>
    /// DATA's six pips across its portrait's 34 units (battle_deck.rcss's .data .face), 1 between two; 4 units tall.
    /// </summary>
    static constexpr float WidePortraitUnits = 34.0f;
    static constexpr int WidePips = 6;
    static constexpr float WideWidthUnits = (WidePortraitUnits - (WidePips - 1) * GapUnits) / WidePips;
    static constexpr float WideHeightUnits = 4.0f;

    /// <summary><paramref name="kept"/> set to <paramref name="now"/>, <paramref name="model"/> told if it changed.</summary>
    static void Keep(MCRmlModel& model, const char* name, std::string& kept, std::string now)
    {
        if (now != kept)
        {
            kept = std::move(now);
            model.Changed(name);
        }
    }

    /// <summary>
    /// <paramref name="pixels"/> cut to whole ones, at least one: never past the units' size, so a row of them stays in
    /// its box.
    /// </summary>
    static std::string Pixels(float pixels)
    {
        return std::format("{}px", std::max(1, static_cast<int>(std::floor(pixels))));
    }

    std::string _Side = Pixels(SideUnits);
    std::string _Gap = Pixels(GapUnits);
    std::string _BigSide = Pixels(BigSideUnits);
    std::string _BigGap = Pixels(GapUnits);
    std::string _WideWidth = Pixels(WideWidthUnits);
    std::string _WideHeight = Pixels(WideHeightUnits);
};
