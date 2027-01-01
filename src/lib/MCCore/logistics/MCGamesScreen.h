#pragma once

// Port-only (SPEC-menus.md's stage 3, "LAN and INTERNET"): the remade games screens, the games list's views
// (network/MCGamesList): INTERNET (the service's public games, the wider one players asked for) and LAN (this network's),
// each a list with columns, the picked game's players and lines beside it, PLAYER NAME (and on INTERNET, CODE) and
// HOST GAME and JOIN GAME along the foot. HOST GAME opens a window over the list. Joining an internet game is a job
// with INTERNET live ("Joining Steel Rain..." with CANCEL); its refusals are dialogs over it. They hand over to the
// 1998 screens through the flow: MULTIPLAYER ACCESS under them, the room over them, the UPDATE page for a newer game.

#include "gui/MCScreenFlow.h"
#include "logistics/MCMatchMaps.h"
#include "network/MCGamesList.h"
#include "ui/MCRmlScreen.h"

class MCRmlModel;
struct MCMcoSeen;

/// <summary>The change of screen a join or a host runs in while it connects (the tests wait on it).</summary>
inline constexpr std::string_view JoiningChange = "joining";

/// <summary>HOST GAME's window over the games list: the game's name, how many players, who can join.</summary>
class MCHostWindow final : public MCRmlScreen
{
public:
    /// <summary>What the window's HOST GAME asks for.</summary>
    struct MCHost
    {
        std::string GameName;
        int32_t MaxPlayers = 6;
        bool Public = true;
    };

    explicit MCHostWindow(MCGamesWhere where);

    /// <summary>Opens over the list, its name the game offers (<paramref name="gameName"/>), the rest as last set.</summary>
    void OpenWith(std::string gameName);

    /// <summary>What HOST GAME does with the window's choices.</summary>
    std::function<void(const MCHost& host)> Hosting;

    /// <summary>The window's choices as they stand (the tests set them as a player would).</summary>
    MCHost Choices() const;
    void SetChoices(const MCHost& host);

    /// <summary>HOST GAME, as a click would.</summary>
    void PressHost() const;

    /// <summary>
    /// The game's name the window offers player <paramref name="player"/> ("Fox's game"; "Player's game" for none; "Game"
    /// for one whose name a public game's can't have, <see cref="RefusesGame"/>), and
    /// a name typed as it's hosted ("Game" for none). Port-only (the workspace's SPEC-coop.md, "Hosting"): the co-op
    /// HOST GAME's too.
    /// </summary>
    static std::string OfferedName(std::string_view player);
    static std::string HostedName(std::string_view typed);

    /// <summary>
    /// Whether <paramref name="player"/>, a player's name as typed, has more than spaces: HOST GAME and JOIN GAME wait for
    /// one (the co-op HOST GAME's too).
    /// </summary>
    static bool Named(std::string_view player);

    /// <summary>
    /// Port-only (Redux HD): whether <paramref name="player"/>, a player's name as typed, is refused (an offensive one:
    /// network/MCNameFilter.h), said in a dialog of <paramref name="eyebrow"/>'s whose OK does <paramref name="back"/>
    /// (the keys back in its box): nothing is saved, sent or hosted then. INTERNET's, LAN's and the co-op HOST GAME's.
    /// </summary>
    static bool RefusesPlayer(std::string_view player, std::string eyebrow, std::function<void()> back);

    /// <summary>
    /// The same of a game's name as it's hosted; swearing too in one <paramref name="listed"/>, whom strangers see (a
    /// public game on INTERNET), which the service's list would leave out without a word to its host.
    /// </summary>
    static bool RefusesGame(std::string_view game, bool listed, std::string eyebrow, std::function<void()> back);

    /// <summary>The fewest and the most players a game takes (a game rule).</summary>
    static constexpr int32_t FewestPlayers = 2;
    static constexpr int32_t MostPlayers = 6;

protected:
    void OnLoaded(Rml::ElementDocument& document) override;

private:
    MCGamesWhere _Where;
};

