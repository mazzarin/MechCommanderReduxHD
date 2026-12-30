#pragma once

// Port-only (SPEC-menus.md, stage 5): LOAD GAME and SAVE GAME remade, one RmlUi screen (ui/saves.rml) viewing the saves
// list (logistics/MCSaves) in either mode, and its window (ui/saves_dialog.rml) for DELETE's question, an overwrite's
// and the messages. LOAD GAME lists the campaigns with saves at its left (SPEC-menus.md, "LOAD GAME", 7 Dec), the
// chosen one's saves beside them; SAVE GAME the saves of the campaign played. The flow's "load" and "save" kinds (logistics/MCMenuScreens): opened from the main menu's LOAD GAME
// and SAVE GAME, LOAD going to where the save stands through the old briefing (MCLoadSaveMenu's LoadSavedGame), SAVE
// back to the campaign screen it was left from, BACK to the main menu.

#include "gui/MCScreenFlow.h"
#include "logistics/MCSaves.h"
#include "ui/MCRmlPictureSlot.h"
#include "ui/MCRmlScreen.h"

class MCRmlModel;

/// <summary>The saves dialog: a question with CANCEL and its answer, or a message with OK.</summary>
class MCSavesDialog final : public MCRmlScreen
{
public:
    MCSavesDialog();
    ~MCSavesDialog() override;

    /// <summary>What the window says and does.</summary>
    struct MCSay
    {
        std::string Question;
        std::string First;
        std::string Second;
        /// <summary>The answer's button ("Delete", "OK"); with <see cref="Asks"/>, CANCEL before it.</summary>
        std::string Answer;
        bool Asks = false;
        /// <summary>Run as the answer is pressed, the window hidden first.</summary>
        std::function<void()> Answered;
        /// <summary>A message's seconds before it closes itself, as if answered; 0 for none.</summary>
        double ClosesAfter = 0;
    };

    /// <summary>Shows the window saying <paramref name="say"/> over its screen.</summary>
    void Ask(MCSay say);

    /// <summary>What it says now (for the tests).</summary>
    const MCSay& Saying() const { return _Say; }

    /// <summary>The answer pressed: hidden, then its action.</summary>
    void Answer();

    void OnDestroy() override;
    /// <summary>Each frame while it shows: a message that closes itself closed once its time is up.</summary>
    void OnFrame() override;

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    /// <summary>A question (DELETE's, an overwrite's) on CANCEL, so a second Enter keeps the save; a message on its answer.</summary>
    MCOptionalRef<Rml::Element> FirstFocus(Rml::ElementDocument& document) override;

private:
    /// <summary>The hint line's keys: Enter's answer while it has the focus, and a question's Escape.</summary>
    void SetKeys();

    std::unique_ptr<MCRmlModel> _Model;
    MCSay _Say;
    double _ShownAt = 0;
    /// <summary>Whether Enter presses the answer now (the focus on it), as the hint line says.</summary>
    bool _EnterAnswers = false;
};

/// <summary>LOAD GAME and SAVE GAME.</summary>
class MCSavesScreen final : public MCRmlScreen
{
public:
    enum class MCMode : uint8_t
    {
        Load,
        Save,
    };

    /// <summary>A row of the list, as it shows.</summary>
    struct MCRow
    {
        std::string Mission;
        std::string When;
        std::string Points;
        std::string Date;
        /// <summary>Port-only (SPEC-campaigns.md): a removed fan campaign's save, dim, REMOVED in place of its facts.</summary>
        bool Removed = false;
    };

    /// <summary>
    /// Port-only (SPEC-mission-save.md): where it shows: the menus, or over a battle, from its pause: the saves of the
    /// campaign (or single mission) being played, SAVE the battle's, LOAD leaving it.
    /// </summary>
    enum class MCPlace : uint8_t
    {
        Menus,
        Battle,
    };

    /// <summary>
    /// Port-only (SPEC-menus.md, "LOAD GAME"): a campaign LOAD GAME lists at its left, one with saves: its slot, its
    /// package (none: the release's own) and its name as CAMPAIGNS gives it ("MechCommander", "X-Ray"); or, after them,
    /// the single missions, whose battles' saves are no campaign's.
    /// </summary>
    struct MCChoice
    {
        MCSaves::MCCampaign Campaign = MCSaves::MCCampaign::Original;
        std::optional<std::string> Package;
        std::string Name;
        bool Solos = false;
    };

