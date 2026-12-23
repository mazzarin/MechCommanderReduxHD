#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-save.md): what a battle's save goes through. One routine a class
// (MCSaveFields) names every field the class holds and says what becomes of it; the same routine writes the save, reads
// it back, and tells the tests what it names, which the compiler's own list of the class's fields is checked against.

// What a saved value may point at, whole: an object is told from the rest by its class.
#include "ai/MCMovePathManager.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCPotentialContact.h"
#include "object/MCSensorSystem.h"
#include "object/MCTeam.h"
#include "object/MCTrain.h"
#include "save/MCSaveFields.h"
#include "save/MCSaveText.h"

/// <summary>What a save does with a field.</summary>
enum class MCFieldMark : uint8_t
{
    /// <summary>Written and read back.</summary>
    Saved,
    /// <summary>Made again at a load from what was saved, or by the mission's own load.</summary>
    Rebuilt,
    /// <summary>Nothing after a load depends on it.</summary>
    NotNeeded,
};

/// <summary>A field as MCSaveFields names it.</summary>
struct MCFieldNote
{
    std::string_view Class;
    std::string_view Field;
    MCFieldMark Mark = MCFieldMark::Saved;
    /// <summary>Why it isn't saved.</summary>
    std::string_view Why;
    /// <summary>The enum whose values a saved field holds, and its values' names: what a save has for them.</summary>
    std::string_view Enum = {};
    std::span<const std::string_view> EnumNames = {};
};

/// <summary>
/// The names a save gives what its values point at: an object its part ("part:2a4") or, made in the battle, its place
/// among those ("made:12"); a pilot, team, group, sensor or train its number.
/// </summary>
class MCSaveKeys
{
public:
    /// <summary>The key of nothing.</summary>
    static constexpr std::string_view None = "-";

    void Add(const std::shared_ptr<MCBaseObject>& object, std::string key);
    /// <summary>An object's key; None for one the save doesn't hold (an effect) or already taken out.</summary>
    std::string_view Of(const std::shared_ptr<const MCBaseObject>& object) const;
    std::shared_ptr<MCBaseObject> Object(std::string_view key) const;

private:
    std::unordered_map<const MCBaseObject*, std::string> _Keys;
    /// <summary>Held by the battle's lists alone: an object doesn't outlive its mission for a key to it.</summary>
    std::unordered_map<std::string, std::weak_ptr<MCBaseObject>> _Objects;
};

/// <summary>A type with a routine of its own in MCSaveFields.</summary>
template <typename T>
concept MCHasSaveFields = requires(MCSaveArchive& archive, T& value) { MCSaveFields::Fields(archive, value); };

class MCSaveArchive
{
public:
    MCSaveArchive(MCSaveWriter& writer, const MCSaveKeys& keys) : _Writer(&writer), _Keys(&keys) {}
    MCSaveArchive(MCSaveReader& reader, const MCSaveKeys& keys) : _Reader(&reader), _Keys(&keys), _Room(reader.Length())
    {
    }

    /// <summary>Notes the fields it is told of and touches none.</summary>
    explicit MCSaveArchive(std::vector<MCFieldNote>& notes) : _Notes(&notes) {}

    /// <summary>The most values a list is read with: far over any battle's, so a damaged count can't ask for all memory.</summary>
    static constexpr size_t MostListed = 1 << 20;

    bool Writing() const { return _Writer != nullptr; }
    bool Reading() const { return _Reader != nullptr; }
    bool Noting() const { return _Notes != nullptr; }

    /// <summary>Begins a section, or goes to it.</summary>
    /// <returns>Whether there is one: always, when writing.</returns>
    bool Section(std::string_view name);

    /// <summary>The class the fields that follow are of.</summary>
    void Class(std::string_view name)
    {
        _Class = name;

        // The class itself, so one with no fields is seen to have been gone through.
        if (Noting())
        {
            _Notes->push_back({.Class = _Class, .Field = {}, .Mark = MCFieldMark::Saved, .Why = {}});
        }
    }

