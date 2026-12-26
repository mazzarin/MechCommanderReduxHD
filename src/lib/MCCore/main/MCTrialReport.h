#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md, "The command"): what the map command's play and the game it
// starts say to each other (main/MCMapTrial.h): the words asking for a trial, and the trial's report, a JSON line for each
// thing that happened, written as it happens: a game that stops part way leaves what came before. Only the standard
// library and JSON for Modern C++: the map editor builds it (MCEditor.vcxproj).

#include <chrono>
#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>A trial as the game's command line asks for one: "--map-trial" and its words, in this order.</summary>
struct MCTrialAsked
{
    /// <summary>The program's option, and how many words follow it.</summary>
    static constexpr std::string_view Option = "--map-trial";
    static constexpr size_t WordCount = 7;
    /// <summary>The longest trial, in seconds of play: an hour.</summary>
    static constexpr int32_t MostSeconds = 3600;
    /// <summary>
    /// The time a trial has over the seconds it plays before it counts as stuck: it plays several times as fast as the
    /// clock, once the game has started.
    /// </summary>
    static constexpr std::chrono::seconds TimeToStart{120};

    /// <summary>The map's name: a match map's, or a solo mission's file's.</summary>
    std::string Name;
    bool Solo = false;
    /// <summary>How long it plays, in the mission's own time.</summary>
    int32_t Seconds = 0;
    /// <summary>Whether a solo mission's force is sent at the nearest enemy, over and over; else it stands where it dropped.</summary>
    bool Attack = false;
    /// <summary>The game's folder, a user folder of the trial's own, and the report's file, each in UTF-8.</summary>
    std::string GameFolder;
    std::string UserFolder;
    std::string Report;

    /// <summary>How long it may take by the clock.</summary>
    std::chrono::seconds Longest() const { return TimeToStart + std::chrono::seconds(Seconds); }

    std::vector<std::string> Words() const;
    /// <summary>The words after the option read; or what's wrong with them.</summary>
    static std::expected<MCTrialAsked, std::string> Read(std::span<const std::string_view> words);
};

/// <summary>What a line of a trial's report says.</summary>
enum class MCTrialEvent : uint8_t
{
    /// <summary>The battle is under way: every unit there from the start has its Unit line before the next event.</summary>
    Started,
    /// <summary>A unit that came in later.</summary>
    Arrived,
    Disabled,
    Destroyed,
    ShutDown,
    StartedUp,
    Withdrew,
    /// <summary>
    /// A unit went on to the next of its orders: <see cref="MCTrialLine::Number"/> the one it's on (MCOrdersScriptOrder),
    /// <see cref="MCTrialLine::Condition"/> why the one before was over (MCOrderCause).
    /// </summary>
    NextOrder,
    /// <summary>A building taken by a side.</summary>
    Captured,
    /// <summary>An objective met or failed (<see cref="MCTrialLine::State"/>).</summary>
    Objective,
    /// <summary>
    /// One of the mission's own events (<see cref="MCTrialLine::Number"/>, from 0) happened or was stopped, or by the end
    /// never had.
    /// </summary>
    MissionEvent,
    /// <summary>The mission's script ended it: <see cref="MCTrialLine::Number"/> its result.</summary>
    Result,
    /// <summary>A unit as the trial started.</summary>
    Unit,
    /// <summary>A unit as the trial ended: its state, its cell and how far it went.</summary>
    UnitAtEnd,
    /// <summary>Something the trial did of itself, or had to leave out.</summary>
    Note,
    /// <summary>The trial played its time, or a solo mission was over.</summary>
    Ended,
    /// <summary>The game stopped: why, in the game's own words.</summary>
    Stopped,
};

/// <summary>The states of <see cref="MCTrialLine::State"/>.</summary>
namespace MCTrialState
{
    inline constexpr std::string_view InPlay = "in play";
    inline constexpr std::string_view Waiting = "not in yet";
    inline constexpr std::string_view Disabled = "disabled";
    inline constexpr std::string_view Destroyed = "destroyed";
    inline constexpr std::string_view ShutDown = "shut down";
    inline constexpr std::string_view Withdrew = "withdrew";
    inline constexpr std::string_view Done = "done";
    inline constexpr std::string_view Failed = "failed";
    // Of one of the mission's events.
    inline constexpr std::string_view Happened = "happened";
    inline constexpr std::string_view StoppedByOnlyIf = "stopped";
    inline constexpr std::string_view Never = "never";
}

/// <summary>A line of a trial's report. What an event doesn't have is left out of its line.</summary>
struct MCTrialLine
{
    MCTrialEvent Event = MCTrialEvent::Note;
    /// <summary>When: the second of the mission's own time that it was seen in, or in which the trial was over.</summary>
    double At = 0.0;
    /// <summary>The unit's or building's part number, as the mission's scripts have it; 0 for none.</summary>
    int32_t Part = 0;
    /// <summary>What the game calls it.</summary>
    std::string Name;
    /// <summary>The side it's on (MCMapSide), or a captured building's now.</summary>
    std::optional<int32_t> Side;
    /// <summary>Whether it's a unit of the player's own force.</summary>
    bool IsPlayers = false;
    /// <summary>The map cell it's at: its column, then its row.</summary>
    std::optional<std::array<int32_t, 2>> Cell;
    /// <summary>An objective's place in the mission's list, from 0; a result's number.</summary>
    std::optional<int32_t> Number;
    std::string State;
    /// <summary>
    /// What wasn't so for a mission's event, of its "only if" or its "when", from 1; none when all was. A next order's
    /// cause.
    /// </summary>
    std::optional<int32_t> Condition;
    /// <summary>How far a unit went, in cells.</summary>
    std::optional<int32_t> Went;
    std::string Why;

    bool operator==(const MCTrialLine&) const = default;

    /// <summary>The line's text, without its end.</summary>
    std::string Text() const;
    /// <summary>A line read back; none for one that isn't whole (the game stopped as it wrote it) or isn't a report's.</summary>
    static std::optional<MCTrialLine> Read(std::string_view text);
};
