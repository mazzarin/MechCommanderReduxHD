#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-save.md): what the MCSaveFields*.cpp files write their routines with.
// In each, `a` is the archive and `o` the object. A field renamed keeps its old name in the save: a.Saved("OldName",
// o.NewName).

#include "lib/MCOptionalRef.h"
#include "object/MCBaseObject.h"
#include "save/MCSaveArchive.h"

/// Written, and read back.
#define MC_SAVED(field) a.Saved(#field, o.field)
/// Saved by what follows in the routine, not as it stands.
#define MC_SAVED_BELOW(field) (static_cast<void>(sizeof(o.field)), a.Unsaved(#field, MCFieldMark::Saved, {}))
/// Saved, but not here: `where` says where.
#define MC_SAVED_APART(field, where) (static_cast<void>(sizeof(o.field)), a.Unsaved(#field, MCFieldMark::Saved, where))
/// Made again at a load, from what is saved or by the mission's own load: `why` says by what.
#define MC_REBUILT(field, why) (static_cast<void>(sizeof(o.field)), a.Unsaved(#field, MCFieldMark::Rebuilt, why))
/// Nothing after a load depends on it: `why` says why not.
#define MC_NOT_NEEDED(field, why) (static_cast<void>(sizeof(o.field)), a.Unsaved(#field, MCFieldMark::NotNeeded, why))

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
