#include "stdafx.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMovePath.h"
#include "ai/MCScenarioMap.h"
#include "engine/MCCraterManager.h"
#include "main/MCGameContext.h"
#include "mission/MCScenario.h"
#include "object/MCArtillery.h"
#include "object/MCContactSystem.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCPotentialContact.h"
#include "object/MCSensorSystem.h"
#include "object/MCTeam.h"
#include "save/MCSaveArchive.h"
#include "save/MCSaveFields.h"
#include "save/MCSaveFieldsParts.h"

// Port-only (the workspace's SPEC-mission-save.md): a save's checksums tell damage, not who wrote it, and the game
// looks these up without asking. What one class can tell by itself its own routine says (MC_SAVED_WITHIN,
// MC_SAVED_AS_LONG); here is what goes between them.

namespace
{
    /// <summary>A contact's or a sensor's place in a list it isn't in.</summary>
    constexpr int32_t NoSlot = -1;

    /// <summary>A path's steps, each on the map.</summary>
    bool OnTheMap(const MCMovePath& path, const MCScenarioMap& map)
    {
        return std::ranges::all_of(path.StepList,
                                   [&map](const MCPathStep& step)
                                   {
                                       return map.OnMap(step.TileR, step.TileC) && step.CellR >= 0 &&
                                              step.CellR < MapCellDim && step.CellC >= 0 && step.CellC < MapCellDim;
                                   });
    }

    void CheckPilot(MCSaveArchive& a, const MCMechWarrior& pilot)
    {
        const MCMoveOrders& orders = pilot.MoveOrders;
        const auto areas = std::ssize(GlobalMoveMap().Areas);

        for (int32_t step = 0; step < orders.NumGlobalSteps; step++)
        {
            const int32_t area = orders.GlobalPath[static_cast<size_t>(step)].ThruArea;
            a.Expect("GlobalPath", area >= 0 && area < areas);
        }

        for (const auto& path : orders.Path)
        {
            a.Expect("Path", path == nullptr || OnTheMap(*path, GameMap()));
        }
    }
}

auto MCSaveFields::Check(MCSaveArchive& a, MCBaseObject& object) -> void
{
    if (object.ObjectClass == MCObjectClass::Artillery)
    {
        const auto& artillery = static_cast<const MCArtillery&>(object);
        a.Expect("SensorSystem", !artillery.SensorActive || !artillery.SensorSystem.expired());
        return;
    }

    if (!IsMoverClass(object.ObjectClass))
    {
        return;
    }

    const auto& unit = static_cast<const MCMover&>(object);
    const std::shared_ptr<MCMechWarrior> pilot = unit.Pilot.lock();
    a.Expect("Pilot", pilot != nullptr && !pilot->Team.expired());
    a.Expect("Team", !unit.Team.expired());
    const size_t items = unit.Inventory.size();
    const auto part = [items](uint8_t item) { return item == MCSaveLimits::NoItem || item < items; };
    a.Expect("Inventory", static_cast<size_t>(unit.NumOther) + unit.NumWeapons + unit.NumAmmos <= items &&
                              std::ranges::all_of(std::array{unit.Cockpit, unit.Engine, unit.LifeSupport, unit.Sensor,
                                                             unit.Ecm, unit.Probe, unit.Jammer, unit.LongestRangeWeapon,
                                                             unit.ShortestRangeWeapon},
                                                  part));
    a.Expect("AmmoIndex", std::ranges::all_of(unit.Inventory, [&unit](const MCInventoryItem& item)
                                              { return item.AmmoIndex < std::ssize(unit.AmmoTypeTotal); }));

    for (const MCBodyLocation& location : unit.Body)
    {
        a.Expect("InventoryID", std::ranges::all_of(location.CriticalSpaces, [&part](const MCCriticalSpace& space)
                                                    { return part(space.InventoryID); }));
    }
}