    template <typename T> void Saved(std::string_view name, T& value)
    {
        if (Noting())
        {
            NoteSaved<T>(name);
            return;
        }

        Value(name, value);
    }

    /// <summary>
    /// A number the game counts or looks a place up by: one read outside <paramref name="least"/> to
    /// <paramref name="most"/> is an error. A save's checksums tell damage, not who wrote it.
    /// </summary>
    template <typename T> void SavedWithin(std::string_view name, T& value, int64_t least, int64_t most)
    {
        Saved(name, value);

        const auto number = [&value]
        {
            if constexpr (std::is_enum_v<T>)
            {
                return std::to_underlying(value);
            }
            else
            {
                return value;
            }
        }();
        const bool fits = std::cmp_greater_equal(number, least) && std::cmp_less_equal(number, most);
        Expect(fits || Reading() ? name : std::format("{} {} of {} to {}", name, number, least, most), fits);
    }

    /// <summary>A list as long as the mission's own load makes it: one read with another length is an error.</summary>
    template <typename T> void SavedAsLong(std::string_view name, T& list)
    {
        const size_t length = list.size();
        Saved(name, list);
        Expect(name, list.size() == length);
    }

    /// <summary>
    /// <paramref name="fits"/>, or a save being read is in error: "doesn't fit" its battle (<paramref name="fault"/>).
    /// One being written is only noted (<see cref="Misfits"/>): the game got there by itself, so the limit is the one
    /// that's wrong.
    /// </summary>
    void Expect(std::string_view name, bool fits, MCSaveFault fault = MCSaveFault::DoesntFit)
    {
        if (fits)
        {
            return;
        }

        if (Reading())
        {
            Fail(fault, name, fault == MCSaveFault::DoesntAgree ? "doesn't agree" : "doesn't fit");
        }
        else if (Writing())
        {
            _Misfits.push_back(std::format("[{}] {}{}", _Section, _Prefix, name));
        }
    }

    /// <summary>
    /// <see cref="Expect"/> for what two parts of the battle say of each other once both are read (MCSaveCheck): named
    /// by where the check looks, which may be either part.
    /// </summary>
    void Agrees(std::string_view name, bool agree) { Expect(name, agree, MCSaveFault::DoesntAgree); }

    /// <summary>What was written that a load of it would refuse.</summary>
    const std::vector<std::string>& Misfits() const { return _Misfits; }

    /// <summary>
    /// How many records follow. When reading, at most <paramref name="most"/>, and no more over the whole save than it
    /// has characters (each record takes at least one): a wild count is an error, not all the memory there is.
    /// </summary>
    void Count(std::string_view name, size_t& count, size_t most = MostListed);

    void Unsaved(std::string_view name, MCFieldMark mark, std::string_view why) const
    {
        if (Noting())
        {
            _Notes->push_back({.Class = _Class, .Field = name, .Mark = mark, .Why = why});
        }
    }

    /// <summary>Writes a value or reads it back; a value the save doesn't have stays as it is.</summary>
    template <typename T> void Value(std::string_view name, T& value);

    /// <summary>Goes through <paramref name="fields"/> with <paramref name="name"/> before each's own name.</summary>
    template <typename F> void Within(std::string_view name, F&& fields)
    {
        const Nest nest(*this, name);
        std::forward<F>(fields)();
    }

    /// <summary>The section's line of that name, when reading.</summary>
    std::optional<std::string_view> Line(std::string_view name) { return FindLine(name); }
    void SetLine(std::string_view name, std::string_view value) { WriteLine(name, value); }
    /// <summary>
    /// The line <paramref name="name"/> couldn't be read, <paramref name="fault"/>: the first such is the save's error.
    /// <paramref name="value"/>, the line or what's wrong with it, goes to the log alone.
    /// </summary>
    void Fail(MCSaveFault fault, std::string_view name, std::string_view value);

    /// <summary>What stopped a value being read, the first of them.</summary>
    const std::optional<MCSaveFailure>& Error() const { return _Error; }

