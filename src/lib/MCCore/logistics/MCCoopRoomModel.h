#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting" and "Joining"): the co-op room's state and actions, for
// both INTERFACE STYLEs (the remade room draws it, logistics/MCCoopRoomView; CLASSIC's will): every seat a campaign can
// have, numbered, each with its player or as an absent player's seat or a new one, and its company; the
// players not in a seat; the host's seat buttons (a player not in a seat seated in an absent player's seat or the new
// one, a seated one moved), each with its words and, where it replaces an absent player for good, the question it asks
// first; the mission the room plays, from its briefing (the co-op room's packet names it MIS0101); the host's
// difficulty; and what the foot says or does. Read from the room (MCRoomModel) and the session's seat table
// (MCCoopSession::TableShown): the host's as it stands, a guest's as told.

#include "lib/MCOptionalRef.h"
#include "network/MCCoopSeatMessages.h"
#include "ui/MCRmlDialog.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/// <summary>Port-only (Redux HD): a seat as the co-op room shows it.</summary>
struct MCCoopRoomSeat
{
    /// <summary>Its number, from 1.</summary>
    int Number = 0;
    /// <summary>The session's player sitting there; 0 for none (<see cref="Open"/>).</summary>
    uint32_t Player = 0;
    /// <summary>Its player's name, or an absent player's seat's ("Kestrel's seat"), or the new one's ("New seat").</summary>
    std::string Name;
    /// <summary>Its player's colour (the chat's, MCChatView::ColourOf); none for an open seat.</summary>
    std::string Colour;
    bool Host = false;
    bool Me = false;
    /// <summary>No one sits there: an absent player's seat, or the campaign's next new one (<see cref="New"/>).</summary>
    bool Open = false;
    bool New = false;
    /// <summary>The absent player whose seat it is, by name ("Kestrel"); empty for a seat taken and for the new one.</summary>
    std::string Absent;
    /// <summary>Its company: "6 mechs · 8 pilots · 412,800 RP"; empty for a new seat past the next.</summary>
    std::string Facts;
    /// <summary>The host's: the seats (their numbers) its player can be moved to.</summary>
    std::vector<int> Moves;

    bool operator==(const MCCoopRoomSeat&) const = default;
};

/// <summary>Port-only (Redux HD): a player in the co-op room not in a seat (NOT IN A SEAT).</summary>
struct MCCoopRoomWaiter
{
    uint32_t Player = 0;
    std::string Name;
    std::string Colour;
    bool Me = false;
    /// <summary>The host's: the seats (their numbers) it can be seated in; none until it has asked for a seat.</summary>
    std::vector<int> Seats;

    bool operator==(const MCCoopRoomWaiter&) const = default;
};

/// <summary>Port-only (Redux HD): the mission the co-op room plays, as its briefing names it.</summary>
struct MCCoopRoomMission
{
    /// <summary>Its name (MCMissionNames::Title): "Destroy Enemy Convoy".</summary>
    std::string Title;
    /// <summary>Where it is: "MechCommander · Skyhook, Mission 3".</summary>
    std::string Where;
    /// <summary>Whose copy the room plays and when it was saved: "Fox's copy, saved today at 21:52"; "New campaign".</summary>
    std::string Copy;
    /// <summary>The briefing's orders, a paragraph each.</summary>
    std::vector<std::string> Orders;
    /// <summary>The mission's file ("mis0203"); empty when the campaign's data names no such mission.</summary>
    std::string Scenario;

    bool operator==(const MCCoopRoomMission&) const = default;
};

/// <summary>Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): the co-op room's state and actions.</summary>
class MCCoopRoomModel
{
public:
    /// <summary>What the room and the session hold now, read again (the mission's briefing only when its mission changes).</summary>
    void Read();

    /// <summary>Whether the room holds a co-op campaign (its packet a co-op room's, the campaign's seat table known).</summary>
    bool Shown() const { return _Shown; }

    /// <summary>
    /// Every seat a campaign can have (MCCoopMostSeats), numbered: its seats, then its next new one, then any past it
    /// (open, no company, no one seated there till the next is taken).
    /// </summary>
    const std::vector<MCCoopRoomSeat>& Seats() const { return _Seats; }

