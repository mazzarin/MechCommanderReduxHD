#include "stdafx.h"
#include "platform/MCMemoryRoom.h"
#include "platform/MCFrameLog.h"
#include "platform/MCNeverDestroyed.h"

namespace
{
    /// <summary>
    /// The system asked (none: nothing reported), and the generation of AskAgain readers compare; the machine and card
    /// planned as (-hdmemory, -hdcard; none: the machine's own); the card a reader last read, for the ledger's line; the
    /// readers made, and the newest living one's number (0: none) and device, for DrawnCard.
    /// </summary>
    struct MCRoomState
    {
        std::mutex Lock;
        std::shared_ptr<MCMemoryRoom::MCSystem> System;
        std::atomic<uint64_t> Asked = 0;
        std::optional<uint64_t> MachineBytes;
        std::optional<uint64_t> CardBytes;
        std::optional<MCMemoryRoom::MCCard> LastCard;
        uint64_t Readers = 0;
        uint64_t DrawnReader = 0;
        std::string DrawnDevice;
        /// <summary>
        /// Port-only (FollowMemory): the most the art may take by how the system's memory stands (none: the plan's alone),
        /// how it stood at the last frame, when it falls or grows by its next step, and until when it takes no more, memory
        /// having been low (SettleInterval).
        /// </summary>
        std::optional<uint64_t> ArtMost;
        MCMemoryRoom::MCStanding Stood = MCMemoryRoom::MCStanding::Plenty;
        std::chrono::steady_clock::time_point NextStep;
        std::optional<std::chrono::steady_clock::time_point> SettlesUntil;
        /// <summary>
        /// Port-only: whether the art's room is still what memory being low left of it: from low until it's the plan's again,
        /// or what a system that says what it has to spare then gives.
        /// </summary>
        bool Recovers = false;
    };

    MCRoomState& TheState()
    {
        static MCNeverDestroyed<MCRoomState> state;
        return *state;
    }

    /// <summary>The machine's memory as SDL reports it (in MiB), in bytes; 0 when it can't say.</summary>
    uint64_t SystemMemoryBytes()
    {
        constexpr int BytesPerMibShift = 20;
        const int mib = SDL_GetSystemRAM();
        return mib > 0 ? static_cast<uint64_t>(mib) << BytesPerMibShift : 0;
    }

    std::shared_ptr<MCMemoryRoom::MCSystem> TheSystem()
    {
        MCRoomState& state = TheState();
        std::scoped_lock lock(state.Lock);
        return state.System;
    }

    /// <summary>
    /// <paramref name="card"/>, unless it says it gives the game nothing (DXGI's local budget can read 0): a card the
    /// system can't speak for.
    /// </summary>
    std::optional<MCMemoryRoom::MCCard> Spoken(std::optional<MCMemoryRoom::MCCard> card)
    {
        return card.has_value() && card->Budget > 0 ? card : std::nullopt;
    }
}

uint64_t MCMemoryRoom::MCSystem::TotalBytes()
{
    return SystemMemoryBytes();
}

uint64_t MCMemoryRoom::TotalBytes()
{
    MCRoomState& state = TheState();

    if (std::scoped_lock lock(state.Lock); state.MachineBytes.has_value())
    {
        return *state.MachineBytes;
    }

    const std::shared_ptr<MCSystem> system = TheSystem();
    return system != nullptr ? system->TotalBytes() : SystemMemoryBytes();
}

std::optional<uint64_t> MCMemoryRoom::AvailableBytes()
{
    const std::shared_ptr<MCSystem> system = TheSystem();
    return system != nullptr ? system->AvailableBytes() : std::nullopt;
}

void MCMemoryRoom::SetMachineBytes(std::optional<uint64_t> bytes)
{
    MCRoomState& state = TheState();

    {
        std::scoped_lock lock(state.Lock);
        state.MachineBytes = bytes;
    }

    AskAgain();
}

void MCMemoryRoom::SetCardBytes(std::optional<uint64_t> bytes)
{
    MCRoomState& state = TheState();

    {
        std::scoped_lock lock(state.Lock);
        state.CardBytes = bytes;
        state.LastCard.reset();
    }

    AskAgain();
}

