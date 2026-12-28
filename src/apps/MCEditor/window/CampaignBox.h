#pragma once

#include "CampaignDocument.h"
#include "CampaignWrite.h"
#include "window/FileBoxes.h"
#include "window/FormBox.h"
#include "window/PickList.h"

// Port-only (Redux HD): File > Campaign on the systems without MFC, over CampaignDocument as CampaignDialog is Windows'.

/// <summary>The campaigns there are, to open one.</summary>
class CampaignListBox final : public FormBox
{
public:
    /// <summary>One of <paramref name="campaigns"/>, that at <paramref name="picked"/> picked first, if any.</summary>
    CampaignListBox(std::vector<CampaignDocument::Listing> campaigns, std::optional<size_t> picked);

    const char* file() const override { return "campaign-open.rml"; }
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override { return _list.key(key); }
    void accept() override;
    void update() override { _list.update(); }

    /// <summary>The files' name of the one chosen, once accepted.</summary>
    const std::string& chosen() const { return _campaigns[*_list.picked()].name; }

private:
    void fill() override;

    std::vector<CampaignDocument::Listing> _campaigns;
    std::optional<size_t> _picked;
    PickList _list;
};

/// <summary>A campaign's distribution file on its way: what it's doing, and how far it is.</summary>
class CampaignWriteBox final : public FormBox
{
public:
    /// <summary>As CampaignWrite has them.</summary>
    CampaignWriteBox(std::string name, std::vector<std::string> toBuild, MapPackAsked asked, std::filesystem::path to);

    const char* file() const override { return "campaign-write.rml"; }
    void act([[maybe_unused]] const UiAct& act) override {}
    /// <summary>There is nothing to press but Cancel, which waits for the step it's on.</summary>
    void accept() override {}
    void cancel() override;
    void update() override;
    bool keepsWindow() const override { return true; }

    /// <summary>Why the file isn't written, once done; empty when it is, or was cancelled.</summary>
    const CString& why() const { return _write.why(); }

private:
    void fill() override;

    CampaignWrite _write;
};

/// <summary>
/// File > Campaign: a campaign's name and summary, its missions in order under their operations, the solo missions to add,
/// what's to put right, and its distribution file.
/// </summary>
class CampaignBox final : public FormBox
{
public:
    /// <summary>
    /// The campaign <paramref name="open"/> of the game <paramref name="document"/> works in, or a new one. Its boxes are
    /// shown by <paramref name="run"/>, and a distribution file goes where <paramref name="askFile"/> says, from
    /// <paramref name="folder"/>.
    /// </summary>
    CampaignBox(WindowDocument& document, const std::string& open, BoxRunner run, DistributionBox::AskFile askFile,
                std::filesystem::path folder);

    const char* file() const override { return "campaign.rml"; }
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    /// <summary>Save, the box's first button.</summary>
    void accept() override;
    void cancel() override;
    void enter() override;
    void update() override;
    bool keepsWindow() const override { return _campaign.isChanged(); }

    /// <summary>The files' name of the campaign the box had open; empty for one never saved.</summary>
    const std::string& name() const { return _campaign.name(); }
    /// <summary>Once accepted, the mission to open in the editor; none when it's the one open.</summary>
    const std::optional<MapListing>& toOpen() const { return _toOpen; }
    /// <summary>The folder the last distribution file went to.</summary>
    const std::filesystem::path& folder() const { return _folder; }

private:
    void fill() override;
    /// <summary>Shows another campaign than before.</summary>
    void showCampaign();
    /// <summary>Lists the campaign's missions and those to add, and shows the picked one.</summary>
    void showMissions();
    /// <summary>Shows the name of the picked line's operation.</summary>
    void showPicked();
    /// <summary>Lists what's to put right, and enables what can be done.</summary>
    void showState();
    /// <summary>The missions changed: looks at them again, and shows them.</summary>
    void missionsChanged();
    /// <summary>Marks the finding at <paramref name="place"/>, and picks the mission it's about.</summary>
    void pickFinding(size_t place);

    void startNew();
    void open();
    void add();
    void remove();
    void openMission();
    void write();

    WindowDocument& _document;
    BoxRunner _run;
    DistributionBox::AskFile _askFile;
    std::filesystem::path _folder;
    CampaignDocument _campaign;
    /// <summary>The missions of the list to add from, as it shows them.</summary>
    std::vector<std::string> _others;
    std::optional<MapListing> _toOpen;
    PickList _lines;
    PickList _otherList;
    /// <summary>The findings as the box shows them, and the place of the one picked last among them.</summary>
    std::string _shownFindings;
    std::optional<size_t> _finding;
};
