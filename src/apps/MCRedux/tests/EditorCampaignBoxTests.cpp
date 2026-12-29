// Port-only (Redux HD): File > Campaign in the map editor's window of the systems without MFC
// (MCEditor/window/CampaignBox.h), used unseen by a script as a map maker uses it. A campaign made in it from nothing and
// played is one of CampaignPlayTests.cpp's; its workings without the window are CampaignBoxTests.cpp's. Built as MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorCampaign.h"
#include "EditorWindowRun.h"

#include "../../MCEditor/CampaignWrite.h"
#include "../../MCEditor/DaoDatabase.h"

#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace
{
    using namespace MCEditorTestFiles;
    using namespace MCEditorWindowRun;
    using namespace MCTestCampaign;

    /// <summary>A game with a campaign of two solo missions.</summary>
    struct TwoMissions
    {
        explicit TwoMissions(const char* name) : Game(name)
        {
            MCTestGame::OpenFastFiles();
            Game.TakeMapArchive();
            Game.TakeUnitArchive();
            MakeFrontier(Game);
        }

        MCEditorTestGame Game;
    };

    constexpr std::string_view OpenBox = "menu File > Campaign...\n";
}

/// <summary>Up, Down, Remove and New Operation in the window, and a finding that leads to its mission.</summary>
TEST_CASE("Editor campaign box: missions are moved and taken out, and go back to the list to add from")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const TwoMissions made("window-campaign-moves");
    static_cast<void>(SaidBy(
        made.Game, std::string(OpenBox) + "click #campaign-open\n"
                                          "expect text #campaigns Frontier Days (frontier)\n"
                                          "key Enter\n"
                                          "expect value #campaign-name Frontier Days\n"
                                          "expect value #campaign-operation-name Border\n"
                                          "expect class #campaign-up off\n"
                                          "expect class #campaign-open-mission off\n"
                                          // A finding's click picks the mission it's about, with its operation's name.
                                          "click #campaign-findings\n"
                                          "expect value #campaign-operation-name Crossing\n"
                                          "click #campaign-up\n"
                                          "expect value #campaign-operation-name Border\n"
                                          "expect text #campaign-findings Add a mission to operation 2, or remove "
                                          "the operation.\n"
                                          "expect class #campaign-write off\n"
                                          // Taken out, it's picked on the right: Add brings it back.
                                          "click line #campaign-lines 2. river\n"
                                          "key Del\n"
                                          "expect text #campaign-others river\n"
                                          "click line #campaign-lines 1. patrol\n"
                                          "click #campaign-remove\n"
                                          "expect text #campaign-others patrol\n"
                                          "click #campaign-add\n"
                                          "expect text #campaign-lines 1. patrol\n"));
}

/// <summary>
/// The first operation's name is erased once its missions are gone, which leaves a campaign of nothing, and the box as it
/// was before. Without a check of that, it stops the program.
/// </summary>
TEST_CASE_ISOLATED("Editor campaign box: the name of an operation without missions is erased")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const TwoMissions made("window-campaign-blank");
    CHECK_EQ(SaidBy(made.Game, std::string(OpenBox) + "click line #campaign-others patrol double\n"
                                                      "click #campaign-operation-name\n"
                                                      "type B\n"
                                                      "click line #campaign-lines 1. patrol\n"
                                                      "click #campaign-remove\n"
                                                      "expect text #campaign-lines Operation 1\n"
                                                      "click #campaign-operation-name\n"
                                                      "key Backspace\n"
                                                      "expect text #campaign-lines Select a mission on the right.\n"
                                                      "expect class #campaign-remove off\n"
                                                      "expect class #ok off\n"
                                                      "click #cancel\n"),
             "");
}

/// <summary>
/// The findings are gone through with the keys, each one leading to its mission. A search that finds the lines of before
/// shows its pick again, which Enter adds, and one that finds none says so.
/// </summary>
TEST_CASE("Editor campaign box: the findings and the search lead to their missions with the keys")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const TwoMissions made("window-campaign-keys");

    for (int32_t i = 0; i < 30; i++)
    {
        CopyMission(made.Game, "patrol", std::format("copy{}", i));
    }

    // A finding for each operation: neither mission is there.
    WriteBytes(CampaignText(made.Game, "frontier"), R"({ "format": 1, "name": "Lost",
"missions": [["east"], ["west"]], "operations": ["Border", "Crossing"] })");
    CHECK_EQ(SaidBy(made.Game, std::string(OpenBox) + "click #campaign-open\n"
                                                      "key Enter\n"
                                                      "click #campaign-search\n"
                                                      "key Tab\n"
                                                      "key Tab\n"
                                                      "key Down Arrow\n"
                                                      "key Down Arrow\n"
                                                      "expect value #campaign-operation-name Crossing\n"
                                                      "key Up Arrow\n"
                                                      "expect value #campaign-operation-name Border\n"
                                                      // The second of the two is in the middle, and a click gives the
                                                      // list the keys.
                                                      "click #campaign-findings\n"
                                                      "expect value #campaign-operation-name Crossing\n"
                                                      "key Up Arrow\n"
                                                      "expect value #campaign-operation-name Border\n"
                                                      "click #campaign-search\n"
                                                      "type cop\n"
                                                      "expect seen line #campaign-others copy0\n"
                                                      "wheel #campaign-others -40\n"
                                                      "wait seen line #campaign-others copy9\n"
                                                      "type y\n"
                                                      "expect seen line #campaign-others copy0\n"
                                                      "type zzz\n"
                                                      "expect text #campaign-others No matches\n"
                                                      "click #cancel\n"),
             "");
}

