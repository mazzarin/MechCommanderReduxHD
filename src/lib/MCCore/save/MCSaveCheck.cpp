#include "stdafx.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMovePath.h"
#include "ai/MCScenarioMap.h"
#include "engine/MCCraterManager.h"
#include "main/MCGameContext.h"
#include "mission/MCScenario.h"
#include "network/MCMatchFeatures.h"
#include "object/MCArtillery.h"
#include "object/MCContactSystem.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCBuilding.h"
#include "object/MCTreeBuilding.h"
#include "object/MCPotentialContact.h"
#include "object/MCObjectList.h"
#include "object/MCObjectSystem.h"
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
    /// <summary>The place of an item's ammunition in its unit's totals, where it has none.</summary>
    constexpr int16_t NoAmmo = -1;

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

    /// <summary>Whether an object's sensor, where it has one, is its own and not one given back.</summary>
    template <typename T> bool SensorFits(const T& object, std::span<const int32_t> free)
    {
        const std::shared_ptr<MCSensorSystem> sensor = object.SensorSystem.lock();
        return sensor == nullptr || (sensor->Owner.lock().get() == &object && !std::ranges::contains(free, sensor->Id));
    }

    void CheckPilot(MCSaveArchive& a, const MCMechWarrior& pilot)
    {
        const MCMoveOrders& orders = pilot.MoveOrders;
        const auto areas = std::ssize(GlobalMoveMap().Areas);

        for (int32_t step = 0; step < orders.NumGlobalSteps; step++)
        {
            const MCGlobalPathStep& leg = orders.GlobalPath[static_cast<size_t>(step)];
            const bool last = step == orders.NumGlobalSteps - 1;
            const bool known = leg.ThruArea >= 0 && leg.ThruArea < areas && leg.GoalDoor >= 0 &&
                               leg.GoalDoor < std::ssize(GlobalMoveMap().Doors);
            a.Expect("GlobalPath", known);

            // Each but the last ends at a door between its area and the next one's.
            if (known && !last)
            {
                const std::array<int16_t, 2>& joins = GlobalMoveMap().Doors[static_cast<size_t>(leg.GoalDoor)].Area;
                a.Expect("GoalDoor",
                         leg.GoalDoor < GlobalMoveMap().NumDoors && std::ranges::contains(joins, leg.ThruArea) &&
                             std::ranges::contains(joins, orders.GlobalPath[static_cast<size_t>(step) + 1].ThruArea));
            }

            // Where the leg ends, once it is planned: the next starts there.
            a.Expect("GoalCell", leg.GoalCell[0] >= 0 && leg.GoalCell[0] < GameMap().Height * MapCellDim &&
                                     leg.GoalCell[1] >= 0 && leg.GoalCell[1] < GameMap().Width * MapCellDim);
        }

        const auto onTheMap = [](const std::array<int32_t, 2>& cell)
        {
            return cell[0] >= 0 && cell[0] < GameMap().Height * MapCellDim && cell[1] >= 0 &&
                   cell[1] < GameMap().Width * MapCellDim;
        };

        a.Expect("Route", std::ranges::all_of(orders.Route, onTheMap));
        a.Expect("Spot", !orders.Spot.has_value() || onTheMap(*orders.Spot));

        for (const auto& path : orders.Path)
        {
            a.Expect("Path", path != nullptr && OnTheMap(*path, GameMap()));
        }
    }
}