    const MCSaveKeys& Keys() const { return *_Keys; }

private:
    std::vector<std::string> _Misfits;

    /// <summary>The name before a value's own, while a record inside another is gone through.</summary>
    class Nest
    {
    public:
        Nest(MCSaveArchive& archive, std::string_view name)
            : _Archive(archive), _Length(archive._Prefix.size()), _Class(archive._Class)
        {
            _Archive._Prefix += name;
            _Archive._Prefix += '.';
        }

        ~Nest()
        {
            _Archive._Prefix.resize(_Length);
            _Archive._Class = _Class;
        }

        Nest(const Nest&) = delete;
        Nest& operator=(const Nest&) = delete;

    private:
        MCSaveArchive& _Archive;
        size_t _Length;
        std::string_view _Class;
    };

    template <typename T> void NoteSaved(std::string_view name);
    template <typename T> void Put(std::string& text, const T& value) const;
    template <typename T> bool Take(std::string_view& text, T& value) const;

    void WriteLine(std::string_view name, std::string_view value);
    std::optional<std::string_view> FindLine(std::string_view name);

    void PutPointer(std::string& text, const std::shared_ptr<const MCBaseObject>& object) const;
    std::shared_ptr<MCBaseObject> TakeObject(std::string_view& text) const;

    // What isn't an object, by its number.
    static std::string KeyOf(const MCMechWarrior& pilot);
    static std::string KeyOf(const MCTeam& team);
    static std::string KeyOf(const MCMoverGroup& group);
    static std::string KeyOf(const MCSensorSystem& sensor);
    static std::string KeyOf(const MCPathQueueRec& request);
    static std::string KeyOf(const MCTrain& train);
    static std::string KeyOf(const MCPotentialContact& contact);
    static void Find(std::string_view key, std::shared_ptr<MCMechWarrior>& pilot);
    static void Find(std::string_view key, std::shared_ptr<MCTeam>& team);
    static void Find(std::string_view key, std::shared_ptr<MCMoverGroup>& group);
    static void Find(std::string_view key, std::shared_ptr<MCSensorSystem>& sensor);
    static void Find(std::string_view key, std::shared_ptr<MCPathQueueRec>& request);
    static void Find(std::string_view key, std::shared_ptr<MCTrain>& train);
    static void Find(std::string_view key, std::shared_ptr<MCPotentialContact>& contact);

    MCSaveWriter* _Writer = nullptr;
    MCSaveReader* _Reader = nullptr;
    std::vector<MCFieldNote>* _Notes = nullptr;
    const MCSaveKeys* _Keys = nullptr;
    std::string_view _Class;
    std::string _Prefix;
    std::string _Section;
    /// <summary>The records the lists still to be read may have between them.</summary>
    size_t _Room = 0;
    std::optional<MCSaveFailure> _Error;
};

namespace MCSaveTypes
{
    template <typename T> inline constexpr bool IsWeak = false;
    template <typename T> inline constexpr bool IsWeak<std::weak_ptr<T>> = true;
    template <typename T> inline constexpr bool IsShared = false;
    template <typename T> inline constexpr bool IsShared<std::shared_ptr<T>> = true;
    template <typename T> inline constexpr bool IsUnique = false;
    template <typename T> inline constexpr bool IsUnique<std::unique_ptr<T>> = true;
    template <typename T> inline constexpr bool IsOptional = false;
    template <typename T> inline constexpr bool IsOptional<std::optional<T>> = true;

    /// <summary>Several values of one type: an array of either kind or a vector.</summary>
    template <typename T>
    concept Several = !std::is_same_v<T, std::string> && requires(T& values) {
        std::begin(values);
        std::end(values);
    };

    /// <summary>Several, as many as the save says.</summary>
    template <typename T>
    concept Resized = Several<T> && requires(T& values) { values.resize(size_t{}); };