/// <summary>
/// JOIN GAME on a locked game in INTERNET's list, a window over the list in HOST GAME's shape: the game's name over
/// PASSWORD (MechCommander Online's locked room: SPEC-mco-rooms.md) or CODE (a private game: SPEC-in-game-lobby.md),
/// CANCEL and JOIN GAME. A code's JOIN GAME is off until a code's length is typed.
/// </summary>
class MCPasswordWindow final : public MCRmlScreen
{
public:
    /// <summary>What the window asks for.</summary>
    enum class MCAsks
    {
        /// <summary>MCO's locked room's password.</summary>
        Password,
        /// <summary>Port-only (Redux HD): a private game's code.</summary>
        Code
    };

    explicit MCPasswordWindow(MCAsks asks = MCAsks::Password);

    MCAsks Asks() const { return _Asks; }

    /// <summary>Opens over the list for the game named <paramref name="roomName"/>, its box empty.</summary>
    void OpenFor(std::string roomName);

    /// <summary>What JOIN GAME does with what was typed (a code as typed: <see cref="MCGamesScreen"/> reads it).</summary>
    std::function<void(std::string typed)> Joining;

    /// <summary>The password or code, as a player would type it (the tests').</summary>
    void SetTyped(std::string_view typed);
    /// <summary>JOIN GAME, as a click would (nothing while it's off): the box emptied as what was typed goes.</summary>
    void PressJoin();
    /// <summary>Whether JOIN GAME is on: always for a password, once a code's length is typed for a code.</summary>
    bool CanJoin() const;

protected:
    void OnLoaded(Rml::ElementDocument& document) override;

private:
    /// <summary>What's typed in the box as it stands.</summary>
    std::string Typed() const;
    /// <summary>JOIN GAME on or off as what's typed stands.</summary>
    void ShowJoin();

    MCAsks _Asks;
    std::string _RoomName;
};

/// <summary>INTERNET or LAN (<c>ui/internet.rml</c>, <c>ui/lan.rml</c>), the games list's view.</summary>
class MCGamesScreen final : public MCRmlScreen
{
public:
    explicit MCGamesScreen(MCGamesWhere where);
    ~MCGamesScreen() override;

    MCGamesWhere Where() const { return _Where; }
    /// <summary>Its model: the games, and the game being joined or hosted.</summary>
    MCGamesList& List() { return _List; }
    MCGameJoin& Join() { return _Join; }

    /// <summary>For the tests: what shows, as a player reads it.</summary>
    struct MCSeen
    {
        /// <summary>The header's line: "58 online, 15 in games", "3 games on this network", "Offline".</summary>
        std::string Counts;
        /// <summary>The list's line when it has no rows ("No open games."), empty with rows.</summary>
        std::string Empty;
        bool Retry = false;
        bool Update = false;
        /// <summary>Each row's columns joined by " | ": "Steel Rain | 2/6 | Europe | Open".</summary>
        std::vector<std::string> Rows;
        int32_t Picked = -1;
        std::string PickName;
        std::vector<std::string> PickLines;
        std::vector<std::string> PickPlayers;
        bool CanJoin = false;
        bool CanHost = false;
        /// <summary>In MCO's room: its name, the line under it ("Waiting for Bob to start."), and each player's row.</summary>
        bool InRoom = false;
        std::string RoomName;
        std::string RoomLine;
        std::vector<std::string> RoomPlayers;
        /// <summary>The room's chat: "BOB: gl hf", or MCO's own line ("CLANNER joined the room.").</summary>
        std::vector<std::string> RoomChat;
        /// <summary>
        /// Port-only (Redux HD): what the room's host's card offers a guest: "Request host", MCO's wait before it can
        /// ask again ("Request host in 1:30"), or nothing.
        /// </summary>
        std::string HostCardAsk;
    };

    MCSeen Seen() const;

    /// <summary>The player's name and the code typed, as a player would type them.</summary>
    void SetPlayerName(std::string name);
    void SetCode(std::string code);
    const std::string& PlayerName() const { return _PlayerName; }

    /// <summary>Picks row <paramref name="row"/> (a click on it), or the game with <paramref name="key"/>.</summary>
    void PickRow(int32_t row);
    void PickKey(std::string_view key);