/// <summary>In a window lower than the box, its buttons stay in view and the rest of it scrolls.</summary>
TEST_CASE("Editor campaign box: its buttons are in view in a low window")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::pair<int32_t, int32_t> Low = {960, 500};
    const TwoMissions made("window-campaign-low");
    CHECK_EQ(SaidBy(made.Game,
                    std::string(OpenBox) + "expect seen #campaign-write\n"
                                           "expect seen #ok\n"
                                           "expect seen #cancel\n"
                                           "expect seen #campaign-name\n"
                                           // The keys bring what's below into view.
                                           "click #campaign-search\n"
                                           "key Tab\n"
                                           "key Tab\n"
                                           "expect seen #campaign-findings\n"
                                           "expect seen #cancel\n"
                                           "click #cancel\n",
                    {.size = Low}),
             "");
}

/// <summary>Cancel stops the building of a campaign's missions, and no distribution file is written.</summary>
TEST_CASE_ISOLATED("Editor campaign box: Cancel stops the writing of a distribution file")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    setMapCommandProgram(MCTest::Program());
    const TwoMissions made("window-campaign-cancel");
    static_cast<void>(SaidBy(made.Game, std::string(OpenBox) + "click #campaign-open\n"
                                                               "key Enter\n"
                                                               "click #campaign-write\n"
                                                               "click #distribution-author\n"
                                                               "type Wren\n"
                                                               "file frontier.mcgmap\n"
                                                               "click #ok\n"
                                                               "expect text #step Building patrol, 1 of 2\n"
                                                               "click #cancel\n"
                                                               "wait gone #step\n"
                                                               "expect value #distribution-author Wren\n"
                                                               "expect no-file frontier.mcgmap\n"
                                                               "click #cancel\n"
                                                               "click #cancel\n"));
}

/// <summary>Changes are asked about before they go: with Close, New, Open, and the window itself.</summary>
TEST_CASE("Editor campaign box: a campaign's changes are never let go unasked")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const TwoMissions made("window-campaign-asks");
    const std::string said = SaidBy(made.Game, std::string(OpenBox) + "click #campaign-open\n"
                                                                      "key Enter\n"
                                                                      "click #campaign-name\n"
                                                                      "type  Nights\n"
                                                                      "expect class #ok first\n"
                                                                      "answer cancel\n"
                                                                      "click #cancel\n"
                                                                      "answer cancel\n"
                                                                      "click #campaign-new\n"
                                                                      "expect value #campaign-name Nights\n"
                                                                      "answer no\n"
                                                                      "click #cancel\n");
    CHECK_EQ(Bytes(CampaignText(made.Game, "frontier")), std::string(Frontier));
    CHECK(said.contains("Save the changes to the campaign"));
}

/// <summary>
/// A mission is opened from the box, and the box has the same campaign when it's shown again. The open mission's changes are
/// asked about before the campaign is packed or another mission takes its place.
/// </summary>
TEST_CASE("Editor campaign box: a mission is opened from it, and the campaign is there again after")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const TwoMissions made("window-campaign-opens");
    const std::string said = SaidBy(made.Game, std::string(OpenBox) +
                                                   "click #campaign-open\n"
                                                   "key Enter\n"
                                                   "click line #campaign-lines 1. river double\n"
                                                   "expect title river\n" +
                                                   std::string(PlaceHangar) + std::string(OpenBox) +
                                                   "expect value #campaign-name Frontier Days\n"
                                                   "answer cancel\n"
                                                   "click #campaign-write\n"
                                                   "expect message Save changes to river?\n"
                                                   "click line #campaign-lines 1. patrol\n"
                                                   "answer cancel\n"
                                                   "click #campaign-open-mission\n"
                                                   "expect value #campaign-name Frontier Days\n"
                                                   "expect title river\n"
                                                   "answer no\n"
                                                   "click #campaign-open-mission\n"
                                                   "expect title patrol\n");
    CHECK_EQ(said, "message: Save changes to river?\n"
                   "message: Save changes to river?\n"
                   "message: Save changes to river?\n");
}

/// <summary>Where the map's question is cancelled, the box shows the campaign as the question before it left it: saved.</summary>
TEST_CASE("Editor campaign box: it shows the campaign saved when the open map's question is cancelled")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const TwoMissions made("window-campaign-stays");
    CHECK_EQ(SaidBy(made.Game, std::string(OpenBox) +
                                   "click #campaign-open\n"
                                   "key Enter\n"
                                   "click line #campaign-lines 1. river double\n"
                                   "expect title river\n" +
                                   std::string(PlaceHangar) + std::string(OpenBox) +
                                   "click #campaign-name\n"
                                   "type 2\n"
                                   "click line #campaign-lines 1. patrol\n"
                                   "answer yes\n"
                                   "answer cancel\n"
                                   "click #campaign-open-mission\n"
                                   "expect class #ok off\n"
                                   "answer no\n"
                                   "click #campaign-open-mission\n"
                                   "expect title patrol\n"),
             "message: Save the changes to the campaign \"Frontier Days2\"?\n"
             "message: Save changes to river?\n"
             "message: Save changes to river?\n");
}

#endif
