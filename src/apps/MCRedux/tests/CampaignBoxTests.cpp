// Port-only (Redux HD): the Campaign box without its window (MCEditor/CampaignDocument.h): what its buttons do to a
// campaign, what it says is to be put right, and its file, which the map command goes on with. The window is
// EditorCampaignBoxTests.cpp's. Built as MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorCampaign.h"

#include "../../MCEditor/CampaignDocument.h"
#include "../../MCEditor/CampaignEdit.h"
#include "../../MCEditor/CampaignFile.h"
#include "../../MCEditor/CampaignWrite.h"
#include "../../MCEditor/DaoDatabase.h"
#include "../../MCEditor/DropZoneSettingsEdit.h"
#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorMessage.h"
#include "../../MCEditor/EditorObject.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/UndoList.h"

#include "logistics/MCMapPackage.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
    using namespace MCEditorTestFiles;
    using namespace MCTestCampaign;
    using Way = CampaignEdit::Way;

    constexpr std::string_view Group = "mc_campaign_box_tests";
    /// <summary>A build and a package take seconds: this is for a machine with much else to do.</summary>
    constexpr std::chrono::minutes LongestWrite{2};
    constexpr std::chrono::milliseconds BetweenLooks{20};

    /// <summary>The campaign on a line, the picked one marked: "Border: patrol *river | : ridge".</summary>
    std::string Shown(const CampaignEdit& edit)
    {
        std::string text;

        for (const CampaignEdit::Line& line : edit.lines())
        {
            const std::string mark = line == edit.picked() ? "*" : "";
            const std::optional<std::string> mission = edit.missionAt(line);
            text += mission.has_value() ? std::format(" {}{}", mark, *mission)
                    : line.operation == 0
                        ? std::format("{}{}:", mark, edit.source().Operations[0].Name)
                        : std::format(" | {}{}:", mark, edit.source().Operations[line.operation].Name);
        }

        return text;
    }

    /// <summary>What is to be put right, a line each, "!" before what stops a distribution file.</summary>
    std::string Found(const CampaignDocument& campaign)
    {
        std::string text;

        for (const CampaignFinding& finding : campaign.findings())
        {
            text += std::format("{}{}\n", finding.stops ? "! " : "", finding.text.GetString());
        }

        return text;
    }

    bool Has(std::string_view text, std::string_view part)
    {
        return text.contains(part);
    }
}

TEST_CASE("Campaign box: missions are added, moved and removed, across its operations")
{
    CampaignEdit edit;
    CHECK_EQ(Shown(edit), "");
    CHECK(edit.isBlank());
    CHECK(!edit.canRemove());
    CHECK(!edit.canMove(Way::Up));
    CHECK(!edit.canMove(Way::Down));
    edit.add({"patrol", "river", "patrol", "ridge"});
    CHECK_EQ(Shown(edit), ": patrol river *ridge");
    // One that's added goes after the picked one.
    edit.pick(1);
    edit.add({"relief"});
    CHECK_EQ(Shown(edit), ": patrol *relief river ridge");

    // A new operation is the missions after the picked one, or none yet.
    edit.addOperation();
    CHECK_EQ(Shown(edit), ": patrol relief | *: river ridge");
    edit.setOperationName("Crossing");
    edit.pick(5);
    edit.addOperation();
    edit.add({"siege"});
    CHECK_EQ(Shown(edit), ": patrol relief | Crossing: river ridge | : *siege");

    // Up and Down go from an operation into the next one, and stop at the ends.
    edit.move(Way::Up);
    CHECK_EQ(Shown(edit), ": patrol relief | Crossing: river ridge *siege | :");
    edit.move(Way::Up);
    edit.move(Way::Up);
    edit.move(Way::Up);
    CHECK_EQ(Shown(edit), ": patrol relief *siege | Crossing: river ridge | :");
    edit.move(Way::Down);
    CHECK_EQ(Shown(edit), ": patrol relief | Crossing: *siege river ridge | :");
    edit.pick(1);
    CHECK(!edit.canMove(Way::Up) || edit.picked().mission.has_value());

    while (edit.canMove(Way::Up))
    {
        edit.move(Way::Up);
    }

    CHECK_EQ(Shown(edit), ": *patrol relief | Crossing: siege river ridge | :");

    while (edit.canMove(Way::Down))
    {
        edit.move(Way::Down);
    }

    CHECK_EQ(Shown(edit), ": relief | Crossing: siege river ridge | : *patrol");

    // An operation moves whole, with its name.
    edit.pick(2);
    edit.move(Way::Up);
    CHECK_EQ(Shown(edit), "*Crossing: siege river ridge | : relief | : patrol");
    CHECK(!edit.canMove(Way::Up));

    // Taken out, its missions join the one before it, or after the first.
    edit.remove();
    CHECK_EQ(Shown(edit), "*: siege river ridge relief | : patrol");
    edit.pick(5);
    edit.remove();
    CHECK_EQ(Shown(edit), "*: siege river ridge relief patrol");
    CHECK(!edit.canRemove());
    edit.pick(5);
    edit.remove();
    CHECK_EQ(Shown(edit), ": siege river ridge *relief");
    edit.pick(1);
    edit.remove();
    CHECK_EQ(Shown(edit), ": *river ridge relief");
    edit.remove();
    edit.remove();
    edit.remove();
    CHECK_EQ(Shown(edit), "");
    edit.add({"patrol"});
    CHECK_EQ(Shown(edit), ": *patrol");
}