    /// <summary>The buttons, as a click would press them.</summary>
    void PressJoin();
    void PressHost();
    void PressRetry();
    void PressUpdate();
    /// <summary>LEAVE in MCO's room (ESC does it too): back to the list.</summary>
    void PressLeave();
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Getting it back"): REQUEST HOST on the host's card in MCO's room (its
    /// right-click, or ENTER with the card's keys): MCO asked (MCMcoRooms::RequestHost), unless the card offers it not.
    /// </summary>
    void PressRequestHost();
    static constexpr std::string_view RequestHostWord = "Request host";

    /// <summary>The locked room's password window (none before a locked room was first joined).</summary>
    MCGuiHandle<MCPasswordWindow> PasswordWindow() const { return _PasswordWindow; }
    /// <summary>A private game's code window (none before a private game was first joined).</summary>
    MCGuiHandle<MCPasswordWindow> CodeWindow() const { return _CodeWindow; }

    /// <summary>HOST GAME's window (none before HOST GAME first opened it).</summary>
    MCGuiHandle<MCHostWindow> HostWindow() const { return _HostWindow; }

    /// <summary>
    /// Hosts a game as <paramref name="host"/> says (HOST GAME's window's HOST GAME), the player's name remembered.
    /// </summary>
    void Host(const MCHostWindow::MCHost& host);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): hosts a game as <paramref name="host"/> says for
    /// another screen (CAMPAIGNS' and LOAD GAME's co-op HOST GAME, whose change of screen shows this one), as HOST GAME
    /// does, then <paramref name="roomUp"/> once its room is set up, before it shows. On LAN at once (its room comes up
    /// in the same change); an internet game's wait, a change of its own, once the change showing this screen is over.
    /// </summary>
    void HostFor(const MCHostWindow::MCHost& host, std::function<void()> roomUp);

    void OnFrame() override;
    void OnDestroy() override;

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    void OnShow() override;
    void OnHide() override;
    MCOptionalRef<Rml::Element> FirstFocus(Rml::ElementDocument& document) override;