    template <typename T> consteval auto InnermostOf()
    {
        if constexpr (Several<T>)
        {
            return InnermostOf<std::remove_cvref_t<decltype(*std::begin(std::declval<T&>()))>>();
        }
        else if constexpr (IsOptional<T>)
        {
            return InnermostOf<typename T::value_type>();
        }
        else
        {
            return std::type_identity<T>{};
        }
    }

    /// <summary>What a value holds one or several of, or may hold: a list's or an optional's own value.</summary>
    template <typename T> using Innermost = typename decltype(InnermostOf<T>())::type;

    template <typename T> consteval bool OnOneLine()
    {
        if constexpr (Several<T>)
        {
            return OnOneLine<std::remove_cvref_t<decltype(*std::begin(std::declval<T&>()))>>();
        }
        else if constexpr (IsOptional<T>)
        {
            return OnOneLine<typename T::value_type>();
        }
        else if constexpr (IsUnique<T>)
        {
            return false;
        }
        else
        {
            return !MCHasSaveFields<T>;
        }
    }
}

template <typename T> void MCSaveArchive::NoteSaved(std::string_view name)
{
    MCFieldNote note{.Class = _Class, .Field = name, .Mark = MCFieldMark::Saved, .Why = {}};

    if constexpr (using Held = MCSaveTypes::Innermost<T>; std::is_enum_v<Held>)
    {
        note.Enum = MCEnumNames::TypeName<Held>();
        note.EnumNames = MCEnumNames::Table<Held>;
    }

    _Notes->push_back(note);
}

template <typename T> void MCSaveArchive::Put(std::string& text, const T& value) const
{
    if constexpr (std::is_same_v<T, bool>)
    {
        MCSaveText::Put(text, static_cast<int64_t>(value ? 1 : 0));
    }
    else if constexpr (std::is_enum_v<T>)
    {
        const std::string_view name = MCEnumNames::NameOf(value);

        if (name.empty())
        {
            MCSaveText::Put(text, static_cast<int64_t>(std::to_underlying(value)));
        }
        else
        {
            MCSaveText::PutWord(text, name);
        }
    }
    else if constexpr (std::is_integral_v<T>)
    {
        MCSaveText::Put(text, static_cast<std::conditional_t<std::is_signed_v<T>, int64_t, uint64_t>>(value));
    }
    else if constexpr (MCSaveTypes::IsWeak<T>)
    {
        Put(text, value.lock());
    }
    else if constexpr (MCSaveTypes::IsShared<T>)
    {
        if constexpr (std::derived_from<typename T::element_type, MCBaseObject>)
        {
            PutPointer(text, value);
        }
        else
        {
            MCSaveText::PutWord(text, value != nullptr ? KeyOf(*value) : std::string(MCSaveKeys::None));
        }
    }
    else if constexpr (MCSaveTypes::IsOptional<T>)
    {
        MCSaveText::Put(text, static_cast<int64_t>(value.has_value() ? 1 : 0));

        if (value.has_value())
        {
            Put(text, *value);
        }
    }
    else if constexpr (MCSaveTypes::Several<T>)
    {
        if constexpr (MCSaveTypes::Resized<T>)
        {
            MCSaveText::Put(text, static_cast<uint64_t>(value.size()));
        }

        for (const auto& one : value)
        {
            // vector<bool>'s elements aren't bools.
            if constexpr (std::is_same_v<T, std::vector<bool>>)
            {
                Put(text, static_cast<bool>(one));
            }
            else
            {
                Put(text, one);
            }
        }
    }
    else
    {
        MCSaveText::Put(text, value);
    }
}

