#pragma once

#include "MapDocument.h"

/// <summary>
/// Port-only (Redux HD): what the New Map box asks for and what of it changes what: the map's size, its locale (Port
/// Arthur, or Cermak with the GTiles terrain set), its ground, and how much of it water, forest and hills cover. Windows'
/// box (NewMapDialog) and the window's elsewhere (window/StartBoxes.h) show one.
/// </summary>
class NewMapModel
{
public:
    /// <summary>What covers the ground.</summary>
    enum class Cover
    {
        Water,
        Forest,
        Hills,
    };

    /// <summary>The most a coverage is, in percent, and the most two of them add up to.</summary>
    static constexpr int32_t MAX_COVERAGE = 100;
    /// <summary>The choices of a size, a locale and a ground.</summary>
    static constexpr int32_t SIZES = 3;
    static constexpr int32_t LOCALES = 2;
    static constexpr int32_t GROUNDS = 2;

    /// <summary>
    /// The size: 6 + 3 times this many blocks of 20 tiles a side: 120, 180 or 240 tiles. The original's box had no control
    /// for it, so every new map was the smallest.
    /// </summary>
    int size = 0;
    /// <summary>0 Port Arthur, 1 Cermak.</summary>
    int locale = 0;
    /// <summary>The ground: 0 grass (sand in Cermak), 1 dirt (ash).</summary>
    int ground = 0;

    /// <summary>How much <paramref name="cover"/> covers, in percent.</summary>
    int32_t coverage(Cover cover) const { return _coverages[static_cast<size_t>(cover)]; }
    /// <summary>
    /// Has <paramref name="cover"/> cover <paramref name="percent"/>. Water and forest, and water and hills, add up to at
    /// most <see cref="MAX_COVERAGE"/>: the other of the two gives way.
    /// </summary>
    void setCoverage(Cover cover, int32_t percent);
    /// <summary>The name of <paramref name="which"/> of the grounds in the locale chosen.</summary>
    CString groundName(int32_t which) const;
    /// <summary>Has the libraries take the locale's tiles, and gives the map's settings.</summary>
    /// <remarks>Part of 0x00424b60 (NewMapDialog::OnOK).</remarks>
    NewMapSettings accept() const;

private:
    int32_t& of(Cover cover) { return _coverages[static_cast<size_t>(cover)]; }

    std::array<int32_t, 3> _coverages = {};
};
