#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ScriptConditions.h"
#include "ScriptTree.h"

// Port-only (Redux HD): what a map maker's own part of a script does, as rules: what is so in a pass of it, and what it does
// then. Each pass goes through them in their order. ScriptTranslator.h makes the mission's events of them.

/// <summary>What the numbers and names of a mission's script stand for.</summary>
struct ScriptWorld
{
    struct Objective
    {
        bool isPrimary = false;
        /// <summary>Whether winning it counts for the mission (its script's VictoryLevel).</summary>
        bool counts = false;
    };

    /// <summary>The number of a name of the game's own, in small letters: "clan_force".</summary>
    std::function<std::optional<ScriptValue>(const std::string&)> constant;
    /// <summary>The building, wall or bridge of a number, named "#44680"; none when nothing is there.</summary>
    std::function<std::optional<MCEventThing>(int32_t)> thing;
    /// <summary>The name of the unit of a number; none when nothing is there.</summary>
    std::function<std::optional<std::string>(int32_t)> unit;
    /// <summary>Whether the unit of a number sleeps as it comes in, until a script wakes it.</summary>
    std::function<bool(int32_t)> isAsleep;
    /// <summary>Whether the unit of a number is in the mission from its start on.</summary>
    std::function<bool(int32_t)> isThere;
    /// <summary>Whether the building of a number is a gate.</summary>
    std::function<bool(int32_t)> isGate;
    /// <summary>A place in map units; none off the map.</summary>
    std::function<std::optional<MCEventThing>(double, double)> place;
    /// <summary>Whether every place of the map is less than so many meters from one.</summary>
    std::function<bool(double, double, double)> isPastEveryCorner;
    /// <summary>The cell of the building, wall or bridge of a number.</summary>
    std::function<std::optional<MCMapCell>(int32_t)> cellOf;
    /// <summary>The place of one of the map's area markers, which no event can name, by its number.</summary>
    std::function<std::optional<MCEventThing>(int32_t)> marker;
    /// <summary>Where a railroad crosses the line of all places with a y, in map units: the x; none for none or more.</summary>
    std::function<std::optional<double>(double)> railAcross;
    /// <summary>The name of a part that a building or a vehicle can hold, by its number in the game.</summary>
    std::function<std::optional<std::string>(int32_t)> part;
    /// <summary>The numbers of the units of a type, by its number, that a script of the mission's gives the player.</summary>
    std::function<std::vector<int32_t>(int32_t)> joining;
    std::vector<Objective> objectives;
    /// <summary>The words of the units' own scripts, in small letters, and those that they give a value.</summary>
    std::set<std::string> unitsWords;
    std::set<std::string> unitsSet;
    std::set<int32_t> trains;
    /// <summary>
    /// How many units the player's, the enemy's and the allies' force has, and whether some come in later, by the time or
    /// a script, or sleep as they do.
    /// </summary>
    std::array<int32_t, 3> strength{};
    std::array<bool, 3> hasArrivals{};
    std::array<bool, 3> hasSleepers{};
    /// <summary>Whether the save's script stops an alarm's sound once nobody is near what a perimeter alarm watches.</summary>
    bool hasPerimeterAlarms = false;
    bool hasTimeLimit = false;
    /// <summary>Whether the mission gives the player one unit of its own, which sleeps, and no more: the last of theirs.</summary>
    bool hasOneJoining = false;
};

/// <summary>What a script does in each pass in which all of <see cref="when"/> is so.</summary>
struct ScriptRule
{
    Conditions when;
    std::vector<MCEventAction> does;
    /// <summary>Its first line in the script.</summary>
    size_t line = 0;
};

/// <summary>A voice that no event has a word for, in a rule's act of that kind.</summary>
inline constexpr int32_t OTHER_VOICE = -1;

/// <summary>Whether <paramref name="act"/> can be done to several things at once: not where its thing is a place.</summary>
constexpr bool isForMany(MCEventAct act)
{
    return act != MCEventAct::Reveal && act != MCEventAct::Marker && act != MCEventAct::Strike &&
           act != MCEventAct::Earthquake && act != MCEventAct::Salvage;
}

/// <summary>
/// Gives each objective that <paramref name="does"/> decides its voice, which an event has with it: the one between it
/// and the next, or any where there is but one objective. One without stays silent. It is decided once.
/// <paramref name="objectives"/> are the mission's: a voice that an event wouldn't have by itself is kept by its number.
/// </summary>
void giveVoices(std::vector<MCEventAction>& does, const std::vector<ScriptWorld::Objective>& objectives);

struct ScriptRules
{
    /// <summary>Of the script's first pass, before the others: what of the mission's start they ask, and what they do.</summary>
    std::vector<ScriptRule> start;
    std::vector<ScriptRule> passes;
    /// <summary>What the switches and counters have after the start; one that isn't here is off, or 0.</summary>
    std::map<std::string, int32_t> initial;
    /// <summary>The buildings that have a text of the game's for a name from the start, by their numbers.</summary>
    std::map<int32_t, int32_t> labels;
    /// <summary>Those of <see cref="initial"/> that are numbers, not switches.</summary>
    std::set<std::string> counters;
    /// <summary>The names by which the units' own scripts know buildings and units, by their numbers.</summary>
    std::map<int32_t, std::string> names;
    /// <summary>The timers that note since when, which may start again in every pass.</summary>
    std::set<std::string> clocks;
};

/// <summary>
/// The rules of <paramref name="functions"/>, an own part's (ScriptCarry.h), or the first thing in it that no event has words
/// for.
/// </summary>
std::expected<ScriptRules, std::string> scriptRulesOf(const std::vector<ScriptFunction>& functions,
                                                      const ScriptWorld& world);
