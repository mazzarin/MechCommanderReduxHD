#pragma once

// Port-only (SPEC-menus.md, "The results"; stage 9, step 1): the mission's results as designed, one RmlUi screen
// (ui/results.rml) over the whole battlefield as it ended, on the mission's layer at its INTERFACE SIZE. Single
// player, as 1998's screen: the mission's name and MISSION SUCCESSFUL or MISSION FAILED and the RP earned along the top;
// the battle's five numbers, the objectives and the salvage at the left; every pilot who dropped at the right (a card
// each with their 'Mech as the battle left it, two columns of six), counted up a step at a time as 1998's
// (MCResultsCount; Escape shows the rest at once), then NEXT MISSION or REPLAY MISSION. A match's, as 1998's: its
// numbers for the player's team, the commanders by kills and the best pilot at the left; at the right the same boxes, a
// side's pilots at a time (a switch over them, Z and C: FRIENDLY first, then ENEMY); REMATCH (the host's, when a guest
// can have it) and DONE. What it shows is worked out once (mission/MCMissionEnd, as the 1998 screen's), what it reads of
// the battle's interface through mission/MCResultsReads; its presses go the 1998 screen's ways
// (MCMission::LeaveResults, MCRoomEnd::Rematch). The 1998 screen (mission/MCMissionResultsScreen) is no longer made.
// Port-only (SPEC-menus.md's INTERFACE STYLE): in CLASSIC the same rows are drawn as release 12 drew its results
// (mission/MCResultsClassic, ui/classic/results.rml); F7 or the switch turns one into the other where they stand.

#include "mission/MCMissionEnd.h"
#include "mission/MCSalvageLines.h"
#include "ui/MCRmlPips.h"
#include "ui/MCRmlScreen.h"

class MCResultsClassic;
class MCRmlModel;

/// <summary>The results screen.</summary>
class MCResultsScreen final : public MCRmlScreen
{
public:
    /// <summary>
    /// One of the battle's five numbers: hidden until the count reaches it, its place held meanwhile (the strip never
    /// grows as they show).
    /// </summary>
    struct MCFigure
    {
        std::string Number;
        std::string What;
        bool Shown = false;
    };

    /// <summary>How an objective stood as the mission ended.</summary>
    enum class MCObjectiveState : uint8_t
    {
        Open,
        Done,
        Failed
    };

    /// <summary>The group an objective's row starts.</summary>
    enum class MCObjectiveGroup : uint8_t
    {
        None,
        Secondary,
        Bonus
    };

    /// <summary>An objective's row (or the tonnage bonus's): its mark, name and RP, hidden until counted.</summary>
    struct MCObjectiveRow
    {
        std::string Name;
        std::string Points;
        /// <summary>The mark: done (a tick), failed (a cross), or neither (still open as the mission ended).</summary>
        std::string State;
        /// <summary>The heading over it, if it starts a group ("Secondary", "Bonus").</summary>
        std::string Head;
        bool Shown = false;
        /// <summary>The same as the game has them, for CLASSIC's words.</summary>
        MCObjectiveState Reached = MCObjectiveState::Open;
        MCObjectiveGroup Group = MCObjectiveGroup::None;
        int32_t Worth = 0;
    };

    /// <summary>What the mission salvaged for the campaign: a 'Mech, or a part from what was salvaged.</summary>
    struct MCSalvageRow
    {
        /// <summary>Over a co-op player's first: whose this and the rows under it are (empty for the rest).</summary>
        std::string Head;
        /// <summary>Its picture as a decorator (none: no picture).</summary>
        std::string Picture;
        std::string Name;
        std::string Note;
        /// <summary>A 'Mech, not a part.</summary>
        bool Mech = false;
    };

    /// <summary>A pilot's skill: its number, its gain, the meter filled to the old value and the gain beside it.</summary>
    struct MCSkill
    {
        std::string Name;
        std::string Value;
        std::string Gain;
        float Fill = 0.0f;
        float Gained = 0.0f;
        /// <summary>The skill before the mission and now.</summary>
        int32_t Was = 0;
        int32_t Now = 0;
    };

    enum class MCPilotState : uint8_t
    {
        Active,
        Wounded,
        Killed
    };

