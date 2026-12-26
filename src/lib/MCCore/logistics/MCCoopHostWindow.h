#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the co-op HOST GAME (ui/coop_host.rml), a window over
// CAMPAIGNS (the CO-OP of a campaign co-op plays: 1998's, or a fan campaign's, MCCoopPackages::Plays), in HOST GAME's shape: the campaign over its title ("MechCommander · Co-op");
// CO-OP CAMPAIGN, that campaign's co-op campaigns this game holds (its own and its copies, newest first:
// logistics/MCCoopRows) and a new one; WHERE (INTERNET or LAN), PLAYER NAME (the one remembered, as INTERNET's; HOST
// GAME waits for one), GAME NAME, WHO CAN JOIN (an internet game's); CANCEL, DELETE and HOST GAME. HOST GAME hosts the
// room as the games screens' HOST GAME does (a co-op room seats three), landing on the games under it, and hosts the
// co-op campaign picked there once it's up (MCCoopSession::HostInRoom). DELETE (and the Delete key) asks as LOAD GAME's
// DELETE asks of a save, then deletes this game's copy of the co-op campaign picked (none on a new one); the other
// players keep theirs. LOAD GAME is single player's.

#include "gui/MCGuiRef.h"
#include "logistics/MCCoopRows.h"
#include "logistics/MCSavesMenu.h"
#include "network/MCGamesList.h"
#include "ui/MCRmlScreen.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

class MCRmlLayer;
class MCRmlModel;

/// <summary>The co-op HOST GAME window.</summary>
class MCCoopHostWindow final : public MCRmlScreen
{
public:
    /// <summary>What HOST GAME asks for besides the co-op campaign picked.</summary>
    struct MCChoices
    {
        MCGamesWhere Where = MCGamesWhere::Internet;
        std::string PlayerName;
        std::string GameName;
        bool Public = true;
    };

    MCCoopHostWindow();
    ~MCCoopHostWindow() override;

    /// <summary>
    /// Opens over the screen shown for the release's <paramref name="campaign"/>: its rows as the copies kept say now
    /// (MCCoopCampaign::Copies), the copy <paramref name="pick"/> picked (none, or one not listed: the first row, the
    /// newest or the new one), the player's name remembered and the game's offered anew, WHERE and WHO CAN JOIN as last
    /// set.
    /// </summary>
    void OpenFor(MCSaves::MCCampaign campaign, std::optional<std::string> pick,
                 std::optional<std::string> package = std::nullopt);

    /// <summary>The campaign it hosts, its title over the window's ("MechCommander · Co-op"), its rows and the one picked.</summary>
    MCSaves::MCCampaign Campaign() const { return _Campaign; }
    const std::optional<std::string>& Package() const { return _Package; }
    const std::string& Eyebrow() const { return _Eyebrow; }
    const std::vector<MCCoopRow>& Rows() const { return _Rows; }
    int Picked() const { return _Picked; }

    /// <summary>The choices as they stand, and set as a player would (the tests').</summary>
    MCChoices Choices() const;
    void SetChoices(const MCChoices& choices);

    /// <summary>
    /// What a player's presses do (and the tests'): a row picked, HOST GAME (nothing with no name to host under), CANCEL.
    /// </summary>
    void Pick(int row);
    void PressHost();
    void PressCancel();
    /// <summary>
    /// DELETE on the co-op campaign picked (nothing on a new campaign's row): LOAD GAME's question for a save, its mission
    /// and its players named, CANCEL first; its DELETE deletes this game's copy (MCCoopCampaign::DeleteCopy), the row after
    /// it picked (the one before, for the last).
    /// </summary>
    void PressDelete();

    /// <summary>The question DELETE asks, while it shows (the tests'); none before its first.</summary>
    MCGuiHandle<MCSavesDialog> Dialog() const { return _Dialog; }

    /// <summary>The Delete key is DELETE's.</summary>
    bool OnKey(int key, int modifiers) override;
    void OnDestroy() override;

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    /// <summary>
    /// PLAYER NAME's box while the name remembered is none to host under; else the picked row, scrolled into the list's
    /// room.
    /// </summary>
    MCOptionalRef<Rml::Element> FirstFocus(Rml::ElementDocument& document) override;

private:
    void Changed();
    /// <summary>The rows read again from the copies kept, the copy <paramref name="pick"/> picked (none: the first row).</summary>
    void ReadRows(const std::optional<std::string>& pick);
    /// <summary>DELETE on, and the hint line's keys, as the row picked allows.</summary>
    void ShowDelete();
    /// <summary>HOST GAME on once PLAYER NAME holds one, as INTERNET's.</summary>
    void ShowHost();
    /// <summary>The saves' window saying <paramref name="say"/> over this one, made on first use.</summary>
    void Say(MCSavesDialog::MCSay say);

