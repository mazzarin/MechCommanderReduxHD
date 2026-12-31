#pragma once

// Port-only (SPEC-menus.md, "Main menu"; SPEC-campaigns.md, "What the player sees"; you, 5 Dec: "we're not bound by the
// existing window size"): CAMPAIGNS, a screen of its own (ui/campaigns.rml) in LOAD GAME's place over the painting: the
// campaigns in a list (MCMainMenuModel::Campaigns: the release's two, a fan package's later), each group named over its
// rows; the picked one's page beside it (its next mission's map, its name and authors, PLAYED and MISSIONS); its actions
// along the foot, each in its place: BACK at the left, the main action at the right (CONTINUE, or NEW CAMPAIGN for one not
// started), LOAD and NEW CAMPAIGN before it. The flow's "campaigns" kind (logistics/MCMenuScreens): opened from the main
// menu's CAMPAIGNS; its LOAD opens LOAD GAME on the campaign's saves, which goes back to it; BACK and Escape to the main
// menu. Port-only (SPEC-campaigns.md): a fan campaign's package got, downloaded or taken out from it: the main action
// GET, STOP, RESUME, RETRY or RESTART by where its package is, REMOVE beside its size (and on Delete), asking first.
// Port-only (the workspace's SPEC-coop.md, "Hosting"): a 1998 campaign's CO-OP before LOAD, the co-op HOST GAME over it.

#include "gui/MCScreenFlow.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCSavesMenu.h"
#include "ui/MCRmlPictureSlot.h"
#include "ui/MCRmlScreen.h"

class MCRmlModel;

/// <summary>CAMPAIGNS.</summary>
class MCCampaignsScreen final : public MCRmlScreen
{
public:
    /// <summary>A row of the list, as it shows: its group's name over it (its group's first), its name and line.</summary>
    struct MCRow
    {
        std::string Group;
        bool Heads = false;
        std::string Name;
        /// <summary>Its line: its credit (port-only: on its page alone in a narrow window), then the rest of it.</summary>
        std::string Credit;
        std::string Line;
    };

    MCCampaignsScreen();
    ~MCCampaignsScreen() override;

    /// <summary>
    /// The list filled again from the campaigns as the saves known tell them: on <paramref name="fresh"/>, the one it
    /// opens on picked (the latest save's), else the campaign picked kept picked (back from its LOAD GAME).
    /// </summary>
    void SetUp(bool fresh);

    /// <summary>The list's rows, the picked one's index (-1 for none), and the campaigns the rows show, in order.</summary>
    const std::vector<MCRow>& Rows() const { return _Rows; }
    int Picked() const { return _Picked; }
    const std::vector<MCMainMenuModel::MCCampaignEntry>& Campaigns() const { return _Campaigns; }

    /// <summary>Whether the picked campaign is started: CONTINUE its main action, LOAD and NEW CAMPAIGN before it.</summary>
    bool Started() const { return _Started; }
    /// <summary>
    /// The main action's word: "Continue", or "New campaign"; port-only (SPEC-campaigns.md), by the picked fan
    /// campaign's package: "Get", "Stop" (drawn plain, as UPDATE's), "Resume", "Retry", "Restart"; empty for none (its
    /// change goes in at the next start, or it's being taken out).
    /// </summary>
    const std::string& MainWord() const { return _MainWord; }

