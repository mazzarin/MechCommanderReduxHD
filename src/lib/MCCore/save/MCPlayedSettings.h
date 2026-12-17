#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-save.md, "The file" part 1): the settings that change play, as the
// mission under way plays them: the player's, or for a mission loaded from a save those it was saved with.

namespace MCPlayedSettings
{
    /// <summary>A setting by its name in PREFS, and its value.</summary>
    using MCValue = std::pair<std::string, int32_t>;

    /// <summary>What the mission plays <paramref name="setting"/> (a PREFS variable) as.</summary>
    int32_t Of(const int32_t& setting);

    /// <summary>Every setting that changes play, as the mission plays it: what a mission save keeps.</summary>
    std::vector<MCValue> All();

    /// <summary>
    /// Plays by <paramref name="saved"/> (a mission save's) from here on: each until the player changes it in
    /// Preferences, which then holds. PREFS stays the player's own. One this build doesn't have is left out.
    /// </summary>
    void Put(std::span<const MCValue> saved);

    /// <summary>Back to the player's own: a mission launched or unloaded.</summary>
    void Clear();
}
