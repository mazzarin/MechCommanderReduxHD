// Port-only (Redux HD): File > Campaign in the map editor's window of the systems without MFC
// (MCEditor/window/CampaignBox.h), used unseen by a script as a map maker uses it. A campaign made in it from nothing and
// played is one of CampaignPlayTests.cpp's; its workings without the window are CampaignBoxTests.cpp's. Built as MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorCampaign.h"
#include "EditorWindowRun.h"

#include "../../MCEditor/DaoDatabase.h"

#include <string>
#include <string_view>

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

#endif
