#include "stdafx.h"
#include "MCTest.h"
#include "abl/MCAblModule.h"
#include "abl/MCAblRuntime.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMovePath.h"
#include "ai/MCMovePathManager.h"
#include "ai/MCObjectMap.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCTacticalOrder.h"
#include "appear/MCAppearance.h"
#include "engine/MCCraterManager.h"
#include "mission/MCScenario.h"
#include "mission/MCScenarioObjectives.h"
#include "mission/MCScenarioPart.h"
#include "object/MCAIControl.h"
#include "object/MCArtillery.h"
#include "object/MCBaseObject.h"
#include "object/MCBattleMech.h"
#include "object/MCBigGameObject.h"
#include "object/MCBrainSchedule.h"
#include "object/MCBuilding.h"
#include "object/MCBullet.h"
#include "object/MCCameraDrone.h"
#include "object/MCCommander.h"
#include "object/MCControl.h"
#include "object/MCDynamics.h"
#include "object/MCEffectSystem.h"
#include "object/MCElemental.h"
#include "object/MCElementalControlData.h"
#include "object/MCElementalDynamics.h"
#include "object/MCExplosion.h"
#include "object/MCFire.h"
#include "object/MCForces.h"
#include "object/MCGameObject.h"
#include "object/MCGate.h"
#include "object/MCGroundVehicle.h"
#include "object/MCGroundVehicleControlData.h"
#include "object/MCGroundVehicleDynamics.h"
#include "object/MCLaser.h"
#include "object/MCMechControlData.h"
#include "object/MCMechDynamics.h"
#include "object/MCMechWarrior.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCMoverParts.h"
#include "object/MCObjectList.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCPilotAlarm.h"
#include "object/MCPilotOrders.h"
#include "object/MCPlayerControl.h"
#include "object/MCPotentialContact.h"
#include "object/MCProjectileLaser.h"
#include "object/MCSalvageItem.h"
#include "object/MCSensorSystem.h"
#include "object/MCTacOrderQueue.h"
#include "object/MCTeam.h"
#include "object/MCTerrainObject.h"
#include "object/MCTrain.h"
#include "object/MCTrainCar.h"
#include "object/MCTrainManager.h"
#include "object/MCTree.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTurret.h"
#include "object/MCWeaponShotInfo.h"
#include "camera/MCCamera.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCommandParser.h"
#include "iface/MCTacticalInterface.h"
#include "terrain/MCMinimap.h"
#include "save/MCSaveArchive.h"
#include "sprite/MCArmAppearance.h"
#include "sprite/MCElementalActor.h"
#include "sprite/MCGVAppearance.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCPUAppearance.h"
#include "sprite/MCSpriteTree.h"
#include "sprite/MCVfxAppearance.h"
#include "sprite/MCVfxBuildingAppearance.h"
#include "terrain/MCTerrain.h"

#include <print>

// Port-only: every field of the classes a battle is made of is named by the save (save/MCSaveFields.h) and said to be
// saved, rebuilt or not needed, with why. The compiler's own list of a class's fields is what the save's is held to: a
// field added to a class and not named there fails here.

namespace
{
    /// <summary>The names a class's saved fields have had in every save so far, with a space between them.</summary>
    struct SavedNames
    {
        std::string_view Class;
        std::string_view Names;
    };

    constexpr SavedNames NamesInSaves[] = {
#include "MissionSaveNames.inc"
    };

    /// <summary>Memory the size of a T, all zeros: the list of its fields needs no T made.</summary>
    template <typename T> T& Blank()
    {
        alignas(T) static std::array<std::byte, sizeof(T)> bytes{};
        return reinterpret_cast<T&>(bytes);
    }

    /// <summary>The names a class's saved fields have now, as a line of MissionSaveNames.inc has them.</summary>
    template <typename T> std::string NamesNow(std::string_view name)
    {
        std::vector<MCFieldNote> notes;
        MCSaveArchive archive(notes);
        MCSaveFields::Fields(archive, Blank<T>());
        std::set<std::string_view> saved;

        for (const MCFieldNote& note : notes)
        {
            if (note.Class == name && !note.Field.empty() && note.Mark == MCFieldMark::Saved)
            {
                saved.insert(note.Field);
            }
        }

        std::string line;

        for (const std::string_view field : saved)
        {
            line += (line.empty() ? "" : " ") + std::string(field);
        }

        return line;
    }
}

TEST_CASE("a battle's save: the names its values are saved under are the ones earlier saves have")
{
    int32_t wrong = 0;
    const auto check = [&wrong](std::string_view name, const std::string& now)
    {
        const auto* listed = std::ranges::find(NamesInSaves, name, &SavedNames::Class);

        if (listed == std::ranges::end(NamesInSaves) || listed->Names != now)
        {
            std::println("{{\"{}\", \"{}\"}},", name, now);
            wrong++;
        }
    };
#define MC_SAVE_NAMED(kind, name) check(#name, NamesNow<name>(#name));
    MC_SAVE_CLASSES(MC_SAVE_NAMED)
#undef MC_SAVE_NAMED

    // A name gone or changed: an earlier save's value under it would be passed over without a word, and the battle play
    // on with the mission's own. It needs a step from the older saves (SPEC-mission-save.md, "After a new release"),
    // then the line above in MissionSaveNames.inc. A name that is only new needs the line alone.
    CHECK_EQ(wrong, 0);
}