    explicit MCSavesScreen(MCPlace place = MCPlace::Menus);
    ~MCSavesScreen() override;

    /// <summary>
    /// What the screen opens on: campaign <see cref="Campaign"/> of <see cref="Package"/>'s data (port-only,
    /// SPEC-campaigns.md: a fan campaign's; none, the release's own), or port-only (SPEC-mission-save.md) single mission
    /// <see cref="Solo"/> of it, by its file's name.
    /// </summary>
    struct MCOn
    {
        std::optional<MCSaves::MCCampaign> Campaign;
        std::optional<std::string> Package;
        std::optional<std::string> Solo;
    };

    /// <summary>
    /// The screen set for <paramref name="mode"/>, the saves read again: LOAD GAME on <paramref name="on"/>'s saves
    /// (naming nothing, or what has no saves, the newest save's) with the newest of them picked, SAVE GAME on its
    /// campaign's with none picked and the first free name typed.
    /// </summary>
    void SetUp(MCMode mode, const MCOn& on);

    /// <summary>
    /// Port-only (SPEC-mission-save.md): the screen over the battle under way set for <paramref name="mode"/>: SAVE GAME
    /// with the battle's name typed (MCSaves::BattleName), LOAD GAME with the newest save picked. The saves are looked
    /// at again off the game's thread, the list as it was until then.
    /// </summary>
    void SetUpInBattle(MCMode mode);
    /// <summary>The window made, read and laid out, hidden, so its first words wait for nothing.</summary>
    void ReadDialogAhead();
    /// <summary>As a mission's load starts, both documents read on the menus' readers.</summary>
    static void ReadFilesAhead();
    /// <summary>The window closed unanswered, as what the screen is over goes.</summary>
    void CloseOver();

    MCMode Mode() const { return _Mode; }

    /// <summary>The list's rows, the picked one's index (-1 for none) and the save's name it stands for.</summary>
    const std::vector<MCRow>& Rows() const { return _Rows; }
    int Picked() const { return _Picked; }
    /// <summary>The saves the rows show, by name, in the rows' order.</summary>
    const std::vector<std::string>& Saves() const { return _Names; }
    std::optional<std::string> PickedSave() const;
    /// <summary>Port-only: the package whose save the picked row is (none: the release's own, or none picked).</summary>
    std::optional<std::string> PickedPackage() const;

    /// <summary>The campaign shown (none: no saves to show), and its package's (none: the release's own).</summary>
    std::optional<MCSaves::MCCampaign> Campaign() const { return _Campaign; }
    const std::optional<std::string>& Package() const { return _Package; }

    /// <summary>
    /// Port-only: LOAD GAME's campaigns with saves, in CAMPAIGNS' order (none on SAVE GAME), and the one shown (-1 for
    /// none).
    /// </summary>
    const std::vector<MCChoice>& Choices() const { return _Choices; }
    int Chosen() const { return _Chosen; }

    /// <summary>Shows campaign <paramref name="choice"/>'s saves, its newest picked, as a click on it does.</summary>
    void Choose(int choice);

    /// <summary>The name SAVE GAME's box holds.</summary>
    const std::string& Name() const { return _Name; }

    /// <summary>The picked save's map (its picture's source; empty with none).</summary>
    const std::string& MapSource() const { return _Map.Wanted(); }

    /// <summary>The map drawn beside the list (its source): the picked save's once it's made, none while it's read.</summary>
    const std::string& MapShown() const { return _Map.Drawn(); }
    /// <summary>The force's place marked on it; none while it isn't (no battle's save, or its map not drawn yet).</summary>
    std::optional<MCMapPlace> ForceShown() const { return _ForceShown ? _Force : std::nullopt; }

    /// <summary>The screen's window (made on first use).</summary>
    MCGuiHandle<MCSavesDialog> Dialog() const { return _Dialog; }

    /// <summary>Picks row <paramref name="row"/> (-1 for none), as a click does.</summary>
    void Pick(int row);

