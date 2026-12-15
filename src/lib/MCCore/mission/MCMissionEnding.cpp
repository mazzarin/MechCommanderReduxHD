#include "stdafx.h"
#include "mission/MCMissionEnding.h"

namespace
{
    constexpr std::array<std::string_view, MCMissionEnding::Steps> StepNames = {"settle", "gather", "save",  "tell",
                                                                                "show",   "go",     "unload"};
    constexpr auto WayNames = std::to_array<std::string_view>(
        {"the next mission's briefing", "this mission's briefing", "this mission again at once", "solo missions",
         "the solo mission's briefing", "the campaign's end", "its room's way on", "nowhere"});
    static_assert(WayNames.size() == static_cast<size_t>(MCWayOn::Nowhere) + 1);

    std::function<void(MCEndStep step)>& Watch()
    {
        static std::function<void(MCEndStep step)> watch;
        return watch;
    }
}

auto MCMissionEnding::Start() -> void
{
    _Next = 0;
    _Way.reset();
}

auto MCMissionEnding::Take(MCEndStep step, std::string_view does) -> bool
{
    const auto at = static_cast<size_t>(step);
    const std::string_view name = StepNames[at];

    if (at < _Next)
    {
        SDL_Log("Mission end: %.*s asked for again (%.*s), done already", static_cast<int>(name.size()), name.data(),
                static_cast<int>(does.size()), does.data());
        return false;
    }

    for (; _Next < at; _Next++)
    {
        SDL_Log("Mission end: %zu %.*s: nothing", _Next + 1, static_cast<int>(StepNames[_Next].size()),
                StepNames[_Next].data());
    }

    _Next = at + 1;
    SDL_Log("Mission end: %zu %.*s: %.*s", _Next, static_cast<int>(name.size()), name.data(),
            static_cast<int>(does.size()), does.data());

    if (Watch())
    {
        Watch()(step);
    }

    return true;
}

auto MCMissionEnding::GoTo(MCWayOn way) -> bool
{
    if (!Take(MCEndStep::Go, NameOf(way)))
    {
        return false;
    }

    _Way = way;
    return true;
}

auto MCMissionEnding::SetWatch(std::function<void(MCEndStep step)> watch) -> void
{
    Watch() = std::move(watch);
}

auto MCMissionEnding::NameOf(MCEndStep step) -> std::string_view
{
    return StepNames[static_cast<size_t>(step)];
}

auto MCMissionEnding::NameOf(MCWayOn way) -> std::string_view
{
    return WayNames[static_cast<size_t>(way)];
}
