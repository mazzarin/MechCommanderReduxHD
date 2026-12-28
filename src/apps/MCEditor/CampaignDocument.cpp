#include "stdafx.h"
#include "CampaignDocument.h"
#include "CampaignFile.h"
#include "DialogTheme.h"
#include "EditorFiles.h"
#include "EditorText.h"
#include "MapDocument.h"
#include "MapDocumentFiles.h"
#include "MapName.h"
#include "MapPack.h"
#include "MissionTextFile.h"
#include "logistics/MCMapPackage.h"
#include "mission/MCMissionSource.h"
#include "platform/MCUtf8Path.h"
#include "resource.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <iterator>
#include <ranges>

namespace
{
    /// <summary>The most mistakes or comments of a file that a message lists: the first are enough to go on with.</summary>
    constexpr size_t LINES_SHOWN = 8;
    /// <summary>The missions a finding names: a campaign can have a hundred, and each has its sign in the list.</summary>
    constexpr size_t NAMES_SHOWN = 5;

    int say(const std::string& text, UINT style)
    {
        return showMessageBox(shownText(text), resourceText(IDS_MCEDITOR), style);
    }

    std::string quoted(const std::string& name)
    {
        return std::format("\"{}\"", name);
    }

    /// <summary>Names in a sentence: "patrol", "river" and "siege"; of many the first ones, and how many more.</summary>
    std::string quotedNames(const std::vector<std::string>& names)
    {
        // One more is as short to name as to count.
        const size_t shown = names.size() > NAMES_SHOWN + 1 ? NAMES_SHOWN : names.size();
        std::vector<std::string> all;
        std::ranges::transform(names | std::views::take(shown), std::back_inserter(all), quoted);

        if (shown < names.size())
        {
            all.push_back(std::format("{} more", names.size() - shown));
        }

        return MCMapPackage::NamesOf(all);
    }

    /// <summary>The name of a map's files in UTF-8, as a campaign has it.</summary>
    std::string missionNameOf(const CString& name)
    {
        // The system's own reading of a file's name: the code page's on Windows.
        return MCFileSystem::ToUtf8(std::filesystem::path(name.GetString()));
    }

    std::string fileOf(const std::string& name)
    {
        return name + CAMPAIGN_TEXT_SUFFIX;
    }

    std::string mistakesText(const std::vector<MCTextMistake>& mistakes)
    {
        std::string text;

        for (const MCTextMistake& mistake : mistakes | std::views::take(LINES_SHOWN))
        {
            text += std::format("\n\nLine {}: {}.", mistake.At.Line, mistake.What);
        }

        return text;
    }

    std::string commentsText(const std::vector<std::string>& comments)
    {
        std::string text;

        for (const std::string& comment : comments | std::views::take(LINES_SHOWN))
        {
            text += "\n\n" + comment;
        }

        return text;
    }

    /// <summary>What to do about a mission that the campaign can't have.</summary>
    std::string textOf(CampaignFault fault, const CampaignMission& mission)
    {
        const std::string name = quoted(mission.name);

        switch (fault)
        {
            case CampaignFault::Missing:
                return std::format("Remove {} from the campaign, or make a solo mission with this name. There is none.",
                                   name);
            case CampaignFault::NotOwn:
                return std::format("Open {}, save it with a new name, and use that mission. A campaign can have only "
                                   "your own missions.",
                                   name);
            case CampaignFault::MatchMap:
                return std::format("Remove {} from the campaign. It is a match map, and a campaign can have only solo "
                                   "missions.",
                                   name);
            case CampaignFault::Name:
                return std::format("Save {} with a different name. {}", name, *whyNotMissionName(mission.name));
            case CampaignFault::UnitScript:
                return std::format("Open {} and give its unit a different script. There is no script with the name {}.",
                                   name, quoted(*mission.lostScript));
            default:
                return {};
        }
    }
}

CampaignDocument::CampaignDocument(MapDocument& maps, const std::string& open)
    : _maps(maps), _gamesTitles(gamesCampaigns())
{
    readCampaigns();
    readMissions();

    if (std::optional<std::string> text = open.empty() ? std::nullopt : readCampaignText(open); text.has_value())
    {
        if (MCCampaignReading reading = MCReadCampaign(*text); reading.IsWhole)
        {
            setOpen(open, std::move(*text), std::move(reading.Campaign));
        }
    }
}