    /// <summary>The buttons: LOAD or SAVE (the main one), DELETE.</summary>
    void PressMain();
    void PressDelete();

    bool OnKey(int key, int modifiers) override;
    void OnDestroy() override;
    /// <summary>A press of LOAD on <paramref name="name"/>, once it's known which mods it plays with (SPEC-mods.md).</summary>
    void LoadWith(const std::string& name, const std::optional<std::string>& package,
                  const std::shared_ptr<MCModsOpening>& opening);
    void OnFrame() override;

    /// <summary>Port-only (Redux HD): whether SAVE's write runs (its result shows once it's done).</summary>
    bool Writing() const { return _Writing.has_value(); }

    /// <summary>While SAVE's write runs, every key: none does anything until its result shows.</summary>
    bool TakesKeys() const override { return Writing(); }
    bool OnRawKey(const SDL_KeyboardEvent& key) override;

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    MCOptionalRef<Rml::Element> FirstFocus(Rml::ElementDocument& document) override;
    void OnHide() override;

private:
    /// <summary>The list filled again from the saves list, the save named <paramref name="keep"/> picked if listed.</summary>
    void Fill(std::optional<std::string> keep, const std::optional<std::string>& keepPackage);
    /// <summary>The picked save's facts (or SAVE GAME's "This save") and its map shown beside the list.</summary>
    void ShowPick();
    /// <summary>The force's mark put at its place on the map as drawn, or off.</summary>
    void PlaceForce();
    /// <summary>The count, the buttons and the keys set as the list and mode say.</summary>
    void SetControls();
    void Changed();
    /// <summary>The window, made on first use, saying <paramref name="say"/>.</summary>
    void Say(MCSavesDialog::MCSay say);
    void Load(const std::string& name, const std::optional<std::string>& package);
    void Save(const std::string& name);
    bool InBattle() const { return _Place == MCPlace::Battle; }
    /// <summary>LOAD over a battle: asked first, then the save's battle, or its campaign's briefing.</summary>
    void LeaveAndLoad(const std::string& name, const std::optional<std::string>& package);
    /// <summary>The saves of what the screen shows: the campaign's, every single mission's, or the one's being played.</summary>
    std::vector<std::reference_wrapper<const MCSaves::MCSave>> SavesShown() const;
    /// <summary>The save SAVE makes now, unwritten; none with nothing to save.</summary>
    std::optional<MCSaves::MCSave> ThisSave() const;
    /// <summary>Whether the screen shows <paramref name="choice"/>'s saves.</summary>
    bool Shows(const MCChoice& choice) const;
    /// <summary>The screen on <paramref name="choice"/>'s saves.</summary>
    void ShowChoice(const MCChoice& choice);
    /// <summary>A name for a new save: the battle's, or the first free one.</summary>
    std::string UnusedName() const;
    /// <summary>SAVE GAME's name for the row <paramref name="picked"/>: its own, to write over it; a new one for the game's own.</summary>
    std::string NameFor(const std::optional<std::string>& picked) const;
    /// <summary>The window, made the first time.</summary>
    MCSavesDialog& TheDialog();
    /// <summary>
    /// Port-only (SPEC-menus.md, "LOAD GAME"): every campaign CAMPAIGNS lists, by its names (MCMainMenuModel::Campaigns),
    /// and LOAD GAME's campaigns with saves among them, in that order (a removed package's after them).
    /// </summary>
    void ReadChoices();
    /// <summary>LOAD GAME's campaigns with saves listed again from the saves, in <see cref="_Listed"/>'s order.</summary>
    void ListChoices();
    /// <summary>
    /// After a delete: whether the campaign shown went from the list with its last save (the one after it shown then,
    /// the one before for the last, and the keys' focus put back).
    /// </summary>
    bool Gone();
    /// <summary>A campaign's name as CAMPAIGNS gives it ("MechCommander"); a package it doesn't list, by the package's.</summary>
    std::string NameOf(MCSaves::MCCampaign campaign, const std::optional<std::string>& package) const;
    /// <summary>The chosen campaign <paramref name="step"/> on (Q, E), to the list's ends; the keys' focus after it.</summary>
    void StepChoice(int step);
    /// <summary>The keys' focus on the chosen campaign (<paramref name="campaigns"/>) or on the picked save (Left, Right).</summary>
    bool FocusList(bool campaigns);
    /// <summary>The chosen campaign's row (none without one).</summary>
    MCOptionalRef<Rml::Element> ChosenRow() const;
    /// <summary>SAVE's write of <paramref name="name"/> ended: the music on again, and how it went said.</summary>
    void ShowWritten(const std::string& name, MCSaves::MCWritten written);
    /// <summary>SAVE GAME's way out once saved: the campaign screen it was left from.</summary>
    static void BackToCampaign();

