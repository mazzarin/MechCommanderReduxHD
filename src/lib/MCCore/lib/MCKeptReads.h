#pragma once

#include "lib/MCOptionalRef.h"
#include "lib/MCReleaseData.h"
#include "main/MCGameContext.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <utility>

/// <summary>
/// Port-only (Redux HD): what reading the game's own files gave, kept by what was asked for, so each is read and parsed
/// once while the game reads the same files: forgotten when a match's copy or a fan campaign's take their place
/// (MCReleaseData::Switches), or the game has others open (MCGameContext::FilesNumber). For small answers asked for
/// again and again, as each co-op order's answer reads a company and the shop (the workspace's SPEC-coop.md, "Planning
/// orders"); never for a file the game writes.
/// </summary>
/// <remarks>Threads: the game's alone.</remarks>
template <typename Key, typename Value> class MCKeptReads
{
public:
    /// <summary><paramref name="key"/>'s answer kept; none when none is. It stays till the next call: copy what's to last.</summary>
    MCOptionalRef<const Value> Find(const Key& key)
    {
        if (const MCFrom now{.Switches = MCReleaseData::Switches(), .Files = MCGameContext::Current().FilesNumber()};
            now != _From)
        {
            _Kept.clear();
            _From = now;
        }

        const auto kept = _Kept.find(key);
        return kept != _Kept.end() ? MCOptionalRef<const Value>(kept->second) : std::nullopt;
    }

    /// <summary>Keeps <paramref name="value"/>, just read (after a <see cref="Find"/> that had none), as <paramref name="key"/>'s.</summary>
    const Value& Keep(const Key& key, Value value)
    {
        // (A key may come from another player's game: what's kept never grows without end.)
        if (_Kept.size() >= MostKept)
        {
            _Kept.clear();
        }

        return _Kept.insert_or_assign(key, std::move(value)).first->second;
    }

    /// <summary><paramref name="key"/>'s answer: the one kept, or what <paramref name="read"/> gives now, kept.</summary>
    template <typename Read> const Value& Of(const Key& key, const Read& read)
    {
        const MCOptionalRef<const Value> kept = Find(key);
        return kept.has_value() ? kept->get() : Keep(key, read());
    }

private:
    /// <summary>The most answers kept: past every 'Mech and MechWarrior of the game's files.</summary>
    static constexpr size_t MostKept = 4096;

    /// <summary>The files the answers were read from.</summary>
    struct MCFrom
    {
        uint32_t Switches = 0;
        uint64_t Files = 0;

        bool operator==(const MCFrom&) const = default;
    };

    MCFrom _From;
    std::map<Key, Value, std::less<>> _Kept;
};