TEST_CASE("Campaign box: what is typed is kept on one line, without the spaces around it")
{
    CampaignEdit edit;
    edit.setName("  Frontier Days ");
    edit.setSummary("Two days on the border,\r\nwith one company.\r\n");
    edit.setOperationName(" ");
    CHECK_EQ(edit.source().Name, "Frontier Days");
    CHECK_EQ(edit.source().Summary, "Two days on the border, with one company.");
    CHECK_EQ(edit.operationName(), "");
}

TEST_CASE("Campaign box: a campaign made in it is the map command's too, and one written by hand is the box's")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("campaign-box");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    MakeFrontier(game);
    std::filesystem::remove(CampaignText(game, "frontier"));
    REQUIRE_EQ(Run({"new", "yard"}).Code, Done);
    // A ground alone, without a mission's text, isn't a mission to add.
    REQUIRE_EQ(Run({"new", "waste", "--solo"}).Code, Done);
    std::filesystem::remove(game.TextPath("waste"));

    MapDocument maps;
    REQUIRE(maps.openMissions() != nullptr);
    CampaignDocument campaign(maps);
    CHECK(campaign.campaigns().empty());
    CHECK(!campaign.isChanged());
    CHECK(campaign.mayGo());
    CHECK_EQ(campaign.missionsToAdd(), (std::vector<std::string>{"patrol", "river"}));
    CHECK_EQ(std::string(campaign.titleOf("river").GetString()), "The River");
    CHECK_EQ(Found(campaign), "! Type a name for the campaign.\n! Add a mission to the campaign.\n");
    CHECK(!campaign.isReady());

    // Its file gets its name from the campaign's, so that comes first.
    CHECK(!campaign.save());
    CHECK_EQ(MCEditorTestGame::Said(), "Type a name for the campaign first.\n");
    campaign.edit().setName("River");
    campaign.edit().add({"patrol"});
    campaign.check();
    CHECK_EQ(Found(campaign), "");
    CHECK_EQ(campaign.missionsToAdd(), std::vector<std::string>{"river"});
    REQUIRE(campaign.save());
    // Not river, the map's, whose packages it would share its id with.
    CHECK_EQ(campaign.name(), "river2");
    CHECK_EQ(Bytes(CampaignText(game, "river2")), "{\n"
                                                  "  \"format\": 1,\n"
                                                  "  \"name\": \"River\",\n"
                                                  "  \"missions\": [\"patrol\"]\n"
                                                  "}\n");
    CHECK(!campaign.isChanged());
    REQUIRE_EQ(campaign.campaigns().size(), 1);
    CHECK_EQ(campaign.openPlace(), std::optional<size_t>(0));
    CHECK_EQ(std::string(campaign.campaigns()[0].shown.GetString()), "River (river2)");

    campaign.edit().addOperation();
    campaign.edit().setOperationName("Crossing");
    campaign.check();
    CHECK_EQ(Found(campaign), "! Add a mission to operation 2, or remove the operation.\n");
    campaign.edit().add({"river"});
    campaign.check();
    CHECK(campaign.isReady());
    CHECK_EQ(
        Found(campaign),
        "The player starts with the force and the shop of \"patrol\", the first mission. The game does not use those "
        "of \"river\".\n"
        "\"river\" uses a different tile set from \"patrol\". The music and the road speeds of the campaign stay the "
        "same in all its missions.\n");
    const std::vector<CampaignEdit::Line> lines = campaign.edit().lines();
    REQUIRE_EQ(lines.size(), 4);
    CHECK(campaign.signOf(lines[1]) == FindingTone::Plain);
    CHECK(campaign.signOf(lines[3]) == FindingTone::Warning);
    CHECK_EQ(std::string(campaign.textsOf(lines[2])[0].GetString()), "Operation 2");
    CHECK_EQ(std::string(campaign.textsOf(lines[2])[1].GetString()), "Crossing");
    CHECK_EQ(std::string(campaign.textsOf(lines[3])[0].GetString()), "1. river");
    CHECK_EQ(std::string(campaign.textsOf(lines[3])[1].GetString()), "The River");
    CHECK_EQ(std::string(campaign.textsOf(lines[3])[2].GetString()), "300");
    CHECK_EQ(campaign.missionsToBuild(), (std::vector<std::string>{"patrol", "river"}));
    CHECK_EQ(std::string(campaign.nothingToAddText().GetString()), "All your solo missions are in the campaign.");

    // A finding leads to its mission, and the picked mission is one to open; an operation isn't.
    CHECK_EQ(campaign.placeOf(campaign.findings()[0]), std::optional<size_t>(3));
    campaign.edit().pick(3);
    REQUIRE(campaign.missionToOpen().has_value());
    CHECK_EQ(std::string(campaign.missionToOpen()->name.GetString()), "river");
    CHECK(!campaign.isPickedOpen());
    campaign.edit().pick(2);
    CHECK(!campaign.missionToOpen().has_value());

    // Changes aren't let go without asking.
    answerNextEditorMessage(IDCANCEL);
    CHECK(!campaign.mayGo());
    CHECK_EQ(MCEditorTestGame::Said(), "Save the changes to the campaign \"River\"?\n");
    CHECK(campaign.isChanged());
    CHECK(campaign.mayGo());
    static_cast<void>(MCEditorTestGame::Said());
    CHECK(!campaign.isChanged());

    // A distribution file is made of what's saved, and asks nothing of a map while none is open.
    campaign.edit().setSummary("Along the river.");
    bool isAsked = false;
    const auto letMapGo = [&isAsked]
    {
        isAsked = true;
        return false;
    };

    CHECK(campaign.prepareToWrite(letMapGo));
    CHECK(!isAsked);
    CHECK(!campaign.isChanged());

    // The command goes on with it, and the box with what's written by hand, whose comments stay.
    const Ran built = Run({"campaign", "river2", "--build"});
    CHECK_EQ(built.Code, Done);
    CHECK(Has(built.Text, "River, 2 missions:\n  Operation 1\n    1 patrol\n  Operation 2, Crossing\n    1 river\n"));
    campaign.readMissions();
    CHECK(campaign.missionsToBuild().empty());
    constexpr std::string_view ByHand = R"({
  // Wren's, for the club.
  "format": 1,
  "name": "Frontier Days",
  "missions": [
    "patrol",  // short
    "rivr",
    "yard",
    "achilles"
  ]
}
)";
    WriteBytes(CampaignText(game, "frontier"), ByHand);
    REQUIRE(campaign.open("frontier"));
    CHECK_EQ(Found(campaign),
             "! Remove \"rivr\" from the campaign, or make a solo mission with this name. There is none.\n"
             "! Remove \"yard\" from the campaign. It is a match map, and a campaign can have only solo missions.\n"
             "! Open \"achilles\", save it with a new name, and use that mission. A campaign can have only your own "
             "missions.\n");
    CHECK(campaign.signOf(campaign.edit().lines()[2]) == FindingTone::Mistake);
    campaign.edit().pick(2);
    CHECK(!campaign.missionToOpen().has_value());

    // The box opens again on the campaign it had, but not on one that's gone.
    CHECK_EQ(CampaignDocument(maps, "frontier").name(), "frontier");
    CHECK_EQ(CampaignDocument(maps, "gone").name(), "");

    for (int32_t i = 0; i < 3; i++)
    {
        campaign.edit().pick(2);
        campaign.edit().remove();
    }

    campaign.edit().add({"river"});
    REQUIRE(campaign.save());
    const std::string kept = Bytes(CampaignText(game, "frontier"));
    CHECK(Has(kept, "  // Wren's, for the club.\n"));
    CHECK(Has(kept, "\"patrol\",  // short\n"));
    CHECK(!Has(kept, "yard"));
    CHECK_EQ(Run({"campaign", "frontier"}).Code, Done);
    CHECK_EQ(MCEditorTestGame::Said(), "");

    // A comment that would go with its mission is asked about first.
    campaign.edit().pick(1);
    campaign.edit().remove();
    answerNextEditorMessage(IDNO);
    CHECK(!campaign.save());
    CHECK_EQ(MCEditorTestGame::Said(), "A save will remove these comments from frontier.campaign.json. Do you want to "
                                       "save the campaign?\n\n// short\n");
    CHECK_EQ(Bytes(CampaignText(game, "frontier")), kept);
    CHECK(campaign.isChanged());
    CHECK(campaign.save());
    static_cast<void>(MCEditorTestGame::Said());
    CHECK(!Has(Bytes(CampaignText(game, "frontier")), "// short"));

    // A file named in capitals is the command's, and the box's.
    WriteBytes(CampaignText(game, "Nights"), R"({ "format": 1, "name": "Nights", "missions": ["patrol", "river"] })");
    CHECK_EQ(Run({"campaign", "Nights"}).Code, Done);
    REQUIRE(campaign.open("Nights"));
    CHECK(!Has(Found(campaign), "! "));
}