    /// <summary>Port-only: whether REMOVE shows beside the picked campaign's size (its package got, the updater's).</summary>
    bool Removable() const { return _Removable; }
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): whether CO-OP shows at the foot: the picked campaign is one
    /// of the release's two (a fan campaign shows none until it's been checked for co-op).
    /// </summary>
    bool Coop() const { return _Coop; }
    /// <summary>
    /// Port-only (Redux HD; SPEC-campaigns.md, "ALL"): whether TECH BASE shows on the page (the picked campaign got), and
    /// whether ALL is chosen on it: what NEW CAMPAIGN and CO-OP start the campaign with. It shows Preferences' choice each
    /// time the screen shows (GCampaignAllTech), which it never changes.
    /// </summary>
    bool TechShown() const { return _TechShown; }
    bool AllTech() const;
    /// <summary>Port-only: TECH BASE set to ALL with <paramref name="allTech"/>, as the player would.</summary>
    void SetAllTech(bool allTech);
    /// <summary>Port-only: the page's sentence (a download's, its error, or why it waits); empty for none.</summary>
    const std::string& PageSay() const { return _PageSay; }

    /// <summary>The picture its page wants (its source; empty with none), and the one drawn: none while it's read.</summary>
    const std::string& PictureSource() const { return _Picture.Wanted(); }
    const std::string& PictureShown() const { return _Picture.Drawn(); }

    /// <summary>Picks row <paramref name="row"/> (-1 for none), as a click does.</summary>
    void Pick(int row);

    /// <summary>
    /// The buttons: the main action (CONTINUE: the picked campaign's latest save played into its briefing; NEW
    /// CAMPAIGN), LOAD (LOAD GAME on its saves) and NEW CAMPAIGN (from its first mission).
    /// </summary>
    void PressMain();
    void PressLoad();
    void PressNew();
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): CO-OP: the co-op HOST GAME over the screen for the picked
    /// campaign (logistics/MCCoopHostWindow), its newest co-op campaign picked.
    /// </summary>
    void PressCoop();
    /// <summary>
    /// Port-only (SPEC-campaigns.md): REMOVE: asks first, naming the package ("Remove Darkest Hours?", "Its campaigns
    /// and solo missions will be removed. Your saves will remain.") and the campaigns of any over it that go with it
    /// (MCCampaignsMenu::RemoveText), then takes it out (MCMainMenuModel::RemovePackage), its campaigns together.
    /// </summary>
    void PressRemove();

    /// <summary>Port-only: REMOVE's question's window (made on first use).</summary>
    MCGuiHandle<MCSavesDialog> Dialog() const { return _Dialog; }

    /// <summary>Delete: REMOVE.</summary>
    bool OnKey(int key, int modifiers) override;
    void OnFrame() override;
    void OnDestroy() override;

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    void OnShow() override;
    void OnHide() override;
    /// <summary>The picked campaign's row, scrolled into the list's room.</summary>
    MCOptionalRef<Rml::Element> FirstFocus(Rml::ElementDocument& document) override;

private:
    /// <summary>The picked campaign's page, the buttons and the hint line's keys set as it says.</summary>
    void ShowPick();
    /// <summary>
    /// Port-only (the Astra review's a7-11): a download's bytes moved on: the packages' rows' lines and the page as the
    /// updater has them now, the list as it was.
    /// </summary>
    void ShowProgress();
    void Changed();
    /// <summary>The picked campaign; none without one.</summary>
    MCOptionalRef<const MCMainMenuModel::MCCampaignEntry> PickedCampaign() const;

    std::unique_ptr<MCRmlModel> _Model;
    std::vector<MCMainMenuModel::MCCampaignEntry> _Campaigns;
    /// <summary>The saves list's revision the list shows (MCSaves::Revision).</summary>
    uint64_t _Revision = 0;
    /// <summary>Port-only: the updater's the list shows (MCUpdater::Revision: a package's download moved on).</summary>
    uint64_t _UpdaterRevision = 0;
    /// <summary>
    /// Port-only (the Astra review's a7-11): the updater's the list was made at (MCUpdater::ListRevision: a package came
    /// or went, or its stage changed).
    /// </summary>
    uint64_t _ListRevision = 0;
    /// <summary>
    /// Port-only (the r16 review): a package came or went since the saves were last looked at: they're looked at again
    /// (off the game's thread) once no look runs, so a package got again shows its saves' CONTINUE and LOAD, and one
    /// removed stops counting them.
    /// </summary>
    bool _LookWanted = false;
    /// <summary>Port-only: REMOVE's question (LOAD GAME's window: its sheet is this screen's too).</summary>
    MCGuiHandle<MCSavesDialog> _Dialog;
    /// <summary>
    /// The picked campaign's picture over its page (you, 5 Dec: the briefing map of the mission CONTINUE plays, its first
    /// mission's when it isn't started; a package's own art later), read on the menus' readers, drawn once made.
    /// </summary>
    MCRmlPictureSlot _Picture;

    // The model's values.
    std::vector<MCRow> _Rows;
    int _Picked = -1;
    std::string _Count;
    bool _PageShown = false;
    std::string _PageName;
    std::string _PageAuthors;
    std::string _PagePlayed;
    std::string _PageMissions;
    /// <summary>Port-only (SPEC-campaigns.md): a fan campaign's package's size on its page ("79 MB"); empty for the release's.</summary>
    std::string _PageSize;
    /// <summary>Port-only (SPEC-mods.md): that the player's mods don't play in a fan campaign; empty with none on.</summary>
    std::string _PageMods;
    bool _Started = false;
    /// <summary>Port-only (the workspace's SPEC-coop.md, "Hosting"): CO-OP shown.</summary>
    bool _Coop = false;
    std::string _MainWord;
    /// <summary>Port-only: the main action drawn as the main one (STOP is plain), REMOVE shown.</summary>
    bool _MainIsMain = true;
    bool _Removable = false;
    bool _TechShown = false;
    /// <summary>Port-only: the page's sentence, an error's red, the download's meter's fill ("40%"; empty: none, which
    /// the rml makes 0%, as RmlUi still styles a hidden element), and a merge's summary.</summary>
    std::string _PageSay;
    bool _SayFailed = false;
    std::string _Meter;
    std::string _PageSummary;
};