auto MCSaveFields::Check(MCSaveArchive& a, MCBaseObject& object) -> void
{
    if (const auto* seen = dynamic_cast<const MCBigGameObject*>(&object); seen != nullptr)
    {
        const std::shared_ptr<MCPotentialContact> contact = seen->PotentialContact.lock();
        a.Agrees("PotentialContact",
                 contact == nullptr || (contact->Object.lock().get() == seen &&
                                        !std::ranges::contains(PotentialContactManager()._Free, contact->Id)));
    }

    const std::span<const int32_t> freeSensors = SensorSystemManager()._Free;

    if (const auto* building = dynamic_cast<const MCBuilding*>(&object); building != nullptr)
    {
        a.Agrees("SensorSystem", SensorFits(*building, freeSensors));
    }

    if (const auto* treeBuilding = dynamic_cast<const MCTreeBuilding*>(&object); treeBuilding != nullptr)
    {
        a.Agrees("SensorSystem", SensorFits(*treeBuilding, freeSensors));
    }

    if (object.ObjectClass == MCObjectClass::Artillery)
    {
        const auto& artillery = static_cast<const MCArtillery&>(object);
        a.Agrees("SensorSystem",
                 (!artillery.SensorActive || !artillery.SensorSystem.expired()) && SensorFits(artillery, freeSensors));
        return;
    }

    if (!IsMoverClass(object.ObjectClass))
    {
        return;
    }

    const auto& unit = static_cast<const MCMover&>(object);
    const std::shared_ptr<MCMechWarrior> pilot = unit.Pilot.lock();
    a.Agrees("Pilot", pilot != nullptr && !pilot->Team.expired());
    a.Agrees("Team", !unit.Team.expired());
    a.Agrees("SensorSystem", SensorFits(unit, freeSensors));
    // (A gate opens for it by its side.)
    a.Expect("Alignment", unit.Alignment >= MCSaveLimits::NoSide && unit.Alignment <= MCRenegadesAlignment);
    // (One the map no longer has can be anywhere.)
    a.Expect("Position",
             unit.ObjPosition.expired() || (std::isfinite(unit.Position.X) && std::isfinite(unit.Position.Y) &&
                                            GameMap().OnMap(unit.Position, 0)));
    const size_t items = unit.Inventory.size();
    const auto part = [items](uint8_t item) { return item == MCSaveLimits::NoItem || item < items; };
    a.Expect("Inventory", static_cast<size_t>(unit.NumOther) + unit.NumWeapons + unit.NumAmmos <= items &&
                              std::ranges::all_of(std::array{unit.Cockpit, unit.Engine, unit.LifeSupport, unit.Sensor,
                                                             unit.Ecm, unit.Probe, unit.Jammer, unit.LongestRangeWeapon,
                                                             unit.ShortestRangeWeapon},
                                                  part));
    a.Expect("AmmoIndex", std::ranges::all_of(
                              unit.Inventory, [&unit](const MCInventoryItem& item)
                              { return item.AmmoIndex >= NoAmmo && item.AmmoIndex < std::ssize(unit.AmmoTypeTotal); }));
    a.Expect("AntiMissileSystem",
             std::ranges::all_of(std::views::take(unit.AntiMissileSystem, unit.NumAntiMissileSystems),
                                 [items](uint8_t item) { return item < items; }));
    const int32_t firstAmmo = unit.NumOther + unit.NumWeapons;

    for (size_t i = unit.NumOther; i < std::min<size_t>(items, size_t{unit.NumOther} + unit.NumWeapons + unit.NumAmmos);
         i++)
    {
        const MCInventoryItem& item = unit.Inventory[i];
        // A weapon always has its kind's total. A 'Mech's ammunition has one unless nothing it carries fires it.
        const bool fired = std::cmp_less(i, firstAmmo) ||
                           (unit.ObjectClass == MCObjectClass::BattleMech &&
                            std::ranges::contains(unit.AmmoTypeTotal, int32_t{item.MasterID}, &MCAmmoTally::MasterId));
        a.Expect("AmmoIndex", !fired || item.AmmoIndex != NoAmmo);
    }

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
            a.Agrees("_Lists", fits);

            if (fits)
            {
                const std::shared_ptr<MCBigGameObject> object = contacts._Pool[id]->Object.lock();
                a.Agrees("_Lists", object != nullptr && object->PotentialContact.lock() == contacts._Pool[id]);
            }
        }
    }

    a.Agrees("_Free", std::ranges::all_of(contacts._Free, once) && std::ranges::all_of(seen, std::identity()));

    // A unit that still runs has a place on the map: every route is planned round it there (MCMoveMap::PlaceMovers).
    a.Section("object map");

    for (const std::shared_ptr<MCObjectList>& list : {InnerSphereMechList(), ClanMechList(), RenegadesMechList()})
    {
        if (list == nullptr)
        {
            continue;
        }

        for (const std::shared_ptr<MCBaseObject> current : *list)
        {
            auto& unit = static_cast<MCGameObject&>(*current);
            a.Agrees("_Positions", unit.ObjectClass == MCObjectClass::Elemental || unit.IsDisabled() != 0 ||
                                       unit.GetObjPosition() != nullptr);
        }
    }

    a.Section("contacts");

    // Where a contact says it is in a side's list, or a sensor's, it is.
    const MCSensorSystemManager& sensors = SensorSystemManager();
    const auto at = [](const std::vector<uint16_t>& list, int32_t slot, uint16_t id)
    { return slot >= 0 && std::cmp_less(slot, list.size()) && list[static_cast<size_t>(slot)] == id; };

    for (size_t number = 0; number < contacts._Pool.size(); number++)
    {
        // (Named by the contact's own section, where its slots are.)
        a.Section(std::format("contact {}", number));
        const std::shared_ptr<MCPotentialContact>& contact = contacts._Pool[number];

        for (int32_t i = 0; i < MCForces::NumTeams; i++)
        {
            const auto side = static_cast<size_t>(i);
            const MCContactStatus status = contact->ContactStatus[side];

            if (contact->TeamSlot[side] != NoSlot && status != MCContactStatus::None)
            {
                const std::shared_ptr<MCTeam> team = Forces().Team(i);
                a.Agrees("TeamSlot", team != nullptr && at(status == MCContactStatus::Visual ? team->_LosContacts
                                                                                             : team->_SensorContacts,
                                                           contact->TeamSlot[side], contact->Id));
            }
        }

        for (size_t id = 0; id < contact->SensorSlots.size(); id++)
        {
            a.Agrees("SensorSlots", contact->SensorSlots[id] == NoSlot ||
                                        (id < sensors._Sensors.size() &&
                                         at(sensors._Sensors[id]->_Contacts, contact->SensorSlots[id], contact->Id)));
        }
    }

    // A sensor is at its own number, and at its place in its side's list.
    for (size_t id = 0; id < sensors._Sensors.size(); id++)
    {
        a.Section(std::format("sensor {}", id));
        const MCSensorSystem& sensor = *sensors._Sensors[id];
        const std::shared_ptr<MCTeam> team = sensor.Team.lock();
        a.Agrees("sensor", std::cmp_equal(sensor.Id, id) && std::ranges::all_of(sensor._Contacts, known));

        if (team == nullptr)
        {
            a.Agrees("sensor", sensor._Contacts.empty() && sensor.TeamSensorSlot == NoSlot);
            continue;
        }

        const auto slot = static_cast<size_t>(sensor.TeamSensorSlot);
        a.Agrees("sensor", sensor.TeamIndex >= 0 && sensor.TeamIndex < MCForces::NumTeams &&
                               Forces().Team(sensor.TeamIndex) == team && sensor.TeamSensorSlot >= 0 &&
                               slot < team->_Sensors.size() && team->_Sensors[slot].lock() == sensors._Sensors[id]);
    }

    // (One given back twice would be two things' next.)
    a.Section("sensors");
    std::vector<bool> given(sensors._Sensors.size());
    a.Agrees("_Free", std::ranges::all_of(sensors._Free,
                                          [&given](int32_t id)
                                          {
                                              const bool fits = id >= 0 && std::cmp_less(id, given.size()) &&
                                                                !given[static_cast<size_t>(id)];

                                              if (fits)
                                              {
                                                  given[static_cast<size_t>(id)] = true;
                                              }

                                              return fits;
                                          }));

    for (int32_t i = 0; i < MCForces::NumTeams; i++)
    {
        if (const std::shared_ptr<MCTeam> team = Forces().Team(i))
        {
            a.Section(std::format("team {}", i));
            a.Agrees("Id", team->Id == i);
            a.Expect("FirstObjective",
                     team->FirstObjective >= 0 && static_cast<size_t>(team->FirstObjective) + team->NumObjectives <=
                                                      MCObjectiveList::MaxObjectives);
            // (Past its list it starts over, as after a sensor has gone.)
            a.Expect("NextSensorUpdate", team->NextSensorUpdate >= 0);
            a.Agrees("_Sensors",
                     std::ranges::none_of(team->_Sensors, [](const auto& sensor) { return sensor.expired(); }));
            a.Agrees("_LosContacts", std::ranges::all_of(team->_LosContacts, known));
            a.Agrees("_SensorContacts", std::ranges::all_of(team->_SensorContacts, known));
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
            // (A unit's own is told of only while its side has it.)
            team->_Ecms.clear();
            team->_Jammers.clear();
        }
    }

    MCSensorSystemManager& sensors = SensorSystemManager();

    for (const std::shared_ptr<MCSensorSystem>& sensor : sensors._Sensors)
    {
        sensor->_Contacts.clear();
        sensor->Team.reset();
        sensor->TeamIndex = NoSlot;
        sensor->TeamSensorSlot = NoSlot;
    }

    // (Whoever had a sensor or a contact, rightly or not, has none once it is gone.)
    sensors._Sensors.clear();
    sensors._Free.clear();
    MCPotentialContactManager& contacts = PotentialContactManager();
    std::ranges::for_each(contacts._Lists, [](std::list<uint16_t>& list) { list.clear(); });
    contacts._Pool.clear();
    contacts._Free.clear();
}