void CampaignDocument::readCampaigns()
{
    _campaigns.clear();
    std::vector<std::string> names = campaignNames();
    std::ranges::sort(names);

    for (std::string& name : names)
    {
        const std::string title = MCReadCampaign(readCampaignText(name).value_or(std::string())).Campaign.Name;
        const bool saysIt = title.empty() || MCMapPackage::Lowered(title) == MCMapPackage::Lowered(name);
        const std::string shown = title.empty() ? name : saysIt ? title : std::format("{} ({})", title, name);
        _campaigns.push_back({.name = std::move(name), .shown = shownText(shown)});
    }
}

std::optional<size_t> CampaignDocument::openPlace() const
{
    const auto open = std::ranges::find(_campaigns, _name, &Listing::name);
    return _name.empty() || open == _campaigns.end() ? std::nullopt
                                                     : std::optional(static_cast<size_t>(open - _campaigns.begin()));
}

bool CampaignDocument::isChanged() const
{
    return _edit.source() != CampaignEdit(_saved).source();
}

bool CampaignDocument::mayGo()
{
    if (!isChanged())
    {
        return true;
    }

    const std::string& title = _edit.source().Name;

    switch (say(title.empty() ? std::string("Save the new campaign?")
                              : std::format("Save the changes to the campaign {}?", quoted(title)),
                MB_YESNOCANCEL | MB_ICONWARNING))
    {
        case IDYES:
            return save();
        case IDNO:
            return true;
        default:
            return false;
    }
}

void CampaignDocument::setOpen(std::string name, std::string text, MCCampaignSource source)
{
    _name = std::move(name);
    // The map command reads a name in any capitals, and so does this.
    const std::string lowered = MCMapPackage::Lowered(_name);
    _whyMisnamed = lowered.empty() ? std::nullopt : whyNotCampaignFileName(lowered);

    if (!_whyMisnamed.has_value() && !lowered.empty() && isMapsName(lowered))
    {
        _whyMisnamed = "A map has this name.";
    }

    _text = std::move(text);
    _isIncomplete = !_text.empty() && MCCampaignText(source, _text) != _text;
    _edit = CampaignEdit(source);
    _saved = std::move(source);
    check();
}

void CampaignDocument::startNew()
{
    setOpen({}, {}, {});
}

bool CampaignDocument::open(const std::string& name)
{
    std::optional<std::string> text = readCampaignText(name);

    if (!text.has_value())
    {
        say(std::format("The editor cannot read {}.", fileOf(name)), MB_OK | MB_ICONERROR);
        return false;
    }

    MCCampaignReading reading = MCReadCampaign(*text);

    if (!reading.IsWhole)
    {
        say(std::format("Repair {} in a text editor first. The editor cannot show all of it, and a save would lose "
                        "the rest. It is in the folder Data\\Missions of the game.{}",
                        fileOf(name), mistakesText(reading.Mistakes)),
            MB_OK | MB_ICONERROR);
        return false;
    }

    setOpen(name, std::move(*text), std::move(reading.Campaign));
    return true;
}

bool CampaignDocument::save()
{
    const MCCampaignSource& source = _edit.source();

    if (source.Name.empty())
    {
        say("Type a name for the campaign first.", MB_OK | MB_ICONERROR);
        return false;
    }

    const bool isNew = _name.empty();
    const std::string name = isNew ? newCampaignName(source.Name) : _name;
    const std::optional<std::string> there = readCampaignText(name);

    if (isFileUnread(campaignPath(name)))
    {
        say(std::format("Move {} to a different folder first. The editor cannot read it, and a save would replace it.",
                        fileOf(name)),
            MB_OK | MB_ICONERROR);
        return false;
    }

    // One that's gone is written again without asking: nothing is lost by it.
    if (!isNew && there.has_value() && *there != _text &&
        say(std::format("{} was changed after you opened it. Do you want to replace it? The changes in the file will "
                        "be lost.",
                        fileOf(name)),
            MB_YESNO | MB_ICONWARNING) != IDYES)
    {
        return false;
    }

    std::string text = MCCampaignText(source, _text);

    if (const std::vector<std::string> lost = MCJsonText::LostComments(_text, text);
        !lost.empty() &&
        say(std::format("A save will remove these comments from {}. Do you want to save the campaign?{}", fileOf(name),
                        commentsText(lost)),
            MB_YESNO | MB_ICONWARNING) != IDYES)
    {
        return false;
    }

    // The questions take their time, and only the file that was there before them may go.
    if (readCampaignText(name) != there || isFileUnread(campaignPath(name)))
    {
        say(std::format("Save the campaign again. A different program changed {} during the save.", fileOf(name)),
            MB_OK | MB_ICONERROR);
        return false;
    }

    if (!writeCampaignText(name, text))
    {
        say(std::format("The editor cannot write {}.", fileOf(name)), MB_OK | MB_ICONERROR);
        return false;
    }

    _name = name;
    _text = std::move(text);
    _isIncomplete = false;
    _saved = source;
    readCampaigns();
    check();
    return true;
}