TEST_CASE(
    "Campaign box: a file written by hand is never written over unasked, and one it can't show whole stays closed")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("campaign-box-hand");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    MakeFrontier(game);
    MapDocument maps;
    REQUIRE(maps.openMissions() != nullptr);
    CampaignDocument campaign(maps);
    REQUIRE(campaign.open("frontier"));
    CHECK(campaign.mayGo());

    // Written by another program since.
    const std::string others = std::string(Frontier) + "// Another's.\n";
    WriteBytes(CampaignText(game, "frontier"), others);
    campaign.edit().setName("Frontier Nights");
    answerNextEditorMessage(IDNO);
    CHECK(!campaign.save());
    CHECK_EQ(MCEditorTestGame::Said(),
             "frontier.campaign.json was changed after you opened it. Do you want to replace it? "
             "The changes in the file will be lost.\n");
    CHECK_EQ(Bytes(CampaignText(game, "frontier")), others);
    CHECK(campaign.isChanged());
    CHECK(campaign.save());
    static_cast<void>(MCEditorTestGame::Said());
    CHECK(Has(Bytes(CampaignText(game, "frontier")), "\"name\": \"Frontier Nights\""));

    // One with a word the box doesn't know would lose it.
    WriteBytes(CampaignText(game, "odd"), "{\n\"format\": 1,\n\"name\": \"Odd\",\n\"music\": \"mine\",\n"
                                          "\"missions\": [\"patrol\"]\n}");
    CHECK(!campaign.open("odd"));
    const std::string said = MCEditorTestGame::Said();
    CHECK(said.starts_with("Repair odd.campaign.json in a text editor first."));
    CHECK(Has(said, "Line 4: \"music\" isn't known here"));
    CHECK_EQ(campaign.name(), "frontier");
    CHECK(!campaign.open("gone"));
    CHECK_EQ(MCEditorTestGame::Said(), "The editor cannot read gone.campaign.json.\n");

    // A file that can't be written leaves the campaign changed.
    campaign.edit().setName("Frontier");
    {
        const WithoutRights locked(game.DataFolder() / "Missions", std::filesystem::perms::owner_write);
        CHECK(!campaign.save());
    }

    CHECK_EQ(MCEditorTestGame::Said(), "The editor cannot write frontier.campaign.json.\n");
    CHECK(campaign.isChanged());

    // Names a campaign can't have, and one of the game's.
    campaign.startNew();
    campaign.edit().add({"patrol"});
    campaign.edit().setName("Desperate measures");
    campaign.check();
    CHECK_EQ(Found(campaign), "! Give the campaign a different name. The game has a campaign with the name "
                              "\"Desperate measures\".\n");
    campaign.edit().setName("The \"Frontier\"");
    campaign.check();
    CHECK_EQ(Found(campaign), "! The name of the campaign can't have a \" in it.\n");
    WriteBytes(CampaignText(game, "patrol"), Frontier);
    REQUIRE(campaign.open("patrol"));
    CHECK(Found(campaign).starts_with("! Give the file patrol.campaign.json a different name."));
    CHECK_EQ(newCampaignName("Frontier War: the 2nd!"), "frontier_war_the");
    CHECK_EQ(newCampaignName("Frontier"), "frontier2");
    CHECK_EQ(newCampaignName("***"), "mycampaign");
}

