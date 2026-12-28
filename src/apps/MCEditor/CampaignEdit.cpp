#include "stdafx.h"
#include "CampaignEdit.h"

#include <algorithm>
#include <iterator>
#include <utility>

CampaignEdit::CampaignEdit(MCCampaignSource source) : _source(std::move(source))
{
    if (_source.Operations.empty())
    {
        _source.Operations.emplace_back();
    }
}

std::string CampaignEdit::lineOf(const std::string& typed)
{
    constexpr std::string_view BLANKS = " \t\r\n";
    std::string line;

    for (const char letter : typed)
    {
        // A line's end counts as a space, and one is enough where two would meet.
        const bool isEnd = letter == '\r' || letter == '\n';

        if (!isEnd || (!line.empty() && line.back() != ' '))
        {
            line += isEnd ? ' ' : letter;
        }
    }

    const size_t first = line.find_first_not_of(BLANKS);
    return first == std::string::npos ? std::string() : line.substr(first, line.find_last_not_of(BLANKS) - first + 1);
}

std::vector<CampaignEdit::Line> CampaignEdit::lines() const
{
    std::vector<Line> lines;

    if (isBlank())
    {
        return lines;
    }

    for (size_t operation = 0; operation < _source.Operations.size(); operation++)
    {
        lines.push_back({.operation = operation});

        for (size_t mission = 0; mission < _source.Operations[operation].Missions.size(); mission++)
        {
            lines.push_back({.operation = operation, .mission = mission});
        }
    }

    return lines;
}

size_t CampaignEdit::pickedPlace() const
{
    const std::vector<Line> all = lines();
    return static_cast<size_t>(std::ranges::find(all, _picked) - all.begin());
}

void CampaignEdit::pick(size_t place)
{
    if (const std::vector<Line> all = lines(); place < all.size())
    {
        _picked = all[place];
    }
}

std::optional<std::string> CampaignEdit::missionAt(const Line& line) const
{
    return line.mission.has_value() ? std::optional(_source.Operations[line.operation].Missions[*line.mission])
                                    : std::nullopt;
}

bool CampaignEdit::has(const std::string& mission) const
{
    return std::ranges::any_of(_source.Operations, [&mission](const MCCampaignOperation& one)
                               { return std::ranges::contains(one.Missions, mission); });
}

void CampaignEdit::add(const std::vector<std::string>& missions)
{
    for (const std::string& mission : missions)
    {
        if (has(mission))
        {
            continue;
        }

        std::vector<std::string>& there = operation().Missions;
        const size_t place = _picked.mission.has_value() ? *_picked.mission + 1 : there.size();
        there.insert(there.begin() + static_cast<std::ptrdiff_t>(place), mission);
        _picked.mission = place;
    }
}

void CampaignEdit::remove()
{
    if (!canRemove())
    {
        return;
    }

    std::vector<MCCampaignOperation>& operations = _source.Operations;

    if (_picked.mission.has_value())
    {
        std::vector<std::string>& missions = operation().Missions;
        missions.erase(missions.begin() + static_cast<std::ptrdiff_t>(*_picked.mission));
        // The one that comes to its place, or the last, or without any the operation.
        _picked.mission =
            missions.empty() ? std::nullopt : std::optional((std::min)(*_picked.mission, missions.size() - 1));
        return;
    }

    const size_t removed = _picked.operation;
    const std::vector<std::string> missions = std::move(operation().Missions);
    operations.erase(operations.begin() + static_cast<std::ptrdiff_t>(removed));
    _picked = {.operation = removed > 0 ? removed - 1 : 0};
    std::vector<std::string>& joined = operation().Missions;
    joined.insert(removed > 0 ? joined.end() : joined.begin(), missions.begin(), missions.end());
}

bool CampaignEdit::canMove(Way way) const
{
    if (way == Way::Up)
    {
        return _picked.operation > 0 || _picked.mission.value_or(0) > 0;
    }

    return _picked.operation + 1 < _source.Operations.size() ||
           (_picked.mission.has_value() && *_picked.mission + 1 < operation().Missions.size());
}

void CampaignEdit::move(Way way)
{
    if (!canMove(way))
    {
        return;
    }

    std::vector<MCCampaignOperation>& operations = _source.Operations;
    const size_t beside = way == Way::Up ? _picked.operation - 1 : _picked.operation + 1;

    if (!_picked.mission.has_value())
    {
        std::swap(operations[_picked.operation], operations[beside]);
        _picked.operation = beside;
        return;
    }

    std::vector<std::string>& missions = operation().Missions;
    const size_t place = *_picked.mission;

    if (way == Way::Up ? place > 0 : place + 1 < missions.size())
    {
        const size_t other = way == Way::Up ? place - 1 : place + 1;
        std::swap(missions[place], missions[other]);
        _picked.mission = other;
        return;
    }

    // Past its operation's end, it's the last of the one before, or the first of the one after.
    std::string mission = std::move(missions[place]);
    missions.erase(missions.begin() + static_cast<std::ptrdiff_t>(place));
    std::vector<std::string>& others = operations[beside].Missions;
    const size_t entry = way == Way::Up ? others.size() : 0;
    others.insert(others.begin() + static_cast<std::ptrdiff_t>(entry), std::move(mission));
    _picked = {.operation = beside, .mission = entry};
}

void CampaignEdit::addOperation()
{
    MCCampaignOperation next;

    if (_picked.mission.has_value())
    {
        std::vector<std::string>& missions = operation().Missions;
        const auto after = missions.begin() + static_cast<std::ptrdiff_t>(*_picked.mission) + 1;
        next.Missions.assign(std::make_move_iterator(after), std::make_move_iterator(missions.end()));
        missions.erase(after, missions.end());
    }

    std::vector<MCCampaignOperation>& operations = _source.Operations;
    _picked = {.operation = _picked.operation + 1};
    operations.insert(operations.begin() + static_cast<std::ptrdiff_t>(_picked.operation), std::move(next));
}
