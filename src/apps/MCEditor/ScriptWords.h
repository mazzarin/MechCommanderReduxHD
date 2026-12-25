#pragma once

/// <summary>
/// The words of the ObjectiveScripting rows, between the editor's objectives, which write them, and the script's writer
/// (FitAblObjectives.cpp), which reads them.
/// </summary>
namespace ScriptWords
{
    /// <summary>ActionParm4 of a row checked after the action before it (or the objective), and of one checked any time.</summary>
    inline constexpr char AFTER_LAST_ACTION[] = "After Last Action";
    inline constexpr char ANYTIME[] = "Anytime";
    /// <summary>All of a kind's; and one or more, or as many as another value says.</summary>
    inline constexpr char ALL[] = "All";
    inline constexpr char ANY[] = "Any";

    // Port-only (Redux HD): what 1998's rows can't say, in values its writer didn't read.

    /// <summary>
    /// ActionParm5 of a row checked once the objective before its own is decided, in the kinds whose rows can't say so in
    /// ActionParm4 (or whose writer didn't heed it).
    /// </summary>
    inline constexpr char AFTER_PREVIOUS[] = "After Previous";
    /// <summary>ActionParm2 of a count that takes units that withdrew for lost ones, and of one that doesn't.</summary>
    inline constexpr char WITHDRAWN_LOST[] = "Withdrawn Lost";
    inline constexpr char WITHDRAWN_KEPT[] = "Withdrawn Kept";
    /// <summary>ActionParm2 of enemies to let none leave: won once none are left, not at the end of the time alone.</summary>
    inline constexpr char UNTIL_NONE_LEFT[] = "Until None Left";
    /// <summary>ActionParm2 of a capture of listed units, which the script makes captureable (buildings have a row).</summary>
    inline constexpr char LISTED_UNITS[] = "Units";
}