TEST_CASE("Campaign box: a file changed during a save, or one that can't be read, stays as it is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("campaign-box-file");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    MakeFrontier(game);
    MapDocument maps;
    REQUIRE(maps.openMissions() != nullptr);
    CampaignDocument campaign(maps);
    const std::filesystem::path file = CampaignText(game, "frontier");
    constexpr std::string_view Noted = R"({
  "format": 1,
  "name": "Frontier Days",
  "missions": [
    "patrol",
    "river"  // the ford
  ]
}
)";
    WriteBytes(file, Noted);
    REQUIRE(campaign.open("frontier"));

    // Another program writes it while the editor asks about the comment.
    campaign.edit().pick(2);
    campaign.edit().remove();
    atNextEditorMessage([&file] { WriteBytes(file, Frontier); });
    CHECK(!campaign.save());
    CHECK(MCEditorTestGame::Said().ends_with(
        "Save the campaign again. A different program changed frontier.campaign.json during the save.\n"));
    CHECK_EQ(Bytes(file), std::string(Frontier));
    CHECK(campaign.isChanged());

    // Nor is a package made of a file that isn't the campaign shown.
    WriteBytes(file, Noted);
    REQUIRE(campaign.open("frontier"));
    REQUIRE(!campaign.isSaveNeeded());
    WriteBytes(file, Frontier);
    answerNextEditorMessage(IDNO);
    CHECK(!campaign.prepareToWrite([] { return true; }));
    CHECK_EQ(MCEditorTestGame::Said(),
             "frontier.campaign.json was changed after you opened it. Do you want to replace it? "
             "The changes in the file will be lost.\n");
    CHECK_EQ(Bytes(file), std::string(Frontier));
    CHECK(campaign.prepareToWrite([] { return true; }));
    static_cast<void>(MCEditorTestGame::Said());
    CHECK_EQ(Bytes(file), std::string(Noted));

    // One that can't be read isn't one that's gone, and a read-only one isn't to be replaced.
    campaign.edit().setName("Frontier Nights");
    {
        const WithoutRights locked(file, std::filesystem::perms::owner_read);
        CHECK(!campaign.save());
    }

    CHECK_EQ(MCEditorTestGame::Said(), "Move frontier.campaign.json to a different folder first. The editor cannot "
                                       "read it, and a save would replace it.\n");
    {
        const WithoutRights locked(file, std::filesystem::perms::owner_write);
        CHECK(!campaign.save());
    }

    CHECK_EQ(MCEditorTestGame::Said(), "The editor cannot write frontier.campaign.json.\n");
    CHECK_EQ(Bytes(file), std::string(Noted));

    // What the map command needs and the file leaves out is there to save, though nothing was changed.
    WriteBytes(file, R"({ "name": "Frontier Days", "missions": ["patrol", "river"] })");
    REQUIRE(campaign.open("frontier"));
    CHECK(!campaign.isChanged());
    CHECK(campaign.mayGo());
    CHECK(campaign.isSaveNeeded());
    REQUIRE(campaign.save());
    CHECK(Has(Bytes(file), "\"format\": 1"));
    CHECK(!campaign.isSaveNeeded());
    CHECK_EQ(Run({"campaign", "frontier", "--build"}).Code, Done);
}

