#include "stdafx.h"
#include "save/MCSaveArchive.h"
#include "ai/MCMovePathManager.h"
#include "ai/MCMoveSystem.h"
#include "main/MCGameContext.h"
#include "mission/MCScenario.h"
#include "object/MCBaseObject.h"
#include "object/MCCommander.h"
#include "object/MCContactSystem.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMoverGroup.h"
#include "object/MCTeam.h"
#include "object/MCTrain.h"
#include "object/MCTrainManager.h"

namespace
{
    /// <summary>A key of one number, or of two with a dot between.</summary>
    std::optional<int32_t> TakeNumber(std::string_view& key)
    {
        int32_t number = 0;
        const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), number);

        if (error != std::errc{})
        {
            return std::nullopt;
        }

        key.remove_prefix(static_cast<size_t>(end - key.data()));

        if (key.starts_with('.'))
        {
            key.remove_prefix(1);
        }

        return number;
    }
}

auto MCSaveKeys::Add(const std::shared_ptr<MCBaseObject>& object, std::string key) -> void
{
    _Keys.insert_or_assign(object.get(), key);
    _Objects.insert_or_assign(std::move(key), object);
}

auto MCSaveKeys::Of(const std::shared_ptr<const MCBaseObject>& object) const -> std::string_view
{
    if (object == nullptr || object->IsRemoved())
    {
        return None;
    }

    const auto found = _Keys.find(object.get());
    return found != _Keys.end() ? std::string_view(found->second) : None;
}

auto MCSaveKeys::Object(std::string_view key) const -> std::shared_ptr<MCBaseObject>
{
    const auto found = _Objects.find(std::string(key));
    return found != _Objects.end() ? found->second.lock() : nullptr;
}

auto MCSaveArchive::Section(std::string_view name) -> bool
{
    _Section = name;

    if (_Writer != nullptr)
    {
        _Writer->Section(name);
        return true;
    }

    return _Reader == nullptr || _Reader->Section(name);
}

auto MCSaveArchive::WriteLine(std::string_view name, std::string_view value) -> void
{
    if (_Prefix.empty())
    {
        _Writer->Line(name, value);
        return;
    }

    const size_t length = _Prefix.size();
    _Prefix += name;
    _Writer->Line(_Prefix, value);
    _Prefix.resize(length);
}

auto MCSaveArchive::FindLine(std::string_view name) -> std::optional<std::string_view>
{
    if (_Reader == nullptr)
    {
        return std::nullopt;
    }

    const size_t length = _Prefix.size();
    _Prefix += name;
    const std::optional<std::string_view> value = _Reader->Find(_Prefix);
    _Prefix.resize(length);
    return value;
}

auto MCSaveArchive::Count(std::string_view name, size_t& count, size_t most) -> void
{
    const size_t had = count;
    Value(name, count);

    if (!Reading() || count == had)
    {
        return;
    }

    if (Error() || count > std::min(most, _Room))
    {
        Fail(MCSaveFault::TooMany, name, "too many");
        count = had;
        return;
    }

    _Room -= count;
}

auto MCSaveArchive::Fail(MCSaveFault fault, std::string_view name, std::string_view value) -> void
{
    if (!_Error)
    {
        constexpr size_t MostShown = 80;
        const std::string field = _Prefix + std::string(name);
        _Error =
            MCSaveFailureAt(fault, _Section, field,
                            std::format("[{}] {} can't be read: \"{}\"", _Section, field, value.substr(0, MostShown)));
    }
}

auto MCSaveArchive::PutPointer(std::string& text, const std::shared_ptr<const MCBaseObject>& object) const -> void
{
    MCSaveText::PutWord(text, _Keys->Of(object));
}

auto MCSaveArchive::TakeObject(std::string_view& text) const -> std::shared_ptr<MCBaseObject>
{
    return _Keys->Object(MCSaveText::Word(text));
}

auto MCSaveArchive::KeyOf(const MCMechWarrior& pilot) -> std::string
{
    return std::to_string(pilot.Index);
}

auto MCSaveArchive::KeyOf(const MCTeam& team) -> std::string
{
    return std::to_string(team.Id);
}

