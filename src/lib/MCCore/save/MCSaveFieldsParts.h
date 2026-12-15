#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-save.md): what the MCSaveFields*.cpp files write their routines with.
// In each, `a` is the archive and `o` the object. A value is saved under its field's name: one renamed needs a step from
// the earlier saves' name, as the tests say when they miss it (MissionSaveNames.inc).

#include "lib/MCOptionalRef.h"
#include "object/MCBaseObject.h"
#include "save/MCSaveArchive.h"
#include "terrain/MCTerrain.h"

/// Written, and read back.
#define MC_SAVED(field) a.Saved(#field, o.field)
/// Saved, and an error when read outside `least` to `most`: what the game counts or looks a place up by. (With no battle
/// up, as the fields are only noted, neither is worked out.)
#define MC_SAVED_WITHIN(field, least, most) \
    (a.Noting() ? a.Unsaved(#field, MCFieldMark::Saved, {}) : a.SavedWithin(#field, o.field, least, most))
/// Once its fields are read: `fits`, or the save is in error.
#define MC_EXPECT(name, fits) a.Expect(name, !a.Reading() || (fits))
/// Saved, and an error when read longer or shorter than the mission's own load makes it.
#define MC_SAVED_AS_LONG(field) \
    (a.Noting() ? a.Unsaved(#field, MCFieldMark::Saved, {}) : a.SavedAsLong(#field, o.field))
/// Saved by what follows in the routine, not as it stands.
#define MC_SAVED_BELOW(field) (static_cast<void>(sizeof(o.field)), a.Unsaved(#field, MCFieldMark::Saved, {}))
/// Saved, but not here: `where` says where.
#define MC_SAVED_APART(field, where) (static_cast<void>(sizeof(o.field)), a.Unsaved(#field, MCFieldMark::Saved, where))
/// Made again at a load, from what is saved or by the mission's own load: `why` says by what.
#define MC_REBUILT(field, why) (static_cast<void>(sizeof(o.field)), a.Unsaved(#field, MCFieldMark::Rebuilt, why))
/// Nothing after a load depends on it: `why` says why not.
#define MC_NOT_NEEDED(field, why) (static_cast<void>(sizeof(o.field)), a.Unsaved(#field, MCFieldMark::NotNeeded, why))

/// <summary>The least and most of what the game counts by or looks up, where no table of its own says it.</summary>
namespace MCSaveLimits
{
    /// <summary>An object's status: the nine the scripts' count of them has room for.</summary>
    inline constexpr int32_t MostStatus = 8;
    /// <summary>The alignment of what is nobody's.</summary>
    inline constexpr int32_t NoSide = -1;
    /// <summary>A pilot's rank: green, regular, veteran, elite.</summary>
    inline constexpr int32_t MostRank = 3;
    /// <summary>The cells a unit's path lock is across: one, three or five.</summary>
    inline constexpr int32_t MostPathLock = 5;
    /// <summary>Where a 'Mech is hit: its eight locations, then its torso's three backs.</summary>
    inline constexpr int32_t MostHitLocation = 10;
    /// <summary>The 'Mechs' gestures that are a state of their own (MCMechActor's transitions are between them).</summary>
    inline constexpr int32_t MostStateGesture = 8;
    /// <summary>The steps of a transition, the next of which is looked up too (a row of the type's table has ten).</summary>
    inline constexpr int32_t TransitionSteps = 9;
    /// <summary>A part or weapon a unit hasn't: no place in its inventory.</summary>
    inline constexpr uint8_t NoItem = 0xff;

    /// <summary>A list's last place: 0 for an empty one, the place its counters rest at.</summary>
    int64_t LastOf(const auto& list)
    {
        return std::max<int64_t>(std::ssize(list) - 1, 0);
    }

    inline int32_t VerticesInABlock()
    {
        return MCTerrain::VerticesBlockSide * MCTerrain::VerticesBlockSide;
    }
}

class MCAppearance;
class MCControl;
class MCControlData;
class MCDynamics;
struct MCSystemTracker;

namespace MCSaveParts
{
    /// <summary>The smoke a damaged unit trails (MCSmokeType's object).</summary>
    inline constexpr int32_t SmokeType = 0x1c2;

    // What a unit owns is of one of several classes, the one its type made: the class's own fields, under the field's
    // name. Nothing for a unit that has none.
    void Appearance(MCSaveArchive& a, std::string_view name, MCOptionalRef<MCAppearance> appearance);
    void Control(MCSaveArchive& a, std::string_view name, MCOptionalRef<MCControl> control);
    void ControlData(MCSaveArchive& a, std::string_view name, MCOptionalRef<MCControlData> data);
    void Dynamics(MCSaveArchive& a, std::string_view name, MCOptionalRef<MCDynamics> dynamics);
    void Trackers(MCSaveArchive& a, std::string_view name, std::list<std::shared_ptr<MCSystemTracker>>& trackers,
                  std::weak_ptr<MCSystemTracker> MCMover::* ofUnit);

    /// <summary>The fields of <paramref name="whole"/> as the first of <typeparamref name="Kinds"/> it is.</summary>
    template <typename... Kinds, typename T> void FieldsOfKind(MCSaveArchive& a, T& whole)
    {
        const auto of = [&]<typename Kind>(std::type_identity<Kind>)
        {
            Kind* kind = dynamic_cast<Kind*>(&whole);

            if (kind != nullptr)
            {
                MCSaveFields::Fields(a, *kind);
            }

            return kind != nullptr;
        };

        static_cast<void>((of(std::type_identity<Kinds>{}) || ...));
    }

    template <typename... Kinds, typename T>
    void OwnedPart(MCSaveArchive& a, std::string_view name, MCOptionalRef<T> part)
    {
        if (a.Noting())
        {
            a.Unsaved(name, MCFieldMark::Saved, {});
        }
        else if (part.has_value())
        {
            a.Within(name, [&] { FieldsOfKind<Kinds...>(a, part->get()); });
        }
    }

    /// <summary>An effect that is only there or not (smoke, a jump's jets): made anew by <paramref name="make"/>.</summary>
    template <typename T, typename Make>
    void MadeAgain(MCSaveArchive& a, std::string_view name, std::shared_ptr<T>& made, Make make)
    {
        bool has = !a.Noting() && made != nullptr;
        a.Saved(name, has);

        if (!a.Reading())
        {
            return;
        }

        if (!has)
        {
            made.reset();
        }
        else if (made == nullptr)
        {
            made = make();
        }
    }

    template <typename T, size_t Count, typename Make>
    void MadeAgain(MCSaveArchive& a, std::string_view name, std::array<std::shared_ptr<T>, Count>& made, Make make)
    {
        if (a.Noting())
        {
            a.Unsaved(name, MCFieldMark::Saved, {});
            return;
        }

        a.Within(name,
                 [&]
                 {
                     for (size_t i = 0; i < Count; i++)
                     {
                         MadeAgain(a, std::to_string(i), made[i], make);
                     }
                 });
    }
}