TEST_CASE("Campaign box: its files and its missions have no name of the game, the map command or Windows")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("campaign-box-names");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    MakeFrontier(game);
    MapDocument maps;
    REQUIRE(maps.openMissions() != nullptr);

    // The game's own files are "start" and any number.
    WriteBytes(CampaignText(game, "start"), Frontier);
    CHECK_EQ(newCampaignName("Start"), "start_2");
    CHECK_EQ(newCampaignName("Start1"), "start1_2");
    CHECK_EQ(newCampaignName("--Siege"), "siege");
    CHECK_EQ(newCampaignName("---"), "mycampaign");
    CHECK_EQ(newCampaignName("Aux"), "aux2");

    CampaignDocument campaign(maps);

    for (const auto& [name, why] :
         {std::pair{"--siege", "A name cannot start with --."}, std::pair{"aux", "Windows does not permit this name."}})
    {
        WriteBytes(CampaignText(game, name), Frontier);
        REQUIRE(campaign.open(name));
        CHECK(Found(campaign).starts_with(
            std::format("! Give the file {}.campaign.json a different name. {}\n", name, why)));
    }

    // Built, the first would have the launch file of patrol.
    CopyMission(game, "patrol", "campaignpatrol");
    CopyMission(game, "patrol", "aux");
    CopyMission(game, "patrol", "caf\xC3\xA9");
    WriteBytes(CampaignText(game, "copies"),
               "{ \"format\": 1, \"name\": \"Copies\", \"missions\": [\"campaignpatrol\", \"aux\"] }");
    campaign.readMissions();
    REQUIRE(campaign.open("copies"));
    CHECK(Found(campaign).starts_with(
        "! Save \"campaignpatrol\" with a different name. The name of a mission cannot start with \"campaign\".\n"
        "! Save \"aux\" with a different name. Windows does not permit this name.\n"));
    const Ran built = Run({"campaign", "copies", "--build"});
    CHECK_EQ(built.Code, HasMistakes);
    CHECK(Has(built.Text, "save campaignpatrol under another name first. The name of a mission cannot start with "
                          "\"campaign\"."));
    CHECK(!std::filesystem::exists(game.DataFolder() / "Missions" / "campaignpatrol.fit"));

    // A file's name has the letters of the system's, and the campaign's text is UTF-8.
    campaign.startNew();
    campaign.edit().setName("Coffee");
    REQUIRE(std::ranges::contains(campaign.missionsToAdd(), "caf\xC3\xA9"));
    campaign.edit().add({"caf\xC3\xA9"});
    campaign.check();
    CHECK_EQ(
        Found(campaign),
        "! Save \"caf\xE9\" with a different name. Use a short name with only the letters a to z, the numbers 0 to "
        "9, _ and -.\n");
    CHECK_EQ(std::string(campaign.textsOf(campaign.edit().lines()[1])[0].GetString()), "1. caf\xE9");
    CHECK(campaign.save());
}