#if defined(__clang__)

namespace
{
    /// <summary>Whether an enum has a name for a value, by how the compiler writes the value.</summary>
    template <MCObjectClass Value> constexpr bool IsNamed()
    {
        return !std::string_view(__PRETTY_FUNCTION__).contains("(MCObjectClass)");
    }

    /// <summary>Past the last class's number, with room for more.</summary>
    constexpr int32_t ClassNumbers = 128;

    /// <summary>A class's own fields and its bases, as __builtin_dump_struct prints them.</summary>
    struct CompilerFields
    {
        std::vector<std::string> Fields;
        std::vector<std::string> Bases;
    };

    /// <summary>
    /// What the builtin calls for each thing it prints: a base as ("%s%s", indent, type) and a field as
    /// ("%s%s %s = ...", indent, type, name, ...), one indent deep for the class's own.
    /// </summary>
    struct DumpSink
    {
        CompilerFields& Found;

        template <typename... Args> void operator()(const char*, Args... args) const
        {
            const std::array<std::optional<std::string_view>, sizeof...(Args) + 1> words{Text(args)..., std::nullopt};
            constexpr std::string_view OneDeep = "  ";

            if (words[0] != OneDeep)
            {
                return;
            }

            if constexpr (sizeof...(Args) >= 3)
            {
                if (words[1] && words[2])
                {
                    Found.Fields.emplace_back(*words[2]);
                }
            }
            else if constexpr (sizeof...(Args) == 2)
            {
                if (words[1])
                {
                    Found.Bases.emplace_back(*words[1]);
                }
            }
        }

    private:
        template <typename T> static std::optional<std::string_view> Text(const T& value)
        {
            if constexpr (std::is_convertible_v<T, const char*>)
            {
                // A field's own value may be a string, and none.
                const char* text = value;
                return text != nullptr ? std::optional(std::string_view(text)) : std::nullopt;
            }
            else
            {
                return std::nullopt;
            }
        }
    };

    template <typename T> CompilerFields FieldsOf()
    {
        CompilerFields found;
        __builtin_dump_struct(&std::as_const(Blank<T>()), DumpSink{found});
        return found;
    }

    /// <summary>What the save and the compiler don't agree on about a class, a line each.</summary>
    template <typename T> void CheckClass(std::string_view name, std::vector<std::string>& wrong)
    {
        const CompilerFields fields = FieldsOf<T>();
        std::vector<MCFieldNote> notes;
        MCSaveArchive archive(notes);
        MCSaveFields::Fields(archive, Blank<T>());
        std::set<std::string_view> named;

        for (const MCFieldNote& note : notes)
        {
            if (note.Class != name || note.Field.empty())
            {
                continue;
            }

            if (!named.insert(note.Field).second)
            {
                wrong.push_back(std::format("{}.{}: named twice", name, note.Field));
            }

            if (note.Mark != MCFieldMark::Saved && note.Why.empty())
            {
                wrong.push_back(std::format("{}.{}: not saved, and no reason given", name, note.Field));
            }
        }

        for (const std::string& field : fields.Fields)
        {
            if (named.erase(field) == 0)
            {
                wrong.push_back(std::format("{}.{}: the save says nothing of it", name, field));
            }
        }

        for (const std::string_view gone : named)
        {
            wrong.push_back(std::format("{}.{}: there is no such field", name, gone));
        }

        for (const std::string& base : fields.Bases)
        {
            // A library's base (enable_shared_from_this) has nothing of the battle's.
            if (base.starts_with("MC") && !std::ranges::contains(notes, base, &MCFieldNote::Class))
            {
                wrong.push_back(std::format("{}: its base {} isn't gone through", name, base));
            }
        }
    }
}

TEST_CASE("a battle's save: every field of every class is named, and said to be saved, rebuilt or not needed")
{
    std::vector<std::string> wrong;
#define MC_SAVE_CHECKED(kind, name) CheckClass<name>(#name, wrong);
    MC_SAVE_CLASSES(MC_SAVE_CHECKED)
#undef MC_SAVE_CHECKED

    for (const std::string& line : wrong)
    {
        std::println("  {}", line);
    }

    CHECK(wrong.empty());
}

TEST_CASE("a battle's save: every class of object is said to be saved, or to start again")
{
    std::array<bool, ClassNumbers> named{};
    [&named]<int32_t... Values>(std::integer_sequence<int32_t, Values...>)
    {
        named = {IsNamed<static_cast<MCObjectClass>(Values)>()...};
    }(std::make_integer_sequence<int32_t, ClassNumbers>{});
    CHECK(named[std::to_underlying(MCObjectClass::Light)]);
    CHECK(!named[ClassNumbers - 1]);

    for (int32_t value = 0; value < ClassNumbers; value++)
    {
        const bool said = MCSaveFields::KindOf(static_cast<MCObjectClass>(value)).has_value();

        if (said != named[static_cast<size_t>(value)])
        {
            std::println("  MCObjectClass {}: MCSaveFields::KindOf says nothing of it", value);
        }

        CHECK_EQ(said, named[static_cast<size_t>(value)]);
    }
}

#endif
