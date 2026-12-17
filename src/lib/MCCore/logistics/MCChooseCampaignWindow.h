#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): CHOOSE CAMPAIGN's window over the remade room
// (ui/choose_campaign.rml), in CHOOSE MAP's look and keys, drawing CHOOSE CAMPAIGN's model
// (logistics/MCChooseCampaignModel): 1998's campaigns at the left under MECHCOMMANDER GOLD, a row each (its name, its
// authors and missions); at the right the picked one's side: the briefing map of the mission its picked co-op campaign
// plays next, its name and authors, and CO-OP CAMPAIGN, its co-op campaigns this game holds (its players, where it
// stands and when it was saved), newest first, then a new one. CHOOSE (Enter, or a double click on a co-op campaign)
// hosts the one picked in the room; CANCEL (Escape) goes back. The arrows move the pick within a list, Left and Right
// between them.

#include "gui/MCGuiRef.h"
#include "logistics/MCChooseCampaignModel.h"
#include "logistics/MCChooserClassic.h"
#include "ui/MCRmlPictureSlot.h"
#include "ui/MCRmlScreen.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class MCRmlModel;

/// <summary>CHOOSE CAMPAIGN's window (<c>ui/choose_campaign.rml</c>).</summary>
class MCChooseCampaignWindow final : public MCRmlScreen
{
public:
    MCChooseCampaignWindow();
    ~MCChooseCampaignWindow() override;

    /// <summary>For the tests and the shots: what the window shows, as a player reads it.</summary>
    struct MCSeen
    {
        /// <summary>The campaigns, each as "MechCommander | FASA Interactive · 30 missions", and the one picked.</summary>
        std::vector<std::string> Campaigns;
        int PickedCampaign = -1;
        /// <summary>The picked campaign's name and authors.</summary>
        std::string Title;
        std::string Authors;
        /// <summary>Its co-op campaigns, each as "Fox, Ironside | Operation 2, Mission 3 · Today 21:52", and the one picked.</summary>
        std::vector<std::string> Rows;
        int PickedRow = -1;
        /// <summary>The picture wanted beside them: the briefing map's source ("map:mis0203"); empty for none.</summary>
        std::string Picture;
        bool CanChoose = false;
    };

    MCSeen Seen() const;

    /// <summary>
    /// Opens over the room, the campaigns and the co-op campaigns kept read again (CHOOSE CAMPAIGN's model),
    /// <paramref name="pick"/> picked (a co-op room's own campaign; none: MechCommander's first row).
    /// </summary>
    void OpenOver(const std::optional<MCCoopChoice>& pick);

    /// <summary>What CHOOSE does with the co-op campaign picked.</summary>
    std::function<void(const MCCoopChoice& choice)> Choosing;

    const MCChooseCampaignModel& Model() const { return _Choose; }

    /// <summary>What a player's presses do (and the tests'): a campaign picked, a co-op campaign picked, CHOOSE, CANCEL.</summary>
    void PickCampaign(int at);
    void PickRow(int at);
    void PressChoose();
    void PressCancel();

    /// <summary>For the tests: CLASSIC's skin, LOAD MAP's (none in MODERN).</summary>
    MCOptionalRef<const MCChooserClassic> Classic() const;

    std::string StyleDocument() const override;
    void OnFrame() override;
    void OnDestroy() override;

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    void OnStyleLeft() override;
    void OnStyleTaken(bool shown) override;
    void OnHide() override;
    bool OnKey(int key, int modifiers) override;
    /// <summary>Port-only: CLASSIC's list.</summary>
    std::optional<MCDrawnList> DrawnListAt(Rml::Vector2i point) override;
    bool ScrollDrawnList(int which, float pixels) override;
    /// <summary>Left and Right between the lists (before RmlUi, whose moves stay within a list that scrolls).</summary>
    bool OnTyped(const SDL_KeyboardEvent& key) override;

private:
    /// <summary>The model's lists and picks put in the document's, each change said; the picked row's picture wanted.</summary>
    void ShowModel();
    /// <summary>
    /// Port-only (CLASSIC): the skin's one list: each campaign, the picked one's co-op campaigns and a new one under it.
    /// </summary>
    void ListClassic();
    /// <summary>Port-only (CLASSIC): row <paramref name="row"/> of that list picked.</summary>
    void PickClassic(int row);
    /// <summary>
    /// The keys' focus put on the picked co-op campaign once its row is laid out (the rows come with the model's next
    /// update), its list scrolled to it, as CHOOSE MAP's: the arrows then move the pick.
    /// </summary>
    void FocusPicked();

    MCChooseCampaignModel _Choose;
    std::unique_ptr<MCRmlModel> _Model;
    /// <summary>Port-only (CLASSIC): LOAD MAP's skin.</summary>
    std::unique_ptr<MCChooserClassic> _Classic;
    /// <summary>CLASSIC's skin while MODERN shows (ui/MCMenusStyle.h): its list as it was scrolled.</summary>
    std::unique_ptr<MCChooserClassic> _ParkedClassic;
    /// <summary>What was picked as MODERN was left; none once its list shows again.</summary>
    std::optional<MCCoopChoice> _PickedLeft;
    /// <summary>The picked row's next mission's briefing map.</summary>
    MCRmlPictureSlot _Picture;
    /// <summary>The picked co-op campaign's row still waits for the keys' focus (the window just opened).</summary>
    bool _FocusPicked = false;

    // What the document binds.
    std::string _Group;
    std::vector<MCChooseCampaignEntry> _Campaigns;
    int _PickedCampaign = -1;
    std::string _Title;
    std::string _Authors;
    std::vector<MCCoopRow> _Rows;
    int _PickedRow = -1;
    /// <summary>Port-only (CLASSIC): the picked row's line's two parts: where it stands and when it was saved.</summary>
    std::string _PickPlace;
    std::string _PickSaved;
    bool _CanChoose = false;
};

/// <summary>
/// CHOOSE CAMPAIGN's window opened over the remade room, <paramref name="pick"/> picked, CHOOSE doing
/// <paramref name="choosing"/>. Where it can't be read, the game stops (MCRmlFlow::Broken), as CHOOSE MAP's.
/// </summary>
void ShowChooseCampaignWindow(const std::optional<MCCoopChoice>& pick,
                              std::function<void(const MCCoopChoice& choice)> choosing);

/// <summary>CHOOSE CAMPAIGN's window (none before it first opened).</summary>
MCGuiHandle<MCChooseCampaignWindow> ChooseCampaignWindow();

/// <summary>Whether CHOOSE CAMPAIGN's window shows.</summary>
bool ChooseCampaignWindowShown();
