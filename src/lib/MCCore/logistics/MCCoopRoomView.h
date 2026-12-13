#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting" and "Joining"): the remade room's drawing of a co-op
// campaign's room (ui/room.rml's coop parts), which only reads the co-op room's model (logistics/MCCoopRoomModel): in
// the teams' place SEATS, numbered, each its player's card (HOST beside the host's) with its company under the name, an
// absent player's seat or the new one sunk and OPEN, then NOT IN A SEAT; in the map's place the mission (its picture,
// name, where it is, whose copy, its briefing's orders; the host's CHANGE under them, opening CHOOSE CAMPAIGN) and OPTIONS
// with DIFFICULTY in the match options'; the guest's foot line ("Waiting for Fox to begin planning", or "to seat you").
// The host's seat buttons (SEAT 1 to SEAT 3; REPLACE KESTREL for an absent player's seat offered to a player not in one,
// which asks first) show on a player's card under the pointer or with the keys, as a match room's TEAM 1 and TEAM 2 do.

#include "logistics/MCChooseMapWindow.h"
#include "logistics/MCCoopRoomModel.h"

#include <RmlUi/Core/ElementDocument.h>

#include <string>
#include <vector>

class MCRmlModel;

/// <summary>Port-only (Redux HD): the remade room's co-op parts, bound in the room's model.</summary>
class MCCoopRoomView
{
public:
    /// <summary>For the tests and the shots: what the co-op room shows, as a player reads it.</summary>
    struct MCSeen
    {
        bool Shown = false;
        /// <summary>Each seat as it reads: "1 | Fox | Host | 6 mechs · 8 pilots · 412,800 RP", "3 | Kestrel's seat | Open | ...".</summary>
        std::vector<std::string> Seats;
        /// <summary>NOT IN A SEAT's players, by name.</summary>
        std::vector<std::string> Waiting;
        /// <summary>The host's seat buttons, each as "<name>: <its words>" ("Fox: Seat 2", "Talon: Replace Kestrel").</summary>
        std::vector<std::string> Buttons;
        std::string Title;
        std::string Where;
        std::string Copy;
        std::vector<std::string> Orders;
        std::string Difficulty;
        /// <summary>A guest's foot line's end: "to begin planning", "to seat you".</summary>
        std::string WaitWhat;
        bool CanBegin = false;
        /// <summary>Port-only (the workspace's SPEC-coop.md, "Hosting"): the host's CHANGE under the mission shows.</summary>
        bool CanChange = false;
    };

    /// <summary>Its values, lists and the seat buttons' action (<c>coop_seat(player, n)</c>) bound in the room's model.</summary>
    void Bind(MCRmlModel& model);

    /// <summary>The co-op room's model read again, and what changed in it said to <paramref name="model"/>.</summary>
    void Show(MCRmlModel& model, MCOptionalRef<Rml::ElementDocument> document);

    /// <summary>
    /// Port-only (the 0.8.6 trial's playtest): the host's DIFFICULTY switch under OPTIONS (room.rml's), on the difficulty
    /// the seats last told; a guest sees the difficulty's name alone.
    /// </summary>
    static constexpr const char* DifficultyId = "coop-difficulty";

    /// <summary>Whether the room shows a co-op campaign (its model's).</summary>
    bool Shown() const { return _Shown; }

    /// <summary>The room's eyebrow for a co-op room at <paramref name="place"/> ("LAN"): "LAN · Co-op".</summary>
    static std::string Eyebrow(std::string_view place);

    /// <summary>
    /// The host's seat button: player <paramref name="player"/> to seat <paramref name="number"/> (the model's Seat), or
    /// the question it asks first said over the room (the model's ReplaceQuestion). Whether it was done, or asked.
    /// </summary>
    bool PressSeat(uint32_t player, int number);

    MCSeen Seen() const;

    const MCCoopRoomModel& Model() const { return _Model; }

private:
    /// <summary>A seat as the document binds it: its seat buttons as flags, a row's own list being avoided.</summary>
    struct MCSeatRow
    {
        int Number = 0;
        int Player = 0;
        std::string Name;
        std::string Colour;
        bool Host = false;
        bool Me = false;
        bool Open = false;
        bool New = false;
        /// <summary>The host's REMOVE reaches it (another player's card), as a match room's cards.</summary>
        bool Removable = false;
        std::string Facts;
        bool To1 = false;
        bool To2 = false;
        bool To3 = false;

        bool operator==(const MCSeatRow&) const = default;
    };

    /// <summary>A player not in a seat as the document binds it.</summary>
    struct MCWaiterRow
    {
        int Player = 0;
        std::string Name;
        std::string Colour;
        bool Me = false;
        bool Removable = false;
        bool To1 = false;
        bool To2 = false;
        bool To3 = false;
        /// <summary>The seat buttons' words (the model's SeatLabel), each with its flag.</summary>
        std::string Word1;
        std::string Word2;
        std::string Word3;

        bool operator==(const MCWaiterRow&) const = default;
    };

    /// <summary>The model's value <paramref name="name"/> set to <paramref name="now"/>, said when it changed.</summary>
    template <typename T> void Keep(MCRmlModel& model, const char* name, T& value, T now);

    MCCoopRoomModel _Model;
    bool _Shown = false;
    bool _Hosting = false;
    std::vector<MCSeatRow> _Seats;
    std::vector<MCWaiterRow> _Waiting;
    std::string _Title;
    std::string _Where;
    std::string _Copy;
    std::vector<MCDescriptionLine> _Lines;
    std::string _Difficulty;
    std::string _WaitWhat;
    /// <summary>The host's CHANGE under the mission, opening CHOOSE CAMPAIGN (MCCoopRoomModel::CanChange).</summary>
    bool _CanChange = false;
};