void CampaignDocument::readMissions()
{
    _listed = _maps.listMaps();
    _known.clear();
    _scripts = {};
    check();
}

std::vector<std::string> CampaignDocument::missionsToAdd() const
{
    std::vector<std::string> missions;

    for (const MapListing& listed : _listed)
    {
        const std::string name = missionNameOf(listed.name);

        // One named so that no package can have it can't be written with the rest: its finding says to name it again.
        if (listed.own && listed.match == false && !listed.isOnAnothers() && !_edit.has(name))
        {
            missions.push_back(name);
        }
    }

    std::ranges::sort(missions);
    return missions;
}

CString CampaignDocument::nothingToAddText() const
{
    if (!missionsToAdd().empty())
    {
        return resourceText(IDS_NO_MATCHES);
    }

    return MCCampaignMissions(_edit.source().Operations).empty() ? "Make a solo mission first. There is none."
                                                                 : "All your solo missions are in the campaign.";
}

const CampaignDocument::Known& CampaignDocument::known(const std::string& mission)
{
    const auto there = _known.find(mission);
    return there != _known.end() ? there->second : _known.emplace(mission, read(mission)).first->second;
}

CampaignDocument::Known CampaignDocument::read(const std::string& mission)
{
    Known known{.mission = {.name = mission}};
    // The map maker's own first, as the map command has it; one of the game's goes by its room file's name too.
    const auto isNamed = [&mission](const MapListing& map) { return mission == missionNameOf(map.name); };
    auto found = std::ranges::find_if(_listed, [&](const MapListing& map) { return map.own && isNamed(map); });

    if (found == _listed.end())
    {
        found = std::ranges::find_if(_listed, [&](const MapListing& map)
                                     { return isNamed(map) || MCMapPackage::Lowered(map.room) == mission; });
    }

    if (found == _listed.end())
    {
        return known;
    }

    CampaignMission& facts = known.mission;
    facts.isThere = true;
    facts.isOwn = found->own;
    facts.isMatch = found->match.value_or(false);
    known.listing = *found;
    known.title = found->title.c_str();

    if (!facts.isOwn || facts.isMatch)
    {
        return known;
    }

    facts.isBuilt = !whyMapNotBuilt(_maps.database, found->name).has_value();

    if (const auto fit = FileBytes(EditorDataPath() + "\\Data\\Terrain\\" + found->name + FIT_EXTENSION);
        fit.has_value())
    {
        facts.isOnCermak = isOnGTiles({reinterpret_cast<const char*>(fit->data()), fit->size()});
    }

    const std::optional<std::string> text = readMissionText(found->name);

    // One saved before missions had texts is as its files are; the map command looks at it when it's packed.
    if (!text.has_value())
    {
        known.isUnfinished = !found->match.has_value();
        return known;
    }

    const MCMissionReading reading = MCReadMission(*text);
    known.isUnfinished = !reading.Mistakes.empty();
    known.title = shownText(reading.Mission.Title);
    facts.hasOwnStart = hasOwnStart(reading.Mission.Force, reading.Mission.Shop);
    facts.dropWeight = reading.Mission.Teams.front().DropWeight;

    for (const MCMissionUnitSource& unit : reading.Mission.Units)
    {
        if (!unit.Script.empty() && !_scripts.has(unit.Script))
        {
            facts.lostScript = unit.Script;
            break;
        }
    }

    return known;
}