std::string MCMemoryRoom::LedgerLine()
{
    MCRoomState& state = TheState();
    std::optional<MCCard> card;

    {
        std::scoped_lock lock(state.Lock);
        card = state.LastCard;
    }

    const bool shared = !card.has_value() || card->SharesMemory;
    const MCMemoryLedger::MCRoom room{.MachineBytes = TotalBytes(),
                                      .Shared = shared,
                                      .CardBytes = shared ? std::nullopt : std::optional<uint64_t>(card->Budget)};
    const std::shared_ptr<MCSystem> system = TheSystem();
    const std::optional<MCMemoryLedger::MCProcessFigures> process =
        system != nullptr ? system->Process() : std::nullopt;
    return MCMemoryLedger::Line(room, process.value_or(MCMemoryLedger::MCProcessFigures{}));
}

void MCMemoryRoom::SetSystem(std::shared_ptr<MCSystem> system)
{
    MCRoomState& state = TheState();

    {
        std::scoped_lock lock(state.Lock);
        state.System = std::move(system);
        // The card last read was the old system's (MCMemoryRoom::CardRoomNow), as was how its memory stood.
        state.LastCard.reset();
        state.ArtMost.reset();
        state.Stood = MCStanding::Plenty;
        state.SettlesUntil.reset();
        state.Recovers = false;
    }

    AskAgain();
}

void MCMemoryRoom::AskAgain()
{
    ++TheState().Asked;
}

bool MCMemoryRoom::SharesMemory()
{
    MCRoomState& state = TheState();
    std::scoped_lock lock(state.Lock);
    return !state.LastCard.has_value() || state.LastCard->SharesMemory;
}