    std::unique_ptr<MCRmlModel> _Model;
    MCPlace _Place;
    MCMode _Mode = MCMode::Load;
    std::optional<MCSaves::MCCampaign> _Campaign;
    std::optional<std::string> _Package;
    /// <summary>Port-only (SPEC-mission-save.md): single missions' saves shown; those of one alone, over its battle.</summary>
    bool _Solos = false;
    std::optional<std::string> _SoloMission;
    /// <summary>The saves the rows show, by name and package, in the rows' order.</summary>
    std::vector<std::string> _Names;
    std::vector<std::optional<std::string>> _Packages;
    /// <summary>
    /// Port-only: every campaign CAMPAIGNS lists (<see cref="ReadChoices"/>), LOAD GAME's with saves and the one shown,
    /// and the picked save's removal said ("Exodus was removed.").
    /// </summary>
    std::vector<MCChoice> _Listed;
    std::vector<MCChoice> _Choices;
    int _Chosen = -1;
    std::string _PickRemoved;
    std::vector<MCRow> _Rows;
    int _Picked = -1;
    uint64_t _Revision = 0;
    std::string _Name;
    /// <summary>
    /// Port-only (Redux HD): the picked save's map beside the list, read on the menus' readers and drawn once made;
    /// dropped when the screen hides.
    /// </summary>
    MCRmlPictureSlot _Map{"map", "contain left top"};
    /// <summary>
    /// Port-only (SPEC-mission-save.md): a battle's save's force on that map (none: not marked), marked once the map is
    /// drawn, and the side of the map it was last placed on.
    /// </summary>
    std::optional<MCMapPlace> _Force;
    bool _ForceShown = false;
    float _ForceSide = 0.0f;
    MCGuiHandle<MCSavesDialog> _Dialog;
    /// <summary>
    /// Port-only (Redux HD): the save SAVE writes, while its disk's work runs off the game's thread
    /// (MCSaves::BeginWrite): the screen takes no press until its result shows.
    /// </summary>
    std::optional<std::string> _Writing;

    // The model's values.
    std::string _Eyebrow;
    std::string _Title;
    std::string _Count;
    std::string _Empty;
    std::string _Does;
    bool _Saving = false;
    bool _CanDelete = false;
    bool _CanMain = false;
    bool _PickShown = false;
    std::string _PickEyebrow;
    std::string _PickHeading;
    std::string _PickCampaign;
    std::string _PickOperation;
    std::string _PickMission;
    std::string _PickSaved;
    std::string _PickPoints;
    std::string _PickDate;
    /// <summary>Port-only (SPEC-mods.md): the mods the save was last played with, by name; empty without any.</summary>
    std::string _PickMods;
};

namespace MCSavesMenu
{
    /// <summary>The flow's kind for LOAD GAME (<paramref name="mode"/> Load, named "load") or SAVE GAME ("save").</summary>
    MCScreenFlow::MCScreenKind Kind(MCSavesScreen::MCMode mode);

    /// <summary>The screen, while the game's menus have it (made by the first kind's Prepare).</summary>
    MCOptionalRef<MCSavesScreen> Screen();

    /// <summary>
    /// Port-only (Redux HD): a screen's preparation <paramref name="pieces"/> for a screen that shows the saves (LOAD
    /// GAME, CAMPAIGNS): the saves looked at again off the game's thread from the change's start, and
    /// <paramref name="fill"/> (its piece named <paramref name="part"/>, a name that lasts: the frame log keeps it) once
    /// the document is read and the look is in; none when the screen can't be made.
    /// </summary>
    std::vector<MCScreenChange::MCPiece> FillAfterLook(std::vector<MCScreenChange::MCPiece> pieces,
                                                       std::string_view part, std::function<void()> fill);