TEST_CASE("Campaign box: what is said of many missions names a few of them")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("campaign-box-many");
    game.TakeMapArchive();
    MapDocument maps;
    REQUIRE(maps.openMissions() != nullptr);
    // Each with the 990 tons of a new mission.
    REQUIRE_EQ(Run({"new", "m1", "--solo"}).Code, Done);

    for (int32_t i = 2; i <= 8; i++)
    {
        CopyMission(game, "m1", std::format("m{}", i));
    }

    CampaignDocument campaign(maps);
    campaign.edit().setName("Many");
    campaign.edit().add({"m1", "m2", "m3", "m4", "m5", "m6"});
    campaign.check();
    CHECK(Has(Found(campaign), "\"m1\", \"m2\", \"m3\", \"m4\", \"m5\" and \"m6\""));
    campaign.edit().add({"m7", "m8"});
    campaign.check();
    CHECK(Has(Found(campaign), "\"m1\", \"m2\", \"m3\", \"m4\", \"m5\" and 3 more"));
    CHECK(!Has(Found(campaign), "\"m6\""));
    // Each has its sign in the list.
    CHECK(campaign.signOf(campaign.edit().lines().back()) == FindingTone::Warning);
}

TEST_CASE("Campaign box: a mission that only a room file has is opened by it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("campaign-box-room");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    game.TakeRoomFiles();
    // A second room on the ground of the first.
    const std::filesystem::path rooms = game.DataFolder() / "savegame";
    const std::filesystem::path first = std::filesystem::directory_iterator(rooms)->path();
    std::filesystem::copy_file(first, rooms / "harbor.mpk");
    MapDocument maps;
    REQUIRE(maps.openMissions() != nullptr);
    CampaignDocument campaign(maps);
    campaign.edit().add({"harbor"});
    campaign.check();
    const std::optional<MapListing> mission = campaign.missionToOpen();
    REQUIRE(mission.has_value());
    CHECK_EQ(mission->room, "harbor");
    CHECK(mission->isOnAnothers());
    CHECK(maps.openMission(mission->name, mission->match.value_or(false), mission->room));
}