namespace MCCampaignsMenu
{
    /// <summary>The flow's kind for CAMPAIGNS ("campaigns"), kept: each showing fills it again from the saves as they are.</summary>
    MCScreenFlow::MCScreenKind Kind();

    /// <summary>The screen, while the game's menus have it (made by the kind's Prepare).</summary>
    MCOptionalRef<MCCampaignsScreen> Screen();

    /// <summary>The main menu's CAMPAIGNS: the screen opened through the flow, on the latest save's campaign.</summary>
    void Open();

    /// <summary>The words: its place (the dialogs' over it) and the main action's.</summary>
    inline constexpr std::string_view Place = "Campaigns";
    inline constexpr std::string_view ContinueWord = "Continue";
    inline constexpr std::string_view NewCampaignWord = "New campaign";
    /// <summary>Port-only (SPEC-campaigns.md): a fan campaign's package's actions, and REMOVE's question.</summary>
    inline constexpr std::string_view GetWord = "Get";
    inline constexpr std::string_view StopWord = "Stop";
    inline constexpr std::string_view ResumeWord = "Resume";
    inline constexpr std::string_view RetryWord = "Retry";
    inline constexpr std::string_view RestartWord = "Restart";
    inline constexpr std::string_view RemoveWord = "Remove";
    inline constexpr std::string_view RemoveQuestionFormat = "Remove {}?";
    /// <summary>
    /// REMOVE's second line (you, 6 Dec: "say its campaigns and solo missions will be removed, and Lost Tech for
    /// Prometheus will also be removed. Your saves will remain."): what goes (a package's solo missions go with it; SOLO
    /// MISSIONS lists a copy another package has under that one), then that the saves remain. With packages over it
    /// (SPEC-campaigns.md's Over other packages), which go with it, naming their campaigns as CAMPAIGNS' rows do: "Its
    /// campaigns and solo missions will be removed, and LosTech: Prometheus and LosTech: DH Expansion will also be
    /// removed. Your saves will remain."
    /// </summary>
    inline constexpr std::string_view RemovedText = "Its campaigns and solo missions will be removed";
    inline constexpr std::string_view SavesRemainText = "Your saves will remain.";
    inline constexpr std::string_view RemovedFormat = "{}. {}";
    inline constexpr std::string_view OverRemovedFormat = "{}, and {} will also be removed. {}";

    /// <summary>
    /// REMOVE's second line for package <paramref name="id"/>, naming the campaigns of the packages over it that go
    /// with it (MCMainMenuModel::PackagesOver) as their rows do, a package the list gives no campaigns by its name; two
    /// or more in plain English ("A and B", "A, B and C").
    /// </summary>
    std::string RemoveText(const std::string& id);
}