    /// <summary>
    /// The same with another look: <paramref name="look"/>'s piece first (it begins the look), <paramref name="looked"/>'s
    /// after the document's read (it waits for the look), then <paramref name="fill"/>'s (SOLO MISSIONS': the single
    /// missions' look).
    /// </summary>
    std::vector<MCScreenChange::MCPiece> FillAfter(std::vector<MCScreenChange::MCPiece> pieces, std::string_view part,
                                                   std::function<void()> fill, MCScreenChange::MCPiece look,
                                                   MCScreenChange::MCPiece looked);

    /// <summary>
    /// Port-only (stage 7): LOAD GAME opened through the flow on <paramref name="campaign"/>'s saves (a campaign's LOAD
    /// in CAMPAIGNS), of <paramref name="package"/>'s data (none: the release's own); on the newest save's campaign
    /// without one, as the main menu's LOAD GAME opens.
    /// </summary>
    void OpenLoad(std::optional<MCSaves::MCCampaign> campaign, std::optional<std::string> package = std::nullopt);
    /// <summary>
    /// Port-only (SPEC-mission-save.md): LOAD GAME opened on the single missions' saves, the newest of mission
    /// <paramref name="solo"/> of <paramref name="package"/>'s picked (SOLO MISSIONS' LOAD).
    /// </summary>
    void OpenLoadSolo(std::string_view solo, const std::optional<std::string>& package);

    /// <summary>
    /// The words: "This save couldn't be loaded.", the save's, the name's, the disk's and the delete's refusals, the saved
    /// message, the questions.
    /// </summary>
    inline constexpr std::string_view RefusedText = "This save couldn't be loaded.";
    /// <summary>What a refused load says: its own sentence (MCSavedGameLoad::Why), else <see cref="RefusedText"/>.</summary>
    inline std::string RefusedLine(const std::string& why)
    {
        return why.empty() ? std::string(RefusedText) : why;
    }

    /// <summary>Why a save wasn't written, in its window and on the battlefield (QUICK SAVE's).</summary>
    std::string_view FailedText(MCSaves::MCWritten written);

    inline constexpr std::string_view DiskFullText = "Couldn't save: the disk is full.";
    inline constexpr std::string_view SaveFailedText = "Couldn't save the game.";
    inline constexpr std::string_view NameRefusedText = "That name can't be used.";
    inline constexpr std::string_view DeleteFailedText = "Couldn't delete the save.";
    inline constexpr std::string_view SavedText = "Game saved.";
    /// <summary>Port-only (SPEC-mission-save.md): the quick slot's row.</summary>
    inline constexpr std::string_view QuickText = "Quick save";
    /// <summary>Port-only (SPEC-mission-save.md): SAVE GAME's answer to a name the game gives its own saves.</summary>
    inline constexpr std::string_view GamesNameText = "The game keeps that name for its own saves.";
    inline constexpr std::string_view DeleteQuestion = "Delete this save?";
    inline constexpr std::string_view OverwriteQuestion = "Overwrite this saved game?";
    /// <summary>Port-only (SPEC-mission-save.md): LOAD's over a battle, and the single missions' name in LOAD GAME's list.</summary>
    inline constexpr std::string_view LeaveQuestion = "Leave this mission?";
    /// <summary>LOAD's answer to it.</summary>
    inline constexpr std::string_view LoadWord = "Load";

    /// <summary>What a save is, in a question about it: "Operation 2, Mission 3: Destroy enemy convoy."</summary>
    std::string WhatText(const MCSaves::MCSave& save);
    /// <summary>When it was saved, in a sentence: "Saved before the mission, today at 21:52."</summary>
    std::string WhenSentence(const MCSaves::MCSave& save);
    inline constexpr std::string_view SolosText = "Solo missions";
    /// <summary>"Game saved." closes itself after this long, as 1998's did.</summary>
    inline constexpr double SavedSeconds = 3.0;
}
