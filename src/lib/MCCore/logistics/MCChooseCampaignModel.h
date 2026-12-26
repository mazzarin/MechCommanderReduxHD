#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): CHOOSE CAMPAIGN's state and actions, for both
// INTERFACE STYLEs (the remade room's window draws it, logistics/MCChooseCampaignWindow; CLASSIC's will). A room opened
// with nothing chosen whose PLAYERS is two or three offers it to its host beside CHOOSE MAP (four or more never; a
// launcher's room, whose size is the launcher's, while three or fewer are in); a co-op room's host's CHANGE opens it on
// the room's campaign. It lists 1998's two campaigns (MechCommander, Desperate Measures), then the fan campaigns got that
// co-op plays (MCCoopPackages::Plays), one picked, and the picked one's co-op campaigns this game holds, newest first, then a new one (logistics/MCCoopRows, as
// the co-op HOST GAME lists them), one picked. CHOOSE makes the room co-op on the one picked, or switches a co-op room to
// it (MCCoopSession::HostInRoom), its players asking for their seats again by their keys. Going back to a match is leaving
// and hosting again.

#include "logistics/MCCoopRows.h"
#include "logistics/MCSaves.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

class MCRoomModel;

/// <summary>Port-only (Redux HD): a co-op campaign as CHOOSE CAMPAIGN chooses it.</summary>
struct MCCoopChoice
{
    /// <summary>The campaign it plays, by its slot.</summary>
    MCSaves::MCCampaign Campaign = MCSaves::MCCampaign::Original;
    /// <summary>The copy this game keeps (MCCoopCampaign::Id); none: a new co-op campaign.</summary>
    std::optional<std::string> Kept;
    /// <summary>The fan campaign's package; none: 1998's.</summary>
    std::optional<std::string> Package;

    bool operator==(const MCCoopChoice&) const = default;
};

/// <summary>Port-only (Redux HD): a campaign co-op plays as CHOOSE CAMPAIGN lists it.</summary>
struct MCChooseCampaignEntry
{
    MCSaves::MCCampaign Campaign = MCSaves::MCCampaign::Original;
    /// <summary>The fan campaign's package; none: 1998's.</summary>
    std::optional<std::string> Package;
    /// <summary>
    /// Its name ("MechCommander") over its line ("FASA Interactive · 30 missions"), and its authors as its page names them.
    /// </summary>
    std::string Name;
    std::string Line;
    std::string Authors;

    bool operator==(const MCChooseCampaignEntry&) const = default;
};

/// <summary>Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): CHOOSE CAMPAIGN's state and actions.</summary>
class MCChooseCampaignModel
{
public:
    /// <summary>
    /// Whether room <paramref name="room"/> offers CHOOSE CAMPAIGN beside CHOOSE MAP: this game hosts it and may change
    /// it, nothing is chosen yet, and its PLAYERS is two or three (MCHostWindow::FewestPlayers to a co-op campaign's most
    /// seats). A launcher's room, whatever its size: three players or fewer are in.
    /// </summary>
    static bool Offered(const MCRoomModel& room);

    /// <summary>The campaign this game's co-op room plays, as CHANGE picks it; none while it hosts no co-op campaign.</summary>
    static std::optional<MCCoopChoice> RoomsChoice();

    /// <summary>
    /// CHOOSE on <paramref name="choice"/>: hosted in this game's room (MCCoopSession::HostInRoom), the room co-op's
    /// from then on, unless it plays that copy already, its mission not cancelled. Whether the room plays it (logged
    /// when not).
    /// </summary>
    static bool Host(const MCCoopChoice& choice);
    /// <summary>
    /// What the room says once <see cref="Host"/> hasn't hosted <paramref name="choice"/>: more players are in than a co-op
    /// campaign has (one came into a launcher's room while its host chose), or that the campaign, named, couldn't be.
    /// </summary>
    static std::string NotHostedText(const MCCoopChoice& choice);

    /// <summary>
    /// The campaigns and the co-op campaigns this game keeps read again, <paramref name="pick"/> picked (a room's: its
    /// campaign and its copy, the newest of that campaign's when the copy is gone); with none, MechCommander and its first
    /// row (its newest co-op campaign, or a new one).
    /// </summary>
    void Read(const std::optional<MCCoopChoice>& pick);

    const std::vector<MCChooseCampaignEntry>& Campaigns() const { return _Campaigns; }
    int PickedCampaign() const { return _PickedCampaign; }

    /// <summary>The picked campaign's co-op campaigns, newest first, then a new one.</summary>
    const std::vector<MCCoopRow>& Rows() const { return _Rows; }
    int PickedRow() const { return _PickedRow; }

    /// <summary>The picked campaign's name ("MechCommander") and its authors ("FASA Interactive").</summary>
    std::string Title() const;
    std::string Authors() const;

    /// <summary>
    /// The mission the picked row plays next (a copy's, or a new campaign's first), whose briefing map shows: its
    /// scenario ("mis0203"); empty when the campaign's data names none.
    /// </summary>
    const std::string& Scenario() const { return _Scenario; }
    /// <summary>Its briefing map's picture as the page names it, from its campaign's own data (MCRmlArt::MapSource); empty with no scenario.</summary>
    std::string MapSource() const;
    /// <summary>Port-only (CLASSIC): that mission's operation and its place in it, from 1; none with no scenario.</summary>
    std::optional<std::pair<int, int>> Place() const { return _Place; }

    /// <summary>A campaign picked (its rows read, the first picked), and a row; whether the pick changed.</summary>
    bool PickCampaign(int at);
    bool PickRow(int at);

    /// <summary>What CHOOSE hosts: the picked campaign's picked row; none without one.</summary>
    std::optional<MCCoopChoice> Choice() const;

    /// <summary>
    /// <paramref name="choice"/> as the log names it: "MechCommander's co-op campaign 0123...", "a new MechCommander co-op
    /// campaign".
    /// </summary>
    static std::string Logged(const MCCoopChoice& choice);

    /// <summary>The words: a campaign's line, its authors and how many missions it has.</summary>
    static constexpr std::string_view LineFormat = "{} · {} missions";
    static constexpr std::string_view TooManyText = "Co-op is for three players at most.";

private:
    /// <summary>The picked campaign; none while none is.</summary>
    MCOptionalRef<const MCChooseCampaignEntry> Picked() const;
    /// <summary>The picked campaign's rows read from the copies kept, the copy <paramref name="kept"/> picked (none: the first).</summary>
    void ReadRows(const std::optional<std::string>& kept);
    /// <summary>The picked row's next mission (<see cref="Scenario"/>) read again.</summary>
    void ReadScenario();

    std::vector<MCChooseCampaignEntry> _Campaigns;
    int _PickedCampaign = -1;
    /// <summary>The co-op campaigns this game keeps of the picked campaign's data (its package's, or 1998's), as last read.</summary>
    std::vector<MCCoopCopy> _Copies;
    std::vector<MCCoopRow> _Rows;
    int _PickedRow = -1;
    std::string _Scenario;
    std::optional<std::pair<int, int>> _Place;
};
