#pragma once

#include "platform/MCMemoryRoom.h"

#include <functional>

/// <summary>
/// A stand-in for what the platform says the HD art frames may take (platform/MCMemoryRoom.h): how memory stands, what
/// the system has to spare and the card's budget, as the test sets them. The game's use of the card is <see cref="Rest"/> plus what
/// <see cref="Held"/> says the HD pictures hold when asked (the renderer's, in a game), as a real card counts them.
/// </summary>
class MCFakeMemorySystem final : public MCMemoryRoom::MCSystem
{
public:
    MCMemoryRoom::MCStanding Stands = MCMemoryRoom::MCStanding::Plenty;
    /// <summary>What the system says it has to spare, or under 0 is short of (none: it can't say).</summary>
    std::optional<int64_t> Spare;
    /// <summary>The machine's memory it says is available (none: it can't say).</summary>
    std::optional<uint64_t> Available;
    /// <summary>Whether the system can say anything of the card; its budget, and the game's use there besides HD.</summary>
    bool Reports = true;
    uint64_t Budget = 0;
    uint64_t Rest = 0;
    bool SharesMemory = false;
    /// <summary>The card's own memory, where the system says it (Windows').</summary>
    std::optional<uint64_t> OwnBytes;
    std::function<uint64_t()> Held = [] { return uint64_t{0}; };
    /// <summary>How many times the card was asked, and the name it was asked by last.</summary>
    int CardReads = 0;
    std::string AskedName;
    /// <summary>The machine's memory the system reports (16 GB unless the test says).</summary>
    uint64_t Total = uint64_t{16} << 30;

    MCMemoryRoom::MCStanding Standing() override { return Stands; }

    std::optional<int64_t> SpareBytes() override { return Spare; }

    std::optional<uint64_t> AvailableBytes() override { return Available; }

    uint64_t TotalBytes() override { return Total; }

    std::optional<MCMemoryRoom::MCCard> Card(std::string_view deviceName) override
    {
        ++CardReads;
        AskedName = std::string(deviceName);

        if (!Reports)
        {
            return std::nullopt;
        }

        return MCMemoryRoom::MCCard{
            .Budget = Budget, .Used = Rest + Held(), .SharesMemory = SharesMemory, .OwnBytes = OwnBytes};
    }
};

/// <summary>The clock a test moves for a MCMemoryRoom::MCReader's.</summary>
struct MCTestClock
{
    std::chrono::steady_clock::time_point Now{};

    MCMemoryRoom::MCReader::MCClock Reads()
    {
        return [this] { return Now; };
    }
};

/// <summary>Sets <paramref name="system"/> as the platform's while it lives, and none again however the test ends.</summary>
class MCFakeMemoryScope
{
public:
    explicit MCFakeMemoryScope(std::shared_ptr<MCFakeMemorySystem> system)
    {
        MCMemoryRoom::SetSystem(std::move(system));
    }

    ~MCFakeMemoryScope() { MCMemoryRoom::SetSystem(nullptr); }
    MCFakeMemoryScope(const MCFakeMemoryScope&) = delete;
    MCFakeMemoryScope& operator=(const MCFakeMemoryScope&) = delete;
};
