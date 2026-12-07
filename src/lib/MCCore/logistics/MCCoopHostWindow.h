#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the co-op HOST GAME (ui/coop_host.rml), a window over
// CAMPAIGNS (a 1998 campaign's CO-OP) or LOAD GAME (a co-op save's HOST), in HOST GAME's shape: the campaign over its
// title ("MechCommander · Co-op"); CO-OP CAMPAIGN, that campaign's co-op campaigns this game holds (its own and its
// copies, newest first: logistics/MCCoopRows) and a new one; WHERE (INTERNET or LAN), GAME NAME, WHO CAN JOIN (an
// internet game's); CANCEL and HOST GAME. HOST GAME hosts the room as the games screens' HOST GAME does (a co-op room
// seats three), landing on the games under it, and hosts the co-op campaign picked there once it's up
// (MCCoopSession::HostInRoom).

#include "gui/MCGuiRef.h"
#include "logistics/MCCoopRows.h"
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
        std::string GameName;
        bool Public = true;
    };

    MCCoopHostWindow();
    ~MCCoopHostWindow() override;

    /// <summary>
    /// Opens over the screen shown for the release's <paramref name="campaign"/>: its rows as the copies kept say now
    /// (MCCoopCampaign::Copies), the copy <paramref name="pick"/> picked (none, or one not listed: the first row, the
    /// newest or the new one), the game's name offered anew, WHERE and WHO CAN JOIN as last set.
    /// </summary>
    void OpenFor(MCSaves::MCCampaign campaign, std::optional<std::string> pick);

    /// <summary>The campaign it hosts, its title over the window's ("MechCommander · Co-op"), its rows and the one picked.</summary>
    MCSaves::MCCampaign Campaign() const { return _Campaign; }
    const std::string& Eyebrow() const { return _Eyebrow; }
    const std::vector<MCCoopRow>& Rows() const { return _Rows; }
    int Picked() const { return _Picked; }

    /// <summary>The choices as they stand, and set as a player would (the tests').</summary>
    MCChoices Choices() const;
    void SetChoices(const MCChoices& choices);

    /// <summary>What a player's presses do (and the tests'): a row picked, HOST GAME, CANCEL.</summary>
    void Pick(int row);
    void PressHost();
    void PressCancel();

    void OnDestroy() override;

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    /// <summary>The picked row, scrolled into the list's room.</summary>
    MCOptionalRef<Rml::Element> FirstFocus(Rml::ElementDocument& document) override;

private:
    void Changed();

    std::unique_ptr<MCRmlModel> _Model;
    MCSaves::MCCampaign _Campaign = MCSaves::MCCampaign::Original;
    /// <summary>The choices kept while the window isn't read (its first opening's, set before its document).</summary>
    MCChoices _Last;

    // The model's values.
    std::string _Eyebrow;
    std::vector<MCCoopRow> _Rows;
    int _Picked = -1;
    /// <summary>WHERE is INTERNET: WHO CAN JOIN shows.</summary>
    bool _Internet = true;
};

namespace MCCoopHostMenu
{
    /// <summary>
    /// The window opened on <paramref name="layer"/> (the menus', where CAMPAIGNS and LOAD GAME are) for
    /// <paramref name="campaign"/>, <paramref name="pick"/> picked (<see cref="MCCoopHostWindow::OpenFor"/>); made at its
    /// first use and kept.
    /// </summary>
    void Open(MCRmlLayer& layer, MCSaves::MCCampaign campaign, std::optional<std::string> pick = std::nullopt);

    /// <summary>The window (none before its first use, or once destroyed).</summary>
    MCGuiHandle<MCCoopHostWindow> Window();

    /// <summary>
    /// HOST GAME: through the flow, with the one fade, the screen under the window gives way to the games
    /// <paramref name="choices"/> names (the release's own data in play and the multiplayer game made, as MULTIPLAYER
    /// makes them), landing on them with MULTIPLAYER ACCESS and the main menu under them; there the room is hosted as
    /// their HOST GAME hosts it, for a co-op campaign's players (MCGamesScreen::HostFor), and once it's up
    /// <paramref name="campaign"/>'s copy <paramref name="kept"/> (none: a new campaign) is hosted in it
    /// (MCCoopSession::HostInRoom), or the room says why not.
    /// </summary>
    void Host(MCSaves::MCCampaign campaign, std::optional<std::string> kept,
              const MCCoopHostWindow::MCChoices& choices);

    /// <summary>
    /// For the tests: the address a LAN room is hosted on (none: the LAN games' own, DirectPlay's port), so runs side by
    /// side each host on a port of its own, as their HOST GAME's tests connect first.
    /// </summary>
    void SetLanAddressForTests(std::optional<std::string> address);

    /// <summary>The words: the title over the window's, and the room's sentence when the campaign can't be hosted.</summary>
    inline constexpr std::string_view EyebrowFormat = "{} · Co-op";
    inline constexpr std::string_view NotHostedFormat = "{}'s co-op campaign couldn't be hosted.";
}