    std::unique_ptr<MCRmlModel> _Model;
    MCSaves::MCCampaign _Campaign = MCSaves::MCCampaign::Original;
    /// <summary>The fan campaign's package; none: 1998's.</summary>
    std::optional<std::string> _Package;
    /// <summary>The choices kept while the window isn't read (its first opening's, set before its document).</summary>
    MCChoices _Last;

    // The model's values.
    std::string _Eyebrow;
    std::vector<MCCoopRow> _Rows;
    int _Picked = -1;
    /// <summary>WHERE is INTERNET: WHO CAN JOIN shows.</summary>
    bool _Internet = true;
    /// <summary>The row picked is a co-op campaign kept (not a new one): DELETE is on.</summary>
    bool _CanDelete = false;
    /// <summary>DELETE's question (LOAD GAME's window for a save's), made on first use.</summary>
    MCGuiHandle<MCSavesDialog> _Dialog;
};

namespace MCCoopHostMenu
{
    /// <summary>
    /// The window opened on <paramref name="layer"/> (the menus', where CAMPAIGNS is) for
    /// <paramref name="campaign"/>, <paramref name="pick"/> picked (<see cref="MCCoopHostWindow::OpenFor"/>); made at its
    /// first use and kept. Port-only (Redux HD; SPEC-campaigns.md, "ALL"): a new campaign it hosts has its tech base ALL
    /// with <paramref name="allTech"/> (none: as Preferences has it). The campaign is package
    /// <paramref name="package"/>'s (none: 1998's).
    /// </summary>
    void Open(MCRmlLayer& layer, MCSaves::MCCampaign campaign, std::optional<std::string> pick = std::nullopt,
              std::optional<bool> allTech = std::nullopt, std::optional<std::string> package = std::nullopt);

    /// <summary>The window (none before its first use, or once destroyed).</summary>
    MCGuiHandle<MCCoopHostWindow> Window();

    /// <summary>
    /// HOST GAME: through the flow, with the one fade, the screen under the window gives way to the games
    /// <paramref name="choices"/> names (the release's own data in play and the multiplayer game made, as MULTIPLAYER
    /// makes them), landing on them with MULTIPLAYER ACCESS and the main menu under them; there the room is hosted as
    /// their HOST GAME hosts it, for a co-op campaign's players (MCGamesScreen::HostFor), and once it's up
    /// <paramref name="campaign"/>'s copy <paramref name="kept"/> (none: a new campaign) is hosted in it
    /// (MCCoopSession::HostInRoom, which lays package <paramref name="package"/>'s data for a fan campaign's), or the room
    /// says why not.
    /// </summary>
    void Host(MCSaves::MCCampaign campaign, std::optional<std::string> kept, const MCCoopHostWindow::MCChoices& choices,
              std::optional<std::string> package = std::nullopt);

    /// <summary>
    /// For the tests: the address a LAN room is hosted on (none: the LAN games' own, DirectPlay's port), so runs side by
    /// side each host on a port of its own, as their HOST GAME's tests connect first.
    /// </summary>
    void SetLanAddressForTests(std::optional<std::string> address);

    /// <summary>The words: the title over the window's, and the room's sentence when the campaign can't be hosted.</summary>
    inline constexpr std::string_view EyebrowFormat = "{} · Co-op";
    inline constexpr std::string_view NotHostedFormat = "{}'s co-op campaign couldn't be hosted.";
    /// <summary>
    /// DELETE's question, as LOAD GAME's for a save: what it deletes (this game's copy), the mission it stands before,
    /// its players and when it was saved ("Co-op with Fox, Ironside, Kestrel, saved yesterday at 22:10."); and the
    /// window's line when the disk keeps it.
    /// </summary>
    inline constexpr std::string_view DeleteQuestion = "Delete your copy of this co-op campaign?";
    inline constexpr std::string_view DeleteWord = "Delete";
    inline constexpr std::string_view MissionFormat = "Operation {}, Mission {}: {}.";
    inline constexpr std::string_view WhenFormat = "Co-op with {}, saved {}.";
    inline constexpr std::string_view WhoFormat = "Co-op with {}.";
    inline constexpr std::string_view DeleteFailedText = "Couldn't delete the co-op campaign.";
}