auto MCSaveFields::Check(MCSaveArchive& a) -> void
{
    const MCPotentialContactManager& contacts = PotentialContactManager();
    const auto known = [&contacts](uint16_t id) { return id < contacts._Pool.size(); };

    // A contact is in its kind's list, once, or free.
    std::vector<bool> seen(contacts._Pool.size());
    const auto once = [&](uint16_t id)
    {
        const bool fits = known(id) && !seen[id];

        if (fits)
        {
            seen[id] = true;
        }

        return fits;
    };

    a.Section("contacts");

    for (size_t kind = 0; kind < contacts._Lists.size(); kind++)
    {
        for (const uint16_t id : contacts._Lists[kind])
        {
            const bool fits = once(id) && static_cast<size_t>(contacts._Pool[id]->ContactType) == kind;
            a.Expect("_Lists", fits);

            if (fits)
            {
                const std::shared_ptr<MCBigGameObject> object = contacts._Pool[id]->Object.lock();
                a.Expect("_Lists", object != nullptr && object->PotentialContact.lock() == contacts._Pool[id]);
            }
        }
    }

    a.Expect("_Free", std::ranges::all_of(contacts._Free, once) && std::ranges::all_of(seen, std::identity()));

    // Where a contact says it is in a side's list, or a sensor's, it is.
    const MCSensorSystemManager& sensors = SensorSystemManager();
    const auto at = [](const std::vector<uint16_t>& list, int32_t slot, uint16_t id)
    { return slot >= 0 && std::cmp_less(slot, list.size()) && list[static_cast<size_t>(slot)] == id; };

    for (const std::shared_ptr<MCPotentialContact>& contact : contacts._Pool)
    {
        for (int32_t i = 0; i < MCForces::NumTeams; i++)
        {
            const auto side = static_cast<size_t>(i);
            const MCContactStatus status = contact->ContactStatus[side];

            if (contact->TeamSlot[side] != NoSlot && status != MCContactStatus::None)
            {
                const std::shared_ptr<MCTeam> team = Forces().Team(i);
                a.Expect("TeamSlot", team != nullptr && at(status == MCContactStatus::Visual ? team->_LosContacts
                                                                                             : team->_SensorContacts,
                                                           contact->TeamSlot[side], contact->Id));
            }
        }

        for (size_t id = 0; id < contact->SensorSlots.size(); id++)
        {
            a.Expect("SensorSlots", contact->SensorSlots[id] == NoSlot ||
                                        (id < sensors._Sensors.size() &&
                                         at(sensors._Sensors[id]->_Contacts, contact->SensorSlots[id], contact->Id)));
        }
    }

    // A sensor is at its own number, and at its place in its side's list.
    for (size_t id = 0; id < sensors._Sensors.size(); id++)
    {
        const MCSensorSystem& sensor = *sensors._Sensors[id];
        const std::shared_ptr<MCTeam> team = sensor.Team.lock();
        a.Expect("sensor", std::cmp_equal(sensor.Id, id) && std::ranges::all_of(sensor._Contacts, known));

        if (team == nullptr)
        {
            a.Expect("sensor", sensor._Contacts.empty() && sensor.TeamSensorSlot == NoSlot);
            continue;
        }

        const auto slot = static_cast<size_t>(sensor.TeamSensorSlot);
        a.Expect("sensor", sensor.TeamIndex >= 0 && sensor.TeamIndex < MCForces::NumTeams &&
                               Forces().Team(sensor.TeamIndex) == team && sensor.TeamSensorSlot >= 0 &&
                               slot < team->_Sensors.size() && team->_Sensors[slot].lock() == sensors._Sensors[id]);
    }

    a.Expect("sensor", std::ranges::all_of(sensors._Free, [&sensors](auto id)
                                           { return id >= 0 && std::cmp_less(id, sensors._Sensors.size()); }));

    for (int32_t i = 0; i < MCForces::NumTeams; i++)
    {
        if (const std::shared_ptr<MCTeam> team = Forces().Team(i))
        {
            a.Section(std::format("team {}", i));
            a.Expect("Id", team->Id == i);
            a.Expect("FirstObjective",
                     team->FirstObjective >= 0 && static_cast<size_t>(team->FirstObjective) + team->NumObjectives <=
                                                      MCObjectiveList::MaxObjectives);
            a.Expect("NextSensorUpdate", std::cmp_less_equal(team->NextSensorUpdate, team->_Sensors.size()));
            a.Expect("_Sensors",
                     std::ranges::none_of(team->_Sensors, [](const auto& sensor) { return sensor.expired(); }));
            a.Expect("_LosContacts", std::ranges::all_of(team->_LosContacts, known));
            a.Expect("_SensorContacts", std::ranges::all_of(team->_SensorContacts, known));
        }
    }

    for (uint32_t i = 1; i <= Scenario()->NumWarriors(); i++)
    {
        if (const std::shared_ptr<MCMechWarrior> pilot = Scenario()->Warrior(i))
        {
            a.Section(std::format("pilot {}", i));
            CheckPilot(a, *pilot);
        }
    }
}

auto MCSaveFields::Sever() -> void
{
    for (int32_t i = 0; i < MCForces::NumTeams; i++)
    {
        if (const std::shared_ptr<MCTeam> team = Forces().Team(i))
        {
            team->_Sensors.clear();
            team->_LosContacts.clear();
            team->_SensorContacts.clear();
        }
    }

    for (const std::shared_ptr<MCSensorSystem>& sensor : SensorSystemManager()._Sensors)
    {
        sensor->_Contacts.clear();
        sensor->Team.reset();
        sensor->TeamIndex = NoSlot;
        sensor->TeamSensorSlot = NoSlot;
    }

    MCPotentialContactManager& contacts = PotentialContactManager();
    std::ranges::for_each(contacts._Lists, [](std::list<uint16_t>& list) { list.clear(); });

    for (size_t id = 0; id < contacts._Pool.size(); id++)
    {
        MCPotentialContact& contact = *contacts._Pool[id];
        contact.Id = static_cast<uint16_t>(id);
        contact.ContactStatus.fill(MCContactStatus::None);
        contact.TeamSlot.fill(NoSlot);
        contact.SensorSlots.clear();
        contact.ContactType = MCPotentialContactType{};
        contact.ListEntry = contacts._Lists.front().insert(contacts._Lists.front().end(), contact.Id);
    }
}
