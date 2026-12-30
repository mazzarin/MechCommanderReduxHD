#include "stdafx.h"

#include "logistics/MCModsAsk.h"

#include "gui/MCScreenChange.h"
#include "logistics/MCReportsNotice.h"
#include "mission/MCMission.h"
#include "ui/MCRmlDialog.h"

namespace
{
    constexpr std::string_view Place = "Mods";

    /// <summary>The mods named with their versions, where names alone would tell two sets apart by nothing.</summary>
    std::string WithVersions(const std::vector<std::string>& names, const std::vector<std::string>& versions)
    {
        std::vector<std::string> named = names;

        for (size_t mod = 0; mod < named.size() && mod < versions.size(); mod++)
        {
            named[mod] += versions[mod].empty() ? "" : " " + versions[mod];
        }

        return MCMods::NamesText(named);
    }

    std::string PointsText(int64_t points)
    {
        std::string text = std::to_string(points);

        for (size_t at = text.size(); at > 3; at -= 3)
        {
            text.insert(at - 3, ",");
        }

        return text;
    }
}

void MCModsAsk::BeforeLoad(const MCSaves::MCSave& save, bool continues,
                           std::function<void(const std::shared_ptr<MCModsOpening>&)> then, MCRmlFlow::MCOn over)
{
    MCMods& mods = MCMods::Game();

    // A fan campaign plays without mods, and a save made in a battle with its own alone (MCMissionSave).
    if (save.Package.has_value() || save.InMission.has_value() || (!save.Mods.has_value() && !mods.AnyOn()))
    {
        then(MCMods::Open());
        return;
    }

    std::expected<std::vector<uint8_t>, int32_t> bytes = MCSaves::ReadFile(save.Name, save.Package);

    // One that can't be read: its load says so.
    if (!bytes.has_value())
    {
        then(MCMods::Open());
        return;
    }

    const std::shared_ptr<const MCModSet> wanted = mods.Wanted();
    const std::string print = save.Mods.has_value() ? save.Mods->Print : std::string();
    const bool isSame = print == (wanted != nullptr ? wanted->Print : std::string());

    if (isSame || (continues && mods.Changed() <= save.Saved))
    {
        then(MCMods::Open(std::move(*bytes), false));
        return;
    }

    const auto held = std::make_shared<std::vector<uint8_t>>(std::move(*bytes));
    const auto open = [held, then = std::move(then)](bool listed) { then(MCMods::Open(std::move(*held), listed)); };
    const bool isAlike = wanted != nullptr && save.Mods.has_value() && wanted->Names == save.Mods->Names;
    const std::string on = wanted == nullptr ? std::string()
                           : isAlike         ? WithVersions(wanted->Names, wanted->Versions)
                                             : MCMods::NamesText(wanted->Names);
    const bool isOne = wanted != nullptr && wanted->Names.size() == 1;
    const std::string before = !save.Mods.has_value() ? std::string("no mods")
                               : isAlike              ? WithVersions(save.Mods->Names, save.Mods->Versions)
                                                      : MCMods::NamesText(save.Mods->Names);
    const std::string now =
        wanted == nullptr ? std::string("No mods are on now.") : std::format("{} {} on now.", on, isOne ? "is" : "are");
    MCRmlDialogs::Show({.Eyebrow = std::string(Place),
                        .Heading = "Which mods?",
                        .Text = std::format("This save was last played with {}.\n{}", before, now),
                        .Main = save.Mods.has_value() ? "Use the save's" : "Play without mods",
                        .Other = wanted == nullptr ? std::string("Play without mods")
                                 : isOne           ? std::format("Use {}", on)
                                                   : std::string("Use the ones on now"),
                        .OnMain = [open] { open(false); },
                        .OnOther = [open] { open(true); },
                        .GoesBack = true},
                       over);
}

void MCModsAsk::AfterClosing()
{
    if (!NoticeScreenFree() || MCScreenChange::Running())
    {
        return;
    }

    // The folder read first: a mod's name is its own once it is.
    MCMods::Game().Update();

    if (MCMods::Game().Looking())
    {
        return;
    }

    const std::vector<std::string> names = MCMods::Game().TakeClosedWith();

    if (names.empty())
    {
        return;
    }

    // Those it closed with: a campaign's own may not be the ones on in the list, which are left as they are.
    const bool isOn = std::ranges::any_of(MCMods::Game().Rows(), [&names](const MCMods::MCRow& mod)
                                          { return mod.On && std::ranges::contains(names, mod.Name()); });

    MCRmlDialogs::Show({.Eyebrow = std::string(Place),
                        .Heading = "The game closed while loading with mods on.",
                        .Text = std::format("On: {}.", MCMods::NamesText(names)),
                        .Main = isOn ? "Turn mods off" : "OK",
                        .Other = isOn ? "Try again" : "",
                        .OnMain = [names] { MCMods::Game().TurnOff(names); }});
}

void MCModsAsk::SayTakenOut(const std::shared_ptr<MCModsOpening>& opening)
{
    if (opening == nullptr || opening->TakenOut.empty())
    {
        return;
    }

    MCRmlDialogs::Show(
        {.Eyebrow = std::string(Place),
         .Heading = "Parts taken out",
         .Text = std::format("The mods on now don't have these: {}.\nYou got {} resource points for them.",
                             MCMods::NamesText(opening->TakenOut), PointsText(opening->PaidBack))});
}