auto MCSaveArchive::KeyOf(const MCMoverGroup& group) -> std::string
{
    // A group knows its number, not its commander.
    for (size_t commander = 0; commander < Forces().Commanders.size(); commander++)
    {
        for (size_t i = 0; i < Forces().Commanders[commander]->Groups.size(); i++)
        {
            if (Forces().Commanders[commander]->Groups[i].get() == &group)
            {
                return std::format("{}.{}", commander, i);
            }
        }
    }

    return std::string(MCSaveKeys::None);
}

auto MCSaveArchive::KeyOf(const MCSensorSystem& sensor) -> std::string
{
    return std::to_string(sensor.Id);
}

auto MCSaveArchive::KeyOf(const MCPathQueueRec& request) -> std::string
{
    const auto& queue = PathManager().Queue();
    const auto found = std::ranges::find(queue, &request, &std::shared_ptr<MCPathQueueRec>::get);
    return found != queue.end() ? std::to_string(std::ranges::distance(queue.begin(), found))
                                : std::string(MCSaveKeys::None);
}

auto MCSaveArchive::KeyOf(const MCTrain& train) -> std::string
{
    const auto& trains = MCSaveFields::Trains();
    const auto found = std::ranges::find(trains, &train, &std::shared_ptr<MCTrain>::get);
    return found != trains.end() ? std::to_string(std::ranges::distance(trains.begin(), found))
                                 : std::string(MCSaveKeys::None);
}

auto MCSaveArchive::KeyOf(const MCPotentialContact& contact) -> std::string
{
    return std::to_string(contact.Id);
}

auto MCSaveArchive::Find(std::string_view key, std::shared_ptr<MCMechWarrior>& pilot) -> void
{
    if (const std::optional<int32_t> index = TakeNumber(key); index && *index > 0)
    {
        pilot = Scenario()->Warrior(static_cast<uint32_t>(*index));
    }
}

auto MCSaveArchive::Find(std::string_view key, std::shared_ptr<MCTeam>& team) -> void
{
    if (const std::optional<int32_t> id = TakeNumber(key); id && *id >= 0 && *id < MCForces::NumTeams)
    {
        team = Forces().Team(*id);
    }
}

auto MCSaveArchive::Find(std::string_view key, std::shared_ptr<MCMoverGroup>& group) -> void
{
    const std::optional<int32_t> commander = TakeNumber(key);
    const std::optional<int32_t> number = TakeNumber(key);

    if (commander && number && std::cmp_less(*commander, Forces().Commanders.size()) && *commander >= 0 &&
        *number >= 0 && std::cmp_less(*number, Forces().Commanders[static_cast<size_t>(*commander)]->Groups.size()))
    {
        group = Forces().Commanders[static_cast<size_t>(*commander)]->Groups[static_cast<size_t>(*number)];
    }
}

auto MCSaveArchive::Find(std::string_view key, std::shared_ptr<MCSensorSystem>& sensor) -> void
{
    if (const std::optional<int32_t> id = TakeNumber(key))
    {
        sensor = MCSaveFields::Sensor(*id);
    }
}

auto MCSaveArchive::Find(std::string_view key, std::shared_ptr<MCPathQueueRec>& request) -> void
{
    const auto& queue = PathManager().Queue();

    if (const std::optional<int32_t> place = TakeNumber(key);
        place && *place >= 0 && std::cmp_less(*place, queue.size()))
    {
        request = *std::next(queue.begin(), *place);
    }
}

auto MCSaveArchive::Find(std::string_view key, std::shared_ptr<MCTrain>& train) -> void
{
    const auto& trains = MCSaveFields::Trains();

    if (const std::optional<int32_t> place = TakeNumber(key);
        place && *place >= 0 && std::cmp_less(*place, trains.size()))
    {
        train = trains[static_cast<size_t>(*place)];
    }
}

auto MCSaveArchive::Find(std::string_view key, std::shared_ptr<MCPotentialContact>& contact) -> void
{
    if (const std::optional<int32_t> id = TakeNumber(key))
    {
        contact = MCSaveFields::Contact(*id);
    }
}