TEST_CASE("Campaign box: the open mission is built for a distribution file with its steps to undo kept")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("campaign-box-undo");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    MakeFrontier(game);
    REQUIRE_EQ(Run({"campaign", "frontier", "--build"}).Code, Done);
    MapDocument maps;
    REQUIRE(maps.openMissions() != nullptr);
    REQUIRE(maps.openMission("river", false));
    REQUIRE(!maps.map->dropZones.empty());
    maps.map->dropZones.front()->selected = true;
    DropZoneSettingsEdit zone(*maps.map);
    zone.facing++;
    zone.accept();
    REQUIRE(undoList->canUndo());
    REQUIRE(maps.saveChecked([] { return std::optional<CString>(); }));
    std::filesystem::remove(game.DataFolder() / "Missions" / "river.abl");
    CampaignDocument campaign(maps, "frontier");
    CHECK_EQ(campaign.missionsToBuild(), std::vector<std::string>{"river"});
    CHECK(campaign.prepareToWrite([] { return true; }));
    CHECK(campaign.missionsToBuild().empty());
    CHECK(undoList->canUndo());
    CHECK_EQ(MCEditorTestGame::Said(), "");
}

TEST_CASE("Campaign box: a mission whose objects weren't all written is never built unseen")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("campaign-box-cut-short");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    MakeFrontier(game);
    REQUIRE_EQ(Run({"campaign", "frontier", "--build"}).Code, Done);
    // The start of one more record.
    const std::filesystem::path objects = game.TerrainFolder() / "patrol.obj";
    const std::string cut = Bytes(objects) + "cut";
    WriteBytes(objects, cut);
    constexpr std::string_view Why = "Open patrol in the map editor, look for missing objects, and save it. Its last "
                                     "save stopped before its end, so patrol.obj is not complete.";

    for (const std::vector<std::string>& build :
         {std::vector<std::string>{"build", "patrol"}, {"campaign", "frontier", "--build"}})
    {
        const Ran ran = Run(build);
        CHECK(ran.Code != Done);
        CHECK(Has(ran.Text, Why));
        CHECK_EQ(Bytes(objects), cut);
    }
}