    /// <summary>The players not in a seat, in the room's order.</summary>
    const std::vector<MCCoopRoomWaiter>& Waiting() const { return _Waiting; }

    const MCCoopRoomMission& Mission() const { return _Mission; }

    /// <summary>The host's difficulty, as Preferences names it ("Regular").</summary>
    const std::string& Difficulty() const { return _Difficulty; }
    /// <summary>The host's difficulty, as the seats last told it: Preferences' choice (0, EASY, to 2, HARD).</summary>
    uint8_t DifficultyChoice() const { return _DifficultyChoice; }

    /// <summary>This game hosts the room.</summary>
    bool Hosting() const { return _Hosting; }

    /// <summary>The host's BEGIN PLANNING is on: everyone seated (MCCoopSession::EveryoneSeated), the room's start ready.</summary>
    bool CanBegin() const { return _CanBegin; }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): the host's CHANGE under the mission shows, which opens CHOOSE
    /// CAMPAIGN on the room's campaign (logistics/MCChooseCampaignModel): this game hosts the room and may change it.
    /// </summary>
    bool CanChange() const { return _CanChange; }

    /// <summary>A guest's: what it waits for the host to do: "to begin planning", or, not in a seat, "to seat you".</summary>
    const std::string& WaitWhat() const { return _WaitWhat; }

    /// <summary>
    /// The words on the host's button that puts player <paramref name="player"/> in seat <paramref name="number"/>:
    /// "Seat 3"; for a player not in a seat and an absent player's seat, whom it replaces: "Replace Kestrel".
    /// </summary>
    std::string SeatLabel(uint32_t player, int number) const;

    /// <summary>
    /// What that button asks first, for either room to say as it says its questions: an absent player replaced by one
    /// not in a seat loses the seat's company for good, so the question names them both ("Replace Kestrel with Talon?"),
    /// its answer REPLACE and its way back CANCEL, which changes nothing. Its OnMain is the host agreeing: it's asked of
    /// the campaign again then (MCCoopSession::SeatPlayer's <c>replacing</c>), and where the absent player has come back
    /// meanwhile nothing changes, the host's chat saying so. It keeps nothing of this model, which may be gone by then.
    /// None for a button that asks nothing: the new seat's, and a seated player's move (both keep a company).
    /// </summary>
    std::optional<MCRmlDialog::MCSay> ReplaceQuestion(uint32_t player, int number) const;

    /// <summary>
    /// The host's seat button that asks nothing: player <paramref name="player"/> seated in, or moved to, seat
    /// <paramref name="number"/> (MCCoopSession::SeatPlayer), when the room offers it that seat. Whether it was done
    /// (logged when not): an absent player is never replaced here (<see cref="ReplaceQuestion"/> does it, once agreed).
    /// </summary>
    bool Seat(uint32_t player, int number);

    /// <summary>The words a company's numbers show as: "6 mechs · 8 pilots · 412,800 RP".</summary>
    static std::string FactsOf(const MCCoopStock& stock);

    /// <summary>Preferences' name of a co-op table's difficulty ("Regular").</summary>
    static std::string DifficultyName(uint8_t difficulty);

private:
    /// <summary>The mission of planet <paramref name="planet"/>'s campaign's mission <paramref name="mission"/> read from its briefing.</summary>
    static MCCoopRoomMission ReadMission(uint8_t planet, uint16_t mission);

    /// <summary>
    /// The absent player's seat that the host's button for player <paramref name="player"/>, not in a seat, and seat
    /// <paramref name="number"/> gives away for good; none for any other button.
    /// </summary>
    MCOptionalRef<const MCCoopRoomSeat> Replaced(uint32_t player, int number) const;

    bool _Shown = false;
    bool _Hosting = false;
    bool _CanBegin = false;
    bool _CanChange = false;
    std::vector<MCCoopRoomSeat> _Seats;
    std::vector<MCCoopRoomWaiter> _Waiting;
    MCCoopRoomMission _Mission;
    /// <summary>The planet and mission <see cref="_Mission"/> was read for; none yet.</summary>
    std::optional<std::tuple<uint8_t, uint16_t, std::optional<MCCoopPackage>>> _MissionOf;
    std::string _Difficulty;
    uint8_t _DifficultyChoice = 0;
    std::string _WaitWhat;
};