    /// <summary>
    /// A pilot's card: the pilot and the 'Mech as the battle left them (a mission's the player's pilots; a match's a
    /// side's, their skills as they stand: a match changes none).
    /// </summary>
    struct MCPilotCard
    {
        /// <summary>The 'Mech's outline in its damage's colours, and the face, as decorators.</summary>
        std::string Outline;
        std::string Face;
        /// <summary>The 'Mech's condition as the battle's bar had it: a percentage, and its shade.</summary>
        int Condition = 0;
        std::string Shade;
        /// <summary>The pilot's health, in pips.</summary>
        int Health = 0;
        /// <summary>The 'Mech disabled or destroyed.</summary>
        bool Lost = false;
        /// <summary>The pilot's callsign, or a vehicle's name; in a match, its commander's colour class.</summary>
        std::string Name;
        std::string NameColour;
        /// <summary>A vehicle's card: its name in its own case.</summary>
        bool Vehicle = false;
        /// <summary>"Active", "Wounded" or "Killed", and its colour class.</summary>
        std::string Status;
        std::string StatusColour;
        std::string Kills;
        std::string Rank;
        bool Promoted = false;
        bool Gone = false;
        bool Shown = false;
        std::vector<MCSkill> Skills;
        /// <summary>The same as the game has them, for CLASSIC's card: the pictures' sources, the condition (0 to 1).</summary>
        std::string OutlineSource;
        std::string FaceSource;
        float Effect = 0.0f;
        float Wounds = 0.0f;
        MCPilotState State = MCPilotState::Active;
        /// <summary>The lance its unit is in on the battle's bar; none for a unit not on it (another player's).</summary>
        std::optional<int32_t> Lance;
        /// <summary>A match's: its commander's name.</summary>
        std::string Commander;
    };