template <typename T> bool MCSaveArchive::Take(std::string_view& text, T& value) const
{
    if constexpr (std::is_same_v<T, bool>)
    {
        int64_t read = 0;

        if (!MCSaveText::Take(text, read))
        {
            return false;
        }

        value = read != 0;
        return true;
    }
    else if constexpr (std::is_enum_v<T>)
    {
        std::string_view rest = text;

        if (const std::optional<T> named = MCEnumNames::ValueOf<T>(MCSaveText::Word(rest)))
        {
            value = *named;
            text = rest;
            return true;
        }

        std::underlying_type_t<T> number{};

        if (!Take(text, number))
        {
            return false;
        }

        value = static_cast<T>(number);
        return true;
    }
    else if constexpr (std::is_integral_v<T>)
    {
        std::conditional_t<std::is_signed_v<T>, int64_t, uint64_t> read = 0;

        if (!MCSaveText::Take(text, read) || !std::in_range<T>(read))
        {
            return false;
        }

        value = static_cast<T>(read);
        return true;
    }
    else if constexpr (MCSaveTypes::IsWeak<T>)
    {
        std::shared_ptr<typename T::element_type> read;

        if (!Take(text, read))
        {
            return false;
        }

        value = read;
        return true;
    }
    else if constexpr (MCSaveTypes::IsShared<T>)
    {
        if (text.empty())
        {
            return false;
        }

        value.reset();

        if constexpr (std::derived_from<typename T::element_type, MCBaseObject>)
        {
            value = std::dynamic_pointer_cast<typename T::element_type>(TakeObject(text));
        }
        else if (const std::string_view key = MCSaveText::Word(text); key != MCSaveKeys::None)
        {
            Find(key, value);
        }

        return true;
    }
    else if constexpr (MCSaveTypes::IsOptional<T>)
    {
        bool has = false;

        if (!Take(text, has))
        {
            return false;
        }

        if (!has)
        {
            value.reset();
            return true;
        }

        typename T::value_type read{};

        if (!Take(text, read))
        {
            return false;
        }

        value = std::move(read);
        return true;
    }
    else if constexpr (MCSaveTypes::Several<T>)
    {
        if constexpr (MCSaveTypes::Resized<T>)
        {
            uint64_t count = 0;

            // No more than the line has room for: a word and its space.
            if (!MCSaveText::Take(text, count) || count > (text.size() + 1) / 2)
            {
                return false;
            }

            value.resize(static_cast<size_t>(count));
        }

        if constexpr (std::is_same_v<T, std::vector<bool>>)
        {
            for (size_t i = 0; i < value.size(); i++)
            {
                bool read = false;

                if (!Take(text, read))
                {
                    return false;
                }

                value[i] = read;
            }

            return true;
        }
        else
        {
            return std::ranges::all_of(value, [&](auto& one) { return Take(text, one); });
        }
    }
    else
    {
        return MCSaveText::Take(text, value);
    }
}

template <typename T> void MCSaveArchive::Value(std::string_view name, T& value)
{
    if constexpr (MCSaveTypes::OnOneLine<T>())
    {
        if (Writing())
        {
            std::string text;
            Put(text, value);
            WriteLine(name, text);
        }
        else if (const std::optional<std::string_view> line = FindLine(name))
        {
            std::string_view text = *line;

            // Read to its end, or it isn't what this build takes it for.
            if (!Take(text, value) || text.find_first_not_of(' ') != std::string_view::npos)
            {
                Fail(MCSaveFault::Unread, name, *line);
            }
        }
    }
    else if constexpr (MCSaveTypes::IsOptional<T> || MCSaveTypes::IsUnique<T>)
    {
        bool has = static_cast<bool>(value);
        Value(name, has);

        if (!has)
        {
            value.reset();
        }
        else if (!value)
        {
            if constexpr (MCSaveTypes::IsOptional<T>)
            {
                value.emplace();
            }
            else
            {
                value = std::make_unique<typename T::element_type>();
            }
        }

        if (value)
        {
            const Nest nest(*this, name);
            MCSaveFields::Fields(*this, *value);
        }
    }
    else if constexpr (MCSaveTypes::Several<T>)
    {
        if constexpr (MCSaveTypes::Resized<T>)
        {
            size_t count = value.size();
            Count(name, count);
            value.resize(count);
        }

        const Nest nest(*this, name);
        size_t index = 0;

        for (auto& one : value)
        {
            Value(std::to_string(index++), one);
        }
    }
    else
    {
        const Nest nest(*this, name);
        MCSaveFields::Fields(*this, value);
    }
}