namespace
{
    /// <summary>
    /// Port-only (SPEC-memory.md's plan): what the ledger counts in the machine's memory (with the GPU's when
    /// <paramref name="shared"/>), as allocated and not yet freed: the HD art's own holders, which the room is for
    /// (<paramref name="art"/>), or everything else.
    /// </summary>
    uint64_t HeldBytes(bool shared, bool art)
    {
        using MCMemoryLedger::MCHolder;
        constexpr std::array ArtHolders{MCHolder::HdFrames,     MCHolder::HdColors, MCHolder::HdFramesLetGo,
                                        MCHolder::HdReadAhead,  MCHolder::HdHold,   MCHolder::HdKeptStreams,
                                        MCHolder::GpuHdPictures};
        uint64_t bytes = 0;

        for (size_t holder = 0; holder < MCMemoryLedger::HolderCount; ++holder)
        {
            const auto named = static_cast<MCHolder>(holder);

            if (std::ranges::contains(ArtHolders, named) != art ||
                (!shared && MCMemoryLedger::SideOf(named) == MCMemoryLedger::MCSide::Gpu))
            {
                continue;
            }

            const MCMemoryLedger::MCFigures figures = MCMemoryLedger::Of(named);
            bytes += static_cast<uint64_t>(std::max<int64_t>(figures.Allocated + figures.Retired, 0));
        }

        return bytes;
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's "When the system says memory is short"): the most the art may take (MCRoomState::ArtMost)
    /// by how the system's memory stands at <paramref name="now"/>, the art taking <paramref name="art"/> bytes: with
    /// plenty, as much more as the system says it has to spare (<paramref name="spare"/>; where it can't say, a step more
    /// each PlentyStepInterval, up to <paramref name="ceiling"/>); between plenty and low, what it takes, or what there is
    /// to spare past it; and low, what the system is short of less (a step where it can't say), again each LowStepInterval,
    /// and left at that for SettleInterval after where the system can say; never less than <paramref name="least"/>. Call
    /// with the state's lock held.
    /// </summary>
    void FollowMemory(MCRoomState& state, MCMemoryRoom::MCStanding standing, std::optional<int64_t> spare, uint64_t art,
                      uint64_t least, uint64_t ceiling, std::chrono::steady_clock::time_point now)
    {
        using MCMemoryRoom::MCStanding;
        const bool changed = standing != state.Stood;
        const uint64_t taken = std::min(state.ArtMost.value_or(art), art);
        const uint64_t more = static_cast<uint64_t>(std::max<int64_t>(spare.value_or(0), 0));
        const uint64_t missing = static_cast<uint64_t>(std::max<int64_t>(-spare.value_or(0), 0));
        const bool settles = spare.has_value() && state.SettlesUntil.has_value() && now < *state.SettlesUntil;
        state.Stood = standing;

        if (settles && standing != MCStanding::Low)
        {
            return;
        }

        switch (standing)
        {
            case MCStanding::Plenty:
            {
                if (spare.has_value())
                {
                    state.ArtMost = std::max(art + more, least);
                    state.Recovers = false;
                }
                else if (state.ArtMost.has_value() && (changed || now >= state.NextStep))
                {
                    state.ArtMost = *state.ArtMost + (changed ? 0 : MCMemoryRoom::LowStepBytes);
                    state.NextStep = now + MCMemoryRoom::PlentyStepInterval;

                    if (*state.ArtMost >= ceiling)
                    {
                        state.ArtMost.reset();
                        state.Recovers = false;
                    }
                }

                break;
            }

            case MCStanding::Between:
            {
                if (changed)
                {
                    state.ArtMost = std::max(taken, least);
                }

                if (more > 0)
                {
                    state.ArtMost = std::max(state.ArtMost.value_or(0), art + more);
                }

                break;
            }

            case MCStanding::Low:
            {
                state.SettlesUntil = now + MCMemoryRoom::SettleInterval;
                state.Recovers = true;

                if (changed || now >= state.NextStep)
                {
                    // What the system is short of now, off what the art takes now: what a fall before this one has yet to
                    // let go of is still in both, and isn't taken off twice.
                    const uint64_t left = missing > 0 ? std::min(taken, art - std::min(art, missing))
                                                      : taken - std::min(taken, MCMemoryRoom::LowStepBytes);
                    state.ArtMost = std::max(left, least);
                    state.NextStep = now + MCMemoryRoom::LowStepInterval;
                }

                break;
            }
        }
    }

    /// <summary>Port-only: the frame log's note of the memory standing otherwise than the frame before.</summary>
    void NoteStanding(MCMemoryRoom::MCStanding standing, uint64_t art, uint64_t most)
    {
        using MCMemoryRoom::MCStanding;
        constexpr double BytesPerMb = 1024.0 * 1024.0;
        const std::string_view says = standing == MCStanding::Plenty ? "plenty"
                                      : standing == MCStanding::Low  ? "low"
                                                                     : "neither plenty nor low";
        MCFrameLog::Note(std::format("memory: {}; the HD art takes {:.1f} MB, its most {:.1f} MB", says,
                                     static_cast<double>(art) / BytesPerMb, static_cast<double>(most) / BytesPerMb));
    }
}

MCMemoryRoom::MCArtRoom MCMemoryRoom::ArtRoom()
{
    const bool shared = SharesMemory();
    const uint64_t fixed = GameItselfBytes + HeldBytes(shared, false);
    const uint64_t ceiling =
        MCMemoryLedger::Ceiling(MCMemoryLedger::MCRoom{.MachineBytes = TotalBytes(), .Shared = shared});
    const uint64_t plan = ceiling > fixed ? ceiling - fixed : 0;
    MCRoomState& state = TheState();
    std::scoped_lock lock(state.Lock);
    const uint64_t most = state.ArtMost.value_or(plan);
    const bool limited = most < plan;
    return MCArtRoom{.Bytes = std::min(plan, most),
                     .Shared = shared,
                     .Limited = limited,
                     .Scarce = limited && (state.Stood != MCStanding::Plenty || state.Recovers)};
}

namespace
{
    /// <summary>
    /// Port-only (20 Nov, the A10's 4 GB card): what a card of its own holds of the game's, at least what the ledger has
    /// on the GPU, less the upload slots. DXGI's usage counted a 2x mission's ground a reading after the game had made it,
    /// and the fill decided on the room it gave. The slots are in the machine's memory: on the A10 DXGI's non-local use
    /// fell by the 128 MB of them let go at a load's end, and its local use didn't.
    /// </summary>
    uint64_t UsedAtLeastLedgers(uint64_t used)
    {
        const MCMemoryLedger::MCFigures gpu = MCMemoryLedger::OfSide(MCMemoryLedger::MCSide::Gpu);
        const MCMemoryLedger::MCFigures slots = MCMemoryLedger::Of(MCMemoryLedger::MCHolder::GpuTransfers);
        const int64_t onCard = gpu.Allocated + gpu.Retired - (slots.Allocated + slots.Retired);
        return std::max(used, static_cast<uint64_t>(std::max<int64_t>(onCard, 0)));
    }
}

std::optional<uint64_t> MCMemoryRoom::CardRoomNow(uint64_t held)
{
    MCRoomState& state = TheState();
    std::scoped_lock lock(state.Lock);

    if (!state.LastCard.has_value() || state.LastCard->SharesMemory)
    {
        return std::nullopt;
    }

    MCCard card = *state.LastCard;
    card.Used = UsedAtLeastLedgers(card.Used);
    return CardRoom(card, held);
}

uint64_t MCMemoryRoom::CardRoom(const MCCard& card, uint64_t held)
{
    // Port-only (SPEC-memory.md's rule): a card of its own keeps within 90% of what its driver gives the game; on shared
    // memory the plan's share keeps the pictures (MCHdArt::NextFrame), under Metal's working set.
    const uint64_t given = (card.SharesMemory ? card.Budget : MCMemoryLedger::CardCeiling(card.Budget)) + held;
    return given > card.Used ? given - card.Used : 0;
}

std::optional<MCMemoryRoom::MCCard> MCMemoryRoom::DrawnCard()
{
    MCRoomState& state = TheState();
    std::shared_ptr<MCSystem> system;
    std::string device;

    {
        std::scoped_lock lock(state.Lock);

        if (state.DrawnReader == 0)
        {
            return std::nullopt;
        }

        system = state.System;
        device = state.DrawnDevice;
    }

    return system != nullptr ? Spoken(system->Card(device)) : std::nullopt;
}

MCMemoryRoom::MCReader::MCReader(std::string deviceName, MCClock now)
    : _DeviceName(std::move(deviceName)), _Now(std::move(now))
{
    MCRoomState& state = TheState();
    std::scoped_lock lock(state.Lock);
    _Number = ++state.Readers;
    state.DrawnReader = _Number;
    state.DrawnDevice = _DeviceName;
}

MCMemoryRoom::MCReader::~MCReader()
{
    MCRoomState& state = TheState();
    std::scoped_lock lock(state.Lock);

    if (state.DrawnReader == _Number)
    {
        state.DrawnReader = 0;
        state.DrawnDevice.clear();
    }
}

MCMemoryRoom::MCFrameRoom MCMemoryRoom::MCReader::Frame(uint64_t held)
{
    const std::shared_ptr<MCSystem> system = TheSystem();
    MCStanding standing = system != nullptr ? system->Standing() : MCStanding::Plenty;
    const uint64_t asked = TheState().Asked.load();
    const std::chrono::steady_clock::time_point now = _Now();

    if (!_NextRead.has_value() || now >= *_NextRead || asked != _Asked)
    {
        _Asked = asked;
        // A card that says it gives the game nothing is one the system can't speak for: taken as over its budget, every
        // frame would be short and the hold given back.
        _Card = system != nullptr ? Spoken(system->Card(_DeviceName)) : std::nullopt;

        MCRoomState& state = TheState();
        std::scoped_lock lock(state.Lock);

        // -hdcard: a card of the game's own, holding what the system says the game holds on the GPU.
        if (state.CardBytes.has_value())
        {
            _Card = MCCard{.Budget = *state.CardBytes, .Used = _Card.has_value() ? _Card->Used : held};
        }

        state.LastCard = _Card;
        std::optional<MCCard> counted = _Card;

        // Port-only: the room on a card of its own counts at least what the ledger has on the GPU.
        if (counted.has_value() && !counted->SharesMemory)
        {
            counted->Used = UsedAtLeastLedgers(counted->Used);
        }

        _Room = counted.has_value() ? CardRoom(*counted, held) : MostHdBytes;
        _CardShort = _Card.has_value() && _Card->Used > _Card->Budget;
        // Over its budget, asked again by the art's next step: a step may have been enough.
        _NextRead = now + (_CardShort ? std::chrono::steady_clock::duration(LowStepInterval) : CardReadInterval);
    }

    // A card the system can't speak for is taken as sharing the machine's memory, so it follows the memory's signals.
    const bool shares = !_Card.has_value() || _Card->SharesMemory;

    if (shares && _CardShort)
    {
        standing = MCStanding::Low;
    }

    const uint64_t machine = TotalBytes();
    const uint64_t ceiling = MCMemoryLedger::Ceiling(MCMemoryLedger::MCRoom{.MachineBytes = machine, .Shared = shares});
    const std::optional<int64_t> spare = system != nullptr ? system->SpareBytes() : std::nullopt;
    const uint64_t art = HeldBytes(shares, true);
    bool changed = false;
    uint64_t most = 0;

    {
        MCRoomState& state = TheState();
        std::scoped_lock lock(state.Lock);
        changed = standing != state.Stood;
        FollowMemory(state, standing, spare, art, machine / LeastArtShare, ceiling, now);
        most = state.ArtMost.value_or(ceiling);
    }

    if (changed && MCFrameLog::Enabled())
    {
        NoteStanding(standing, art, most);
    }

    return MCFrameRoom{.MemoryShort = standing == MCStanding::Low, .PictureBytes = _Room};
}