    /// <summary>A match's best pilot: the card, whose it is, on which side ("Friendly"), and the kills.</summary>
    struct MCBestPilot
    {
        MCPilotCard Card;
        std::string Commander;
        std::string Side;
        int32_t Kills = 0;
    };

    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): one of the match's other players in the line of choices under the title:
    /// its name in its colour, and its choice once made (*Rematch*, *Done*).
    /// </summary>
    struct MCChoiceRow
    {
        std::string Name;
        std::string Colour;
        std::string Word;
        /// <summary>The word's class: REMATCH's in cream.</summary>
        std::string WordClass;
        bool Rematch = false;
    };

    /// <summary>A match's commander by kills.</summary>
    struct MCPlaceRow
    {
        std::string At;
        std::string Name;
        std::string Colour;
        std::string Side;
        std::string Kills;
    };

    /// <summary>
    /// The pilots' twelve boxes' cards, a page at a time: single player's one page, every pilot who dropped. A match's
    /// (the user's, 4 Dec: "I thought we had the mech cards on the mission end screen like they did in 1998"; "shouldn't
    /// it be us/them"), as 1998's switch between FRIENDLY UNIT STATISTICS and ENEMY UNIT STATISTICS: a side's pilots by
    /// kills, named by its side, the player's first; port fix: a side of more than twelve (two players' drops) a page
    /// for each twelve, named by its pilots' places ("Friendly 13-24"), where 1998's drew them past its boxes.
    /// </summary>
    struct MCPilotPage
    {
        std::string Name;
        /// <summary>A side's page past its first: its pilots' places alone ("13-24"), for tabs with no room for more.</summary>
        std::string Places{};
        std::vector<MCPilotCard> Cards;
    };

    MCResultsScreen();
    ~MCResultsScreen() override;

    /// <summary>
    /// The mission's <paramref name="results"/>, gathered as its battle ended (MCMission::EndBattle), filled in, the count
    /// started.
    /// </summary>
    void SetUp(MCMissionResults results);

    /// <summary>Escape (and Enter or Space while it counts): the rest of the count shown at once, silently.</summary>
    void Skip();
    /// <summary>
    /// Enter or Space while the results count: the rest shown (<see cref="Skip"/>), not the button with the focus
    /// pressed, so that a key meant to hurry the count doesn't leave results nobody has read. Counted, they press it.
    /// </summary>
    bool OnKey(int key, int modifiers) override;

    /// <summary>The way on (NEXT MISSION, REPLAY MISSION, DONE): out of the mission, unless a rematch is under way.</summary>
    void MoveOn();
    /// <summary>REMATCH: it goes, and the rematch begins (network/MCRoomEnd.h).</summary>
    void Rematch();
    /// <summary>RETRY (a loss's, beside REPLAY MISSION): the same mission again with the same drop (MCMission::Retry).</summary>
    void Retry() const;

    /// <summary>Whether every step of the count is shown (a match's: at once).</summary>
    bool Finished() const;

    /// <summary>What shows (the tests read it).</summary>
    const std::string& Eyebrow() const { return _Eyebrow; }
    const std::string& Title() const { return _Title; }
    const std::string& Earned() const { return _Earned; }
    const std::string& MoveOnWord() const { return _MoveOn; }
    bool RematchShown() const { return _RematchShown; }
    /// <summary>
    /// Port-only (co-op; the user's, 24 Dec): the way on with everyone (NEXT MISSION, REPLAY MISSION) is the results' main
    /// one while it's shown: at the right, blue in MODERN, what Enter does; DONE beside it. A match's REMATCH isn't.
    /// </summary>
    bool RematchLeads() const { return _RematchLeads; }
    /// <summary>
    /// REMATCH's word: a match's; Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"), a co-op
    /// mission's host's way on with everyone, to the campaign's next mission (NEXT MISSION) or the same again after a
    /// loss (REPLAY MISSION).
    /// </summary>
    const std::string& RematchWord() const { return _RematchWord; }
    /// <summary>Port-only (SPEC-rematch.md): this game's REMATCH pressed, its button left off.</summary>
    bool RematchChosen() const { return _RematchChosen; }
    /// <summary>
    /// Port-only (SPEC-rematch.md): the line of the others' choices as it shows ("ANN Rematch, BOB"), its end's
    /// sentence after " | "; empty while it's hidden.
    /// </summary>
    std::string ChoicesText() const;
    bool RetryShown() const { return _RetryShown; }
    const std::vector<MCFigure>& Figures() const { return _Figures; }
    /// <summary>
    /// The objectives' rows: a match's too (its team's, as release 12's results listed them), which CLASSIC alone draws.
    /// </summary>
    const std::vector<MCObjectiveRow>& Objectives() const { return _Objectives; }
    const std::vector<MCSalvageRow>& Salvage() const { return _Salvage; }
    /// <summary>The same salvage as 1998 listed it, wreck by wreck (CLASSIC's).</summary>
    const std::vector<MCSalvageLines::MCLine>& Wrecks() const { return _Wrecks; }
    /// <summary>The shown page's cards (<see cref="Pages"/>).</summary>
    const std::vector<MCPilotCard>& Pilots() const;
    const std::vector<MCPlaceRow>& Places() const { return _Places; }
    const std::vector<MCPilotPage>& Pages() const { return _Pages; }
    size_t PageShown() const { return static_cast<size_t>(_PageShown); }
    /// <summary>The boxes show page <paramref name="at"/> (<see cref="Pages"/>'s), as a match's switch does.</summary>
    void ShowPage(size_t at);
    const std::string& MatchTime() const { return _MatchTime; }
    /// <summary>What CLASSIC draws from besides: the mission lost, a match's boxes, the RP counted so far (none: not yet, or a mission that pays none).</summary>
    bool Lost() const { return _Lost; }
    bool MatchBoxes() const { return _MatchBoxes; }
    std::optional<int32_t> EarnedPoints() const { return _EarnedPoints; }
    bool SalvageShown() const { return _SalvageShown; }
    bool NoSalvage() const { return _NoSalvage; }
    bool ChoicesShown() const { return _ChoicesShown; }
    const std::vector<MCChoiceRow>& Choices() const { return _Choices; }
    const std::string& ChoicesSaid() const { return _ChoicesSaid; }
    MCOptionalRef<const MCBestPilot> Best() const;
    /// <summary>Release 12's skin over these results; none in MODERN.</summary>
    MCOptionalRef<MCResultsClassic> Classic() const;
    const MCMissionResults& Results() const { return _Results; }

    void OnFrame() override;
    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): REMATCH and the line of the others' choices as they stand (a match offering
    /// REMATCH for every player).
    /// </summary>
    /// <returns>Whether anything shown changed.</returns>
    bool ShowChoices();
    std::string StyleDocument() const override;
    /// <summary>Port-only: CLASSIC's salvage.</summary>
    std::optional<MCDrawnList> DrawnListAt(Rml::Vector2i point) override;
    bool ScrollDrawnList(int which, float pixels) override;
    void OnDestroy() override;

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    void OnStyleLeft() override;
    void OnStyleTaken(bool shown) override;
    MCOptionalRef<Rml::Element> FirstFocus(Rml::ElementDocument& document) override;