CString CampaignDocument::titleOf(const std::string& mission) const
{
    const auto there = _known.find(mission);
    return there != _known.end() ? there->second.title : CString();
}

void CampaignDocument::find(bool stops, const std::string& text, std::vector<std::string> missions)
{
    _findings.push_back({.stops = stops, .text = shownText(text), .missions = std::move(missions)});
}

void CampaignDocument::findInText()
{
    const MCCampaignSource& source = _edit.source();
    const auto findInLine = [this](std::string_view what, const std::string& text, size_t most)
    {
        if (const std::string mistake = MCCampaignLineMistake(text, most); !mistake.empty())
        {
            find(true, std::format("{} {}.", what, mistake));
        }
    };

    if (_whyMisnamed.has_value())
    {
        find(true, std::format("Give the file {} a different name. {}", fileOf(_name), *_whyMisnamed));
    }

    if (source.Name.empty())
    {
        find(true, "Type a name for the campaign.");
    }
    else if (isOneOfTitles(_gamesTitles, source.Name))
    {
        find(true, std::format("Give the campaign a different name. The game has a campaign with the name {}.",
                               quoted(source.Name)));
    }

    findInLine("The name of the campaign", source.Name, MCCampaignLimit::Name);
    findInLine("The summary", source.Summary, MCCampaignLimit::Summary);
    const size_t missions = MCCampaignMissions(source.Operations).size();

    if (missions == 0)
    {
        find(true, "Add a mission to the campaign.");
    }
    else if (missions > MCCampaignLimit::Missions)
    {
        find(true, std::format("Remove missions. The campaign has {}, and can have {}.", missions,
                               MCCampaignLimit::Missions));
    }

    for (size_t i = 0; i < source.Operations.size(); i++)
    {
        const MCCampaignOperation& operation = source.Operations[i];
        findInLine(std::format("The name of operation {}", i + 1), operation.Name, MCCampaignLimit::Name);

        if (operation.Missions.empty() && missions > 0)
        {
            find(true, std::format("Add a mission to operation {}, or remove the operation.", i + 1));
        }
    }
}

void CampaignDocument::findInMissions(const std::vector<CampaignMission>& missions)
{
    for (const CampaignMission& mission : missions)
    {
        const std::optional<CampaignFault> fault = campaignFault(mission);

        // A mission that isn't built is built when the distribution file is written.
        if (fault.has_value() && *fault != CampaignFault::NotBuilt)
        {
            find(true, textOf(*fault, mission), {mission.name});
        }
        else if (known(mission.name).isUnfinished)
        {
            find(true,
                 std::format(
                     "Open {} and correct the mistakes that the Problems list shows. The editor cannot build it.",
                     quoted(mission.name)),
                 {mission.name});
        }
    }
}

void CampaignDocument::findTogether(const std::vector<CampaignMission>& missions)
{
    const CampaignNotes notes = campaignNotes(_name, missions);

    if (!notes.unusedStarts.empty())
    {
        find(
            false,
            std::format("The player starts with the force and the shop of {}, the first mission. The game does not use "
                        "those of {}.",
                        quoted(missions.front().name), quotedNames(notes.unusedStarts)),
            notes.unusedStarts);
    }

    if (!notes.unweighed.empty())
    {
        find(false,
             std::format(
                 "Set the Drop Weight of {} in Mission > Settings. {} tons is too much: the game pays the player "
                 "for each ton that is not used.",
                 quotedNames(notes.unweighed), MCMissionTeam().DropWeight),
             notes.unweighed);
    }

    if (!notes.elsewhere.empty())
    {
        const bool isOne = notes.elsewhere.size() == 1;
        const bool isByPackage = notes.elsewhere.front() == missions.front().name;
        find(false,
             std::format("{} {} a different tile set from {}. The music and the road speeds of the campaign stay "
                         "the same in all its missions.",
                         quotedNames(notes.elsewhere), isOne ? "uses" : "use",
                         isByPackage ? "the first distribution file" : quoted(missions.front().name)),
             notes.elsewhere);
    }
}

void CampaignDocument::check()
{
    _findings.clear();
    std::vector<CampaignMission> missions;

    for (const std::string& mission : MCCampaignMissions(_edit.source().Operations))
    {
        missions.push_back(known(mission).mission);
    }

    for (const std::string& mission : missionsToAdd())
    {
        known(mission);
    }

    findInText();
    findInMissions(missions);
    findTogether(missions);
}