private:
    /// <summary>A row as the document binds it.</summary>
    struct MCRow
    {
        std::string Name;
        std::string Players;
        std::string Where;
        std::string Now;
        bool Off = false;
        bool Needs = false;

        bool operator==(const MCRow&) const = default;
    };

    /// <summary>A line of the picked game's.</summary>
    struct MCLine
    {
        std::string Text;

        bool operator==(const MCLine&) const = default;
    };

    /// <summary>A player of the picked game's (a type of its own: the model binds one list to each row type).</summary>
    struct MCPlayer
    {
        std::string Text;

        bool operator==(const MCPlayer&) const = default;
    };

    /// <summary>
    /// What JOIN GAME does with a picked game (<see cref="ActionOf"/>). Port-only (the WIP 14 review): the button and
    /// the press each decided it, and disagreed (a full private game a newer version plays lit JOIN, which did nothing).
    /// </summary>
    enum class MCPickAction : uint8_t
    {
        /// <summary>Nothing: JOIN is off (in battle, full, a private game that is).</summary>
        None,
        /// <summary>A private game's code asked (its window), a newer one's update after.</summary>
        AskCode,
        /// <summary>A newer game's dialog, its UPDATE.</summary>
        SayNeedsNewer,
        /// <summary>MCO's locked room's password asked.</summary>
        AskPassword,
        /// <summary>MCO's room joined through MCO.</summary>
        JoinMco,
        /// <summary>The game joined.</summary>
        Join,
    };

    /// <summary>What JOIN GAME does with the picked game <paramref name="game"/>.</summary>
    static MCPickAction ActionOf(const MCListedGame& game);
    /// <summary>The list as the model last heard it, copied into what the document binds.</summary>
    void ShowList();
    /// <summary>The picked game's players and lines.</summary>
    void ShowPick();
    /// <summary>JOIN GAME and HOST GAME on or off as the pick, the code and the list stand.</summary>
    void ShowButtons();
    /// <summary>The code typed, upper-cased, when it's a code's length.</summary>
    std::optional<std::string> TypedCode() const;
    /// <summary>Whether a code is being typed in CODE (INTERNET's; any of one): it wins over the pick.</summary>
    bool TypingCode() const;
    /// <summary>The picked game, while listed.</summary>
    std::optional<MCListedGame> Picked() const;
    /// <summary>The place's name, what the screen's dialogs belong to ("Internet", "LAN").</summary>
    std::string Place() const;
    /// <summary>
    /// A listed game's map, sent as its own name (<paramref name="written"/>, its LongMissionName), by the name this
    /// game's menus show it by (MCShownMapName), as the shared catalogue of this game's maps knows them.
    /// </summary>
    static std::string ShownMap(std::string_view written);

    /// <summary>Hosts as <paramref name="host"/> says: HOST GAME's window hidden, the host begun.</summary>
    void BeginHost(const MCHostWindow::MCHost& host);
    /// <summary>Begins joining or hosting as <paramref name="ask"/> says, its wait shown or its end.</summary>
    void Begin(MCGameJoin::MCAsk ask);
    /// <summary>The join's or the host's wait over the list ("Joining Steel Rain..." with CANCEL), its change started.</summary>
    void ShowWait();
    /// <summary>The join's or the host's end: its room opened, or its refusal said over the list.</summary>
    void Ended(MCGameJoin::MCEnd end);
    /// <summary>
    /// Its refusal said, with RETRY or UPDATE when they can help; RETRY's room does <paramref name="roomUp"/> once it's up
    /// (<see cref="HostFor"/>'s, none for any other).
    /// </summary>
    void SayRefusal(std::function<void()> roomUp);
    /// <summary>The focus to the first game, once the first rows have come and are laid out.</summary>
    void FocusFirstRow();
    /// <summary>
    /// The focus from the row the picked game left (<see cref="_FocusFrom"/>) to the one it's on now, once laid out.
    /// </summary>
    void FollowPick();
    /// <summary>A newer game's dialog: "Needs version 0.7.2" over "You have 0.7.0.", CANCEL and UPDATE.</summary>
    void SayNeedsNewer(const MCListedGame& game);
    /// <summary>The UPDATE page (the 1998 one until stage 6), a newer game joined after the restart if one is given.</summary>
    void OpenUpdate(std::optional<MCListedGame> joinAfter);
    /// <summary>CANCEL on the wait: the join called off, the list staying up.</summary>
    void CallOff();

    // MechCommander Online's rooms (SPEC-mco-rooms.md), in the list like any other game.

    /// <summary>
    /// The window that asks <paramref name="asks"/> for the locked game <paramref name="game"/> (made at its first use,
    /// kept in <paramref name="window"/>), its JOIN GAME joining it as <paramref name="join"/> says with what was typed.
    /// </summary>
    void AskFor(const MCListedGame& game, MCPasswordWindow::MCAsks asks, MCGuiHandle<MCPasswordWindow>& window,
                void (MCGamesScreen::*join)(const MCListedGame&, std::string));
    /// <summary>The password's window for MCO's locked room <paramref name="game"/>, its JOIN GAME joining it.</summary>
    void AskPassword(const MCListedGame& game);
    /// <summary>
    /// Port-only (Redux HD; SPEC-in-game-lobby.md): the code's window for the private game <paramref name="game"/>, its
    /// JOIN GAME joining by the code typed.
    /// </summary>
    void AskCode(const MCListedGame& game);
    /// <summary>
    /// A private game <paramref name="game"/> joined by the code <paramref name="typed"/> as the CODE box joins (a
    /// newer game's update first); a wrong code is said as the CODE box's is ("No game has the code K7QX.").
    /// </summary>
    void JoinPrivate(const MCListedGame& game, std::string typed);
    /// <summary>JOIN GAME on MCO's room <paramref name="game"/>, with its password when it's locked.</summary>
    void JoinMco(const MCListedGame& game, std::string password);
    /// <summary>Each frame: what MCO says, as it changes: the room, its waits, its match, its refusals.</summary>
    void TendMco();
    /// <summary>
    /// Port-only (Redux HD): each frame, a player name MCO refused as another's: said once a name, its box then typed in
    /// again; and MCO asked again under another, once the player has left the box.
    /// </summary>
    void TendMcoName();
    /// <summary>The room's players and line, or the list again once out of it.</summary>
    void ShowMcoRoom(const MCMcoSeen& seen);
    /// <summary>Port-only (Redux HD): a locked room's password or a private game's code no longer asked for.</summary>
    void PutAwayAsks();
    /// <summary>A wait over the list (<paramref name="text"/>) whose CANCEL leaves MCO's room.</summary>
    void ShowMcoWait(std::string text);
    /// <summary>
    /// The service has turned this game away (MCGamesList::TurnedAway) while a room of MCO's was being joined: the join is
    /// called off, as CANCEL does. A player in the room already stays, as when INTERNET closes.
    /// </summary>
    void CallOffMcoJoin();
    /// <summary>MCO's match: the game joins it through the guest's bridge (its join's wait over the room).</summary>
    void TendMcoMatch(const MCMcoSeen& seen);
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Getting it back"): what the host's card offers now (MCSeen's
    /// HostCardAsk), and whether the card with the keys is the one offering REQUEST HOST.
    /// </summary>
    std::string HostCardAsk() const;
    bool HostCardHasKeys() const;
    /// <summary>Each frame in MCO's room: the host's card's count of MCO's wait, and ENTER's word, as they change.</summary>
    void ShowHostCard();
    /// <summary>
    /// Port-only (Redux HD): the room MCO made this guest the host of (MCMcoSeen::Reclaim) hosted as an internet game,
    /// once, named as the room, for as many players, private when it's locked.
    /// </summary>
    void HostReclaimed(const MCMcoSeen& seen);
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Getting it back"): a guest in MCO's room that the service's list
    /// shows is an internet game's room moves into that game (joined as JOIN GAME joins it), once, within MoveWait of the
    /// room's host changing (the room taken back). A game the list paired with the room before that is never followed:
    /// the game a hand-over just ended (listed a moment longer), or one claiming the room ahead (the list's pairs are
    /// its hosts' word).
    /// </summary>
    void MoveIntoCarryingGame();
    static constexpr std::chrono::seconds MoveWait{30};
    MCGamesWhere _Where;
    MCGamesList _List;
    MCGameJoin _Join;
    /// <summary>The join's room set up; its change fades the list out and shows it.</summary>
    bool _Entered = false;
    /// <summary>
    /// Port-only (Redux HD), LAN: when a join whose host hasn't answered yet shows its wait (a host on this network
    /// answers within a few frames, as the 1998 LAN screen's join, which showed none).
    /// </summary>
    std::optional<std::chrono::steady_clock::time_point> _LanWaitAt;
    /// <summary>The list let go while the player is away (logistics/MCIdleCheck.h), opened again at the next input.</summary>
    bool _Away = false;
    /// <summary>The first rows have come: the focus moves to the first game once they're laid out.</summary>
    bool _FocusFirstRow = false;
    /// <summary>The row the picked game was on as the list moved it, while the focus is still to follow it.</summary>
    std::optional<int> _FocusFrom;
    /// <summary>The picked game on the list as last shown (its row <see cref="_PickedRow"/>).</summary>
    std::optional<std::string> _ShownPick;
    std::optional<std::string> _PickedKey;
    /// <summary>The revision of the maps (MCMatchMapCatalogue) the picked game's lines were named by.</summary>
    uint64_t _MapsRevision = 0;
    MCGuiHandle<MCHostWindow> _HostWindow;
    MCHostWindow::MCHost _LastHost;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): another screen's host (<see cref="HostFor"/>) waiting for the
    /// change that shows this screen to end, and what runs once its room is set up.
    /// </summary>
    std::optional<MCHostWindow::MCHost> _HostAhead;
    std::function<void()> _RoomUp;
    MCGuiHandle<MCPasswordWindow> _PasswordWindow;
    MCGuiHandle<MCPasswordWindow> _CodeWindow;
    /// <summary>The locked game picked for the password's or the code's window's JOIN GAME.</summary>
    std::optional<MCListedGame> _Locked;
    /// <summary>MCO's room the room's chat box was last shown for (its RoomId; none: out of a room).</summary>
    std::optional<std::string> _SayRoom;

    /// <summary>A room of the list in MCO's game.</summary>
    struct MCRoomRow
    {
        std::string Name;
        std::string Now;
        bool Ready = false;
        bool Host = false;
        /// <summary>Port-only (Redux HD): the host's card's REQUEST HOST, offered now, and its words for the hint line.</summary>
        bool Askable = false;
        std::string Ask;

        bool operator==(const MCRoomRow&) const = default;
    };

    /// <summary>A line of MCO's room's chat: who said it (none for MCO's own line) and what.</summary>
    struct MCRoomChatLine
    {
        std::string Name;
        std::string Text;
        bool Event = false;

        bool operator==(const MCRoomChatLine&) const = default;
    };

    // MCO, as last heard: its revision; the player has joined (or is joining) a room, so what it says is said; the wait
    // shown; the match port the game joined; the refusal and the room's end last said (each once).
    uint64_t _McoRevision = 0;
    bool _McoAsked = false;
    bool _McoWaiting = false;
    uint16_t _McoMatchPort = 0;
    /// <summary>Port-only (Redux HD): the match's game on our games service the game joined (MCMcoSeen::GameCode).</summary>
    std::string _McoMatchCode;
    /// <summary>
    /// Port-only (Redux HD): REQUEST HOST's state as MCO's room last showed it (whether the room's guest can ask, one
    /// waiting, MCO's wait), the room hosted again once MCO made this guest its host, and the game moved into.
    /// </summary>
    bool _CanAskHost = false;
    bool _HostAsked = false;
    std::optional<std::chrono::steady_clock::time_point> _AskAgainAt;
    std::string _ReclaimHosted;
    /// <summary>The join under way is the hosting of a room MCO made this guest the host of.</summary>
    bool _ReclaimJoin = false;
    std::string _MovedInto;
    std::string _HostRoom;
    std::string _RoomHostLast;
    std::optional<std::chrono::steady_clock::time_point> _HostMovedAt;
    std::set<std::string> _PairedBefore;
    /// <summary>The games claiming the room since its host last changed (paired before, once it changes again).</summary>
    std::set<std::string> _WindowCodes;
    /// <summary>Port-only (Redux HD): the name MCO refused as another's (MCMcoSeen::NameTaken), and the last one said.</summary>
    std::string _McoNameTaken;
    std::string _McoNameSaid;
    std::string _McoRefusalSaid;
    std::string _McoLeftSaid;

    // What the document binds (the model's values at its top level).
    std::unique_ptr<MCRmlModel> _Model;
    std::vector<MCRow> _Rows;
    std::string _Counts;
    std::string _Empty;
    bool _Retry = false;
    bool _Update = false;
    int _PickedRow = -1;
    std::string _PickName;
    std::string _PickCount;
    std::vector<MCLine> _PickLines;
    std::vector<MCPlayer> _PickPlayers;
    std::string _PlayerName;
    std::string _Code;
    bool _CanJoin = false;
    bool _CanHost = true;
    bool _InRoom = false;
    std::string _RoomName;
    std::string _RoomLine;
    std::vector<MCRoomRow> _RoomPlayers;
    std::vector<MCRoomChatLine> _RoomChat;
};

/// <summary>INTERNET's and LAN's kinds in the screen flow (logistics/MCMenuScreens registers them).</summary>
MCScreenFlow::MCScreenKind MCGamesKind(MCGamesWhere where);

/// <summary>The games screen made (none before it first opened).</summary>
MCGuiHandle<MCGamesScreen> MCGamesScreenOf(MCGamesWhere where);

/// <summary>
/// The games screen shown at once, the screen logistics shows hidden (a change's dark work, as the ways back from a room,
/// a match or an update have it); the stack follows at the change's end.
/// </summary>
void ShowGamesNow(MCGamesWhere where);

/// <summary>LAN shown at once over TCP/IP (the network chosen, back from a room or a match), as INTERNET is.</summary>
void ShowLanScreen();

/// <summary>
/// The LAN games found again (a room left: the original's DoTheTcpThang): connects over TCP/IP and shows the remade LAN
/// screen.
/// </summary>
void DoTheTcpThang();

/// <summary>The game quitting: the screens' lists let go (their sockets closed) before RmlUi stops.</summary>
void ReleaseGamesScreens();