private:
    /// <summary>Single player's rows, and a match's.</summary>
    void FillSinglePlayer();
    void FillMatch();
    /// <summary>The salvage: a campaign's own, or co-op's under the name of each player who got any.</summary>
    void FillSalvage();
    void FillCoopSalvage();
    /// <summary>A match's side's pages: <paramref name="cards"/>, shown whole, twelve a page (<see cref="MCPilotPage"/>).</summary>
    void AddPages(const std::string& side, std::vector<MCPilotCard> cards);
    /// <summary>What the count has reached shown; whether anything changed.</summary>
    bool ShowCounted();
    /// <summary>
    /// The rows changed: the document told, the one way for both styles (MODERN's bindings all, CLASSIC's painted again
    /// and only the parts that differ told). Nothing on a frame without a change.
    /// </summary>
    void Tell();
    /// <summary>REMATCH's button shown or gone, and which way on is the main one then.</summary>
    void ShowRematch(bool shown);
    /// <summary>
    /// Port-only (CLASSIC, which lights no button until the arrows do): a press of Enter or Space does the main way on
    /// (<paramref name="press"/>), an arrow or Tab lights it; false with the keys on a button, which takes them itself.
    /// </summary>
    bool TakeMainWay(bool press);

    std::unique_ptr<MCRmlModel> _Model;
    std::unique_ptr<MCResultsClassic> _Classic;
    /// <summary>Port-only: CLASSIC's skin while the results show in MODERN, for the way back.</summary>
    std::unique_ptr<MCResultsClassic> _ParkedClassic;
    /// <summary>The end begun (<see cref="SetUp"/>): ended as the screen goes.</summary>
    bool _Begun = false;
    MCMissionResults _Results;
    MCResultsCount _Count;
    bool _Match = false;
    /// <summary>
    /// A match's boxes (its time, the commanders by kills, the best pilot, a side's pilots a page) rather than a
    /// campaign's (MCMissionEnd::CampaignResults: the objectives, the RP earned, the salvage and the pilots, counted up).
    /// </summary>
    bool _MatchBoxes = false;
    /// <summary>A co-op mission's: a campaign's boxes, the salvage under each player's name, and a match's ways on.</summary>
    bool _Coop = false;
    /// <summary>
    /// Whether the pilots' boxes have a switch over their pages: a match's sides, or (Port-only, the 0.8.6 trial's
    /// playtest) a co-op mission's players.
    /// </summary>
    bool _PagesSwitched = false;
    std::string _PagesHint;
    std::string _Eyebrow;
    std::string _Title;
    std::string _Earned;
    std::optional<int32_t> _EarnedPoints;
    bool _Lost = false;
    std::string _MoveOn;
    std::string _RematchWord;
    bool _RematchShown = false;
    bool _RematchLeads = false;
    /// <summary>Port-only (SPEC-rematch.md): this game chose REMATCH, its room not open yet: REMATCH shown off.</summary>
    bool _RematchChosen = false;
    /// <summary>Port-only (SPEC-rematch.md): the line of the others' choices, and what it says at its end.</summary>
    std::vector<MCChoiceRow> _Choices;
    std::string _ChoicesSaid;
    bool _ChoicesShown = false;
    /// <summary>Port-only (SPEC-rematch.md): the choices as last shown (MCRematch::Changes), and the line's end.</summary>
    std::optional<uint32_t> _ChoicesSeen;
    bool _OfferedSeen = false;
    bool _RetryShown = false;
    std::string _RetryWord;
    std::vector<MCFigure> _Figures;
    std::vector<MCObjectiveRow> _Objectives;
    /// <summary>Each objective row's place in the count (its step and index), as the 1998 screen lists them.</summary>
    std::vector<std::pair<MCResultsStep, int32_t>> _ObjectiveSteps;
    std::vector<MCSalvageRow> _Salvage;
    std::vector<MCSalvageLines::MCLine> _Wrecks;
    /// <summary>The salvage shown (with the debriefing, the count's last step), and the words for none.</summary>
    bool _SalvageShown = false;
    /// <summary>What was salvaged is known: a co-op guest's once its host has said (MCCoopSession::Spoils).</summary>
    bool _SalvageKnown = true;
    bool _NoSalvage = false;
    std::string _NoSalvageText;
    std::vector<MCPilotPage> _Pages;
    /// <summary>The page the boxes show (<see cref="Pages"/>'s; bound as a match's switch's choice).</summary>
    int _PageShown = 0;
    /// <summary>Bound to declare the cards' row type before the pages' (it stays empty).</summary>
    std::vector<MCPilotCard> _NoPilots;
    /// <summary>Bound to declare the skills' row type before the pilots' (it stays empty).</summary>
    std::vector<MCSkill> _NoSkills;
    std::vector<MCPlaceRow> _Places;
    std::string _MatchTime;
    /// <summary>A match's best pilot: the card's lines and pictures, the kills, and the side and commander.</summary>
    bool _Best = false;
    std::optional<MCBestPilot> _BestPilot;
    std::string _BestWho;
    std::string _BestWhat;
    std::string _BestTons;
    std::string _BestMech;
    std::string _BestFace;
    /// <summary>The unit cards' health pips at whole pixels.</summary>
    MCRmlPips _Pips;
    int _BestHealth = 0;
    std::string _BestKills;
    std::string _BestSide;
    std::string _BestCommander;
    std::string _BestColour;
    /// <summary>Port-only (Redux HD): DONE pressed, waiting for a co-op host's save with the win, until then at most.</summary>
    std::optional<double> _MoveOnBy;
    /// <summary>A launcher's match closes its results by itself (MCMissionEnd::TimesOut), from when they came up.</summary>
    std::optional<double> _ClosesAt;
};