std::optional<size_t> CampaignDocument::placeOf(const CampaignFinding& finding) const
{
    const std::vector<CampaignEdit::Line> lines = _edit.lines();
    const auto line =
        std::ranges::find_if(lines, [&](const CampaignEdit::Line& one)
                             { return !finding.missions.empty() && _edit.missionAt(one) == finding.missions.front(); });
    return line != lines.end() ? std::optional(static_cast<size_t>(line - lines.begin())) : std::nullopt;
}

std::optional<MapListing> CampaignDocument::missionToOpen() const
{
    const std::optional<std::string> mission = _edit.missionAt(_edit.picked());
    const auto there = mission.has_value() ? _known.find(*mission) : _known.end();
    return there != _known.end() && there->second.mission.isThere ? std::optional(there->second.listing) : std::nullopt;
}

bool CampaignDocument::isPickedOpen() const
{
    const std::optional<std::string> mission = _edit.missionAt(_edit.picked());
    return mission.has_value() && isOpenMap(*mission);
}

bool CampaignDocument::isOpenMap(const std::string& mission) const
{
    return _maps.map != nullptr && MCMapPackage::Lowered(missionNameOf(_maps.missionName())) == mission;
}

bool CampaignDocument::isReady() const
{
    return std::ranges::none_of(_findings, &CampaignFinding::stops);
}

bool CampaignDocument::buildOpenMap()
{
    const CString name = _maps.missionName();
    const bool isAsItsFiles = !_maps.IsModified() && !_maps.areObjectsLost && _maps.missionText.mistakes.empty() &&
                              readMissionText(name) == _maps.missionText.text;

    if (!isAsItsFiles || !whyMapNotBuilt(_maps.database, name).has_value())
    {
        return true;
    }

    // It has a name: there's none to ask for.
    return _maps.saveChecked([] { return std::optional<CString>(); });
}

bool CampaignDocument::prepareToWrite(const std::function<bool()>& letMapGo)
{
    if (!isReady())
    {
        return false;
    }

    if (std::ranges::any_of(MCCampaignMissions(_edit.source().Operations),
                            [this](const std::string& mission) { return isOpenMap(mission); }))
    {
        if (!buildOpenMap() || !letMapGo())
        {
            return false;
        }

        // Its save may have changed what the campaign makes of it.
        readMissions();

        if (!isReady())
        {
            return false;
        }
    }

    // The package is made of the file: one that isn't what the box shows is asked about, as by any save.
    const bool isAsSaved = !isSaveNeeded() && !_name.empty() && readCampaignText(_name) == _text;
    return isAsSaved || save();
}

std::vector<std::string> CampaignDocument::missionsToBuild()
{
    std::vector<std::string> missions = MCCampaignMissions(_edit.source().Operations);
    std::erase_if(missions, [this](const std::string& mission) { return known(mission).mission.isBuilt; });
    return missions;
}

std::vector<CString> CampaignDocument::textsOf(const CampaignEdit::Line& line) const
{
    const std::optional<std::string> mission = _edit.missionAt(line);

    if (!mission.has_value())
    {
        return {std::format("Operation {}", line.operation + 1).c_str(),
                shownText(_edit.source().Operations[line.operation].Name), CString()};
    }

    const auto there = _known.find(*mission);
    const std::optional<int32_t> weight =
        there != _known.end() ? there->second.mission.dropWeight : std::optional<int32_t>();
    return {shownText(std::format("{}. {}", *line.mission + 1, *mission)), titleOf(*mission),
            weight.has_value() ? std::format("{}", *weight).c_str() : ""};
}

FindingTone CampaignDocument::signOf(const CampaignEdit::Line& line) const
{
    const std::optional<std::string> mission = _edit.missionAt(line);
    FindingTone sign = FindingTone::Plain;

    for (const CampaignFinding& finding : _findings)
    {
        if (!mission.has_value() || !std::ranges::contains(finding.missions, *mission))
        {
            continue;
        }

        if (finding.stops)
        {
            return FindingTone::Mistake;
        }

        sign = FindingTone::Warning;
    }

    return sign;
}
