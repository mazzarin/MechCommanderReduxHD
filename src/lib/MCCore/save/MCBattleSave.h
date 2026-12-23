#pragma once

#include "save/MCSaveArchive.h"

// Port-only (Redux HD; the workspace's SPEC-mission-save.md, "The file" part 3 and "Loading" steps 2 to 5): a battle
// under way put into text and brought back.

/// <summary>
/// Taken and put back between turns (the end of <see cref="MCScenario::Run"/>), in single player: every value the
/// battle goes on by, by name (<see cref="MCSaveFields"/>).
/// </summary>
namespace MCBattleSave
{
    struct MCWritten
    {
        std::string Text;
        /// <summary>The values in it a load of it would refuse: none, or a limit of the save's is wrong.</summary>
        std::vector<std::string> Misfits;
    };

    /// <summary>The battle under way, the misfits in the log too.</summary>
    MCWritten Written();
    /// <summary>Its text alone.</summary>
    std::string Write();

    /// <summary>
    /// Puts a battle back over its mission just loaded, as it was: no event raised, no dice rolled, no sound played.
    /// </summary>
    /// <returns>What couldn't be read, the battle then not one to go on with.</returns>
    std::expected<MCSaveKeys, MCSaveFailure> Read(std::string_view text);

    /// <summary>
    /// What the player had before them put back, once the battlefield is up: <paramref name="keys"/> are Read's.
    /// </summary>
    std::expected<void, MCSaveFailure> ReadView(std::string_view text, const MCSaveKeys& keys);
}

/// <summary>
/// What the scripts have that outlives a mission, as it is when made: their global values and the timers running. A
/// battle refused part way has put its own in their place, which the mission played next would go by.
/// </summary>
class MCScriptsAside
{
public:
    MCScriptsAside();
    void PutBack() const;

private:
    std::vector<float> _Globals;
    std::vector<std::array<int32_t, 4>> _Timers;
};
