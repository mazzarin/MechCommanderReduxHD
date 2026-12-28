#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "CampaignCheck.h"
#include "CampaignEdit.h"
#include "FindingTone.h"
#include "MapDocument.h"
#include "OwnScript.h"

// Port-only (Redux HD): the Campaign box without its window: the campaigns there are, the one open and its file, the
// missions there are to put in one, and what's to put right in it. What it asks and refuses, it says itself. Windows' box is
// CampaignDialog, the other systems' window/CampaignBox.h's. The checks are the map command's (CampaignCheck.h), by each
// mission's files as they are: no mission is opened, as the map open in the editor would be let go for it.

/// <summary>Something to put right in a campaign, or to know of it.</summary>
struct CampaignFinding
{
    /// <summary>Whether a distribution file has to wait for it.</summary>
    bool stops = false;
    /// <summary>A sentence or two, what to do first.</summary>
    CString text;
    /// <summary>The missions it's about.</summary>
    std::vector<std::string> missions;
};

class CampaignDocument
{
public:
    /// <summary>
    /// One in the folder <paramref name="maps"/> works in, which outlives it, with campaign <paramref name="open"/>, the one
    /// it had the last time; a new one without, or when that can't be opened any more.
    /// </summary>
    explicit CampaignDocument(MapDocument& maps, const std::string& open = {});

    /// <summary>A campaign there is: its files' name, and what the box calls it.</summary>
    struct Listing
    {
        std::string name;
        CString shown;
    };

    const std::vector<Listing>& campaigns() const { return _campaigns; }
    /// <summary>The place of the open one among them; none for one not saved yet.</summary>
    std::optional<size_t> openPlace() const;
    /// <summary>Its files' name; empty for one not saved yet.</summary>
    const std::string& name() const { return _name; }

    /// <summary>The campaign as it's edited. A change of its missions is to be followed by <see cref="check"/>.</summary>
    CampaignEdit& edit() { return _edit; }
    const CampaignEdit& edit() const { return _edit; }
    bool isChanged() const;
    /// <summary>Whether a save has something to write: a change, or what the file hasn't and the map command needs.</summary>
    bool isSaveNeeded() const { return _isIncomplete || isChanged(); }

    /// <summary>Asks whether to save the changes, if any.</summary>
    /// <returns>Whether the campaign may be let go: they're saved, or not wanted.</returns>
    bool mayGo();
    void startNew();
    /// <summary>
    /// Opens campaign <paramref name="name"/>, or says why not: a text with something the box would lose stays its map maker's
    /// to put right by hand.
    /// </summary>
    bool open(const std::string& name);
    /// <summary>
    /// Saves the campaign, or says why not; asks first when its file is another than it was opened or saved as. One that
    /// can't be read, or that another program writes meanwhile, stays as it is.
    /// </summary>
    bool save();

    /// <summary>The solo missions of the map maker's that aren't in the campaign, by their files' names.</summary>
    std::vector<std::string> missionsToAdd() const;
    /// <summary>What the list of them says when it's empty, or a search finds none of them.</summary>
    CString nothingToAddText() const;
    /// <summary>What a mission calls itself; empty for one that isn't there.</summary>
    CString titleOf(const std::string& mission) const;

    /// <summary>Looks at the campaign again, as it is now.</summary>
    void check();
    /// <summary>Reads the missions there are again, as after a build, and looks at the campaign.</summary>
    void readMissions();
    const std::vector<CampaignFinding>& findings() const { return _findings; }
    /// <summary>The place among the campaign's lines of the first mission a finding is about; none for one about none.</summary>
    std::optional<size_t> placeOf(const CampaignFinding& finding) const;
    /// <summary>
    /// The picked mission as the Open box lists it, for the editor to open; none for an operation, or a mission that isn't
    /// there.
    /// </summary>
    std::optional<MapListing> missionToOpen() const;
    /// <summary>Whether the picked mission is the map open in the editor.</summary>
    bool isPickedOpen() const;
    /// <summary>Whether <paramref name="mission"/> is the map open in the editor.</summary>
    bool isOpenMap(const std::string& mission) const;
    /// <summary>Whether nothing stops a distribution file.</summary>
    bool isReady() const;
    /// <summary>
    /// Gets the campaign ready for a distribution file, which is made from its files: saves it, or asks when its file is
    /// another than the campaign shown. When the open map is a mission of it, that one is built here if it needs it, and
    /// <paramref name="letMapGo"/> asks about its changes and writes what's left of its last save.
    /// </summary>
    /// <returns>Whether it is; what stopped it is told, or among the findings.</returns>
    bool prepareToWrite(const std::function<bool()>& letMapGo);
    /// <summary>The missions to build before one is written, in order.</summary>
    std::vector<std::string> missionsToBuild();

    /// <summary>
    /// A line of the campaign's list: the mission, its title and its drop weight, or the operation and its name.
    /// </summary>
    std::vector<CString> textsOf(const CampaignEdit::Line& line) const;
    /// <summary>The sign beside a line: the worst of what's found in its mission.</summary>
    FindingTone signOf(const CampaignEdit::Line& line) const;

private:
    /// <summary>A mission of the game's folder, as its files have it.</summary>
    struct Known
    {
        CampaignMission mission;
        /// <summary>What the Open box has of it; empty for one that isn't there.</summary>
        MapListing listing;
        CString title;
        /// <summary>Why it can't be built as it is: its text has mistakes, or it's a map without a mission.</summary>
        bool isUnfinished = false;
    };

    /// <summary>What's known of a mission, looked at when it's first asked for.</summary>
    const Known& known(const std::string& mission);
    Known read(const std::string& mission);
    /// <summary>
    /// Builds the open map if it needs it and is as its files are: what the map command builds, the editor opens again,
    /// without the steps to undo.
    /// </summary>
    /// <returns>False when the build failed, which was said.</returns>
    bool buildOpenMap();
    void readCampaigns();
    void setOpen(std::string name, std::string text, MCCampaignSource source);

    void findInText();
    void findInMissions(const std::vector<CampaignMission>& missions);
    void findTogether(const std::vector<CampaignMission>& missions);
    void find(bool stops, const std::string& text, std::vector<std::string> missions = {});

    MapDocument& _maps;
    std::vector<MapListing> _listed;
    std::map<std::string, Known> _known;
    UnitScripts _scripts;
    std::vector<Listing> _campaigns;
    /// <summary>What CAMPAIGNS calls the game's own campaigns.</summary>
    std::vector<std::string> _gamesTitles;

    CampaignEdit _edit;
    /// <summary>The campaign as its file has it, that file's name and its text; a new one's are empty.</summary>
    MCCampaignSource _saved;
    std::string _name;
    std::string _text;
    /// <summary>Whether the file, written by hand, leaves out something that a save writes.</summary>
    bool _isIncomplete = false;
    /// <summary>Why its files' name, given by hand, can't be a campaign's, a sentence; none when it can.</summary>
    std::optional<std::string> _whyMisnamed;
    std::vector<CampaignFinding> _findings;
};