TEST_CASE_ISOLATED("Campaign box: its distribution file is built and packed by the map command, a mission at a time")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    setMapCommandProgram(MCTest::Program());
    const MCEditorTestGame game("campaign-box-write");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    MakeFrontier(game);
    const MCScratchFolder sent(Group, "sent");
    const std::filesystem::path file = sent.Path() / "two days.mcgmap";

    const auto written = [](CampaignWrite& write)
    {
        const auto until = std::chrono::steady_clock::now() + LongestWrite;
        std::vector<std::string> steps;

        for (write.update(); !write.isDone() && std::chrono::steady_clock::now() < until; write.update())
        {
            if (const std::string step = write.stepText().GetString(); steps.empty() || steps.back() != step)
            {
                steps.push_back(step);
            }

            std::this_thread::sleep_for(BetweenLooks);
        }

        REQUIRE(write.isDone());
        return steps;
    };

    {
        CampaignWrite write("frontier", {"patrol", "river"}, {.author = "Wren", .version = "1"}, file);
        CHECK_EQ(written(write), (std::vector<std::string>{"Building patrol, 1 of 2", "Building river, 2 of 2",
                                                           "Writing two days.mcgmap"}));
        CHECK_EQ(std::string(write.why().GetString()), "");
        CHECK(write.isWritten());
    }

    const MCMapPackage::MCResult<MCMapPackage::MCPackage> read = MCMapPackage::Read(file);
    REQUIRE(read.has_value());
    CHECK(read->List.Facts.Kind == MCMapPackage::MCKind::Campaign);
    CHECK_EQ(read->List.Facts.Name, "Frontier Days");
    CHECK_EQ(read->List.Facts.Authors, std::vector<std::string>{"Wren"});

    // One that stops part way leaves the file there as it was, and says what to do.
    const std::string before = Bytes(file);
    WriteBytes(game.TextPath("river"), "{ \"format\": 1, \"kind\": \"solo\" }");
    {
        CampaignWrite write("frontier", {"river"}, {.author = "Wren", .version = "2"}, file);
        written(write);
        CHECK(!write.isWritten());
        CHECK_EQ(std::string(write.why().GetString()), "Open \"river\" and correct the mistakes that the Problems list "
                                                       "shows. The editor cannot build it.");
    }

    // The words of the command where it isn't for the mission's mistakes.
    WriteBytes(game.TextPath("river"), River);
    WriteBytes(game.TerrainFolder() / "river.obj", Bytes(game.TerrainFolder() / "river.obj") + "cut");
    {
        CampaignWrite write("frontier", {"river"}, {.author = "Wren", .version = "2"}, file);
        written(write);
        CHECK(!write.isWritten());
        CHECK(std::string_view(write.why().GetString()).starts_with("Open river in the map editor, look for missing"));
    }

    CHECK_EQ(Bytes(file), before);
    {
        CampaignWrite write("frontier", {"patrol", "patrol"}, {.author = "Wren", .version = "2"}, file);
        write.cancel();
        written(write);
        CHECK(!write.isWritten());
        CHECK_EQ(std::string(write.why().GetString()), "");
    }

    CHECK_EQ(Bytes(file), before);

    // One that never comes to its answer isn't the mission's fault: what it printed is shown.
    setMapCommandProgram("/bin/echo");
    {
        CampaignWrite write("frontier", {"river"}, {.author = "Wren", .version = "2"}, file);
        written(write);
        CHECK(!write.isWritten());
        CHECK(std::string_view(write.why().GetString())
                  .starts_with("Try again. The editor's map command stopped before it could build \"river\".\n\n--map "
                               "build river --json"));
    }

    // One that hangs is stopped a while after it's cancelled, or after the box is gone.
    const std::filesystem::path hangs = sent.Path() / "hangs";
    WriteBytes(hangs, "#!/bin/sh\nexec sleep 600\n");
    std::filesystem::permissions(hangs, std::filesystem::perms::owner_all);
    setMapCommandProgram(hangs);
    {
        constexpr std::chrono::milliseconds Wait{200};
        CampaignWrite write("frontier", {"river"}, {.author = "Wren", .version = "2"}, file, Wait);
        write.update();
        CHECK(!write.isDone());
        write.cancel();
        written(write);
        CHECK(!write.isWritten());
        CHECK_EQ(std::string(write.why().GetString()), "");
        const CampaignWrite left("frontier", {"river"}, {.author = "Wren", .version = "2"}, file, Wait);
    }

    setMapCommandProgram(MCTest::Program());
    CHECK_EQ(Bytes(file), before);
}

#endif