namespace MCResultsMenu
{
    /// <summary>
    /// The mission's names the results show, read as its load starts while logistics is there (its briefing, a match's
    /// room): the eyebrow over the title. None for a mission started without logistics (a game segment).
    /// </summary>
    void BeforeMission();

    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): the pictures the results can show read and made as the mission's
    /// interface starts (MCMission::StartInterface, under the loading bar), kept until they close: they come up the
    /// frame the mission's end is decided, with no lead for a read. The pilots' faces and their 'Mechs' outlines'
    /// colours (the player's pilots in a campaign or solo mission, every pilot in a match: its list and its best
    /// pilot), and the objectives' marks.
    /// </summary>
    void ReadPicturesAhead();
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): the map of the briefing the results go on to (mission
    /// <paramref name="scenario"/>'s) read and made from their click (MCMission::WayBackAhead), kept until the next
    /// mission's interface starts: the campaign's BRIEFING shows it the frame logistics starts, with no lead for a
    /// read.
    /// </summary>
    void ReadMapAhead(std::string_view scenario);

    /// <summary>
    /// The results shown at the scenario's end (<see cref="MCResultsScreen::SetUp"/>). Port-only (stage 9): where they
    /// can't be read, the game stops (MCRmlFlow::Broken): there is no other screen to end the mission on.
    /// </summary>
    void Show(MCMissionResults results);

    /// <summary>Whether the remade results are up, and whether their count is done.</summary>
    bool Up();
    bool Finished();

    /// <summary>The results closed (the way out of the mission, the game's end).</summary>
    void Close();

    /// <summary>The screen while the menus have it.</summary>
    MCOptionalRef<MCResultsScreen> Screen();

    /// <summary>The words.</summary>
    inline constexpr std::string_view WonTitle = "Mission successful";
    inline constexpr std::string_view LostTitle = "Mission failed";
    inline constexpr std::string_view NextMissionWord = "Next mission";
    /// <summary>A lost mission's way back to its briefing: CHANGE FORCE beside RETRY SAME FORCE, else REPLAY MISSION.</summary>
    inline constexpr std::string_view ReplayMissionWord = "Replay mission";
    inline constexpr std::string_view ChangeForceWord = "Change force";
    inline constexpr std::string_view RetryWord = "Retry same force";
    inline constexpr std::string_view DoneWord = "Done";
    inline constexpr std::string_view RematchWord = "Rematch";
    /// <summary>A campaign mission's eyebrow (the won frame's: it names the mission), a solo mission's, a match's.</summary>
    inline constexpr std::string_view EyebrowFormat = "Operation {} · Mission {} · {}";
    inline constexpr std::string_view NamedFormat = "{} · {}";
    inline constexpr std::string_view PointsFormat = "{} RP";
    inline constexpr std::string_view TonsFormat = "{} tons";
    /// <summary>A part salvaged: how many.</summary>
    inline constexpr std::string_view SalvagedFormat = "{} salvaged";
    inline constexpr std::string_view SecondaryHead = "Secondary";
    inline constexpr std::string_view BonusHead = "Bonus";
    inline constexpr std::string_view ActiveWord = "Active";
    inline constexpr std::string_view WoundedWord = "Wounded";
    inline constexpr std::string_view KilledWord = "Killed";
    inline constexpr std::string_view TeamFormat = "Team {}";
    /// <summary>Port-only (Redux HD): the map's third side's line's units lost, where a team's line says its team.</summary>
    inline constexpr std::string_view LostFormat = "{} lost";
    inline constexpr std::string_view KillsFormat = "{} kills";
    inline constexpr std::string_view OneKill = "1 kill";
    /// <summary>The skills' names, in ResultsSkillOrder's order.</summary>
    inline constexpr std::array<std::string_view, 4> SkillNames = {"Gunnery", "Piloting", "Jumping", "Sensors"};
    /// <summary>The five numbers' names, in the count's order.</summary>
    inline constexpr std::array<std::string_view, 5> FigureNames = {"Enemy units destroyed", "Enemy 'Mechs destroyed",
                                                                    "Enemy pilots killed", "Your units lost",
                                                                    "Your 'Mechs lost"};
}
