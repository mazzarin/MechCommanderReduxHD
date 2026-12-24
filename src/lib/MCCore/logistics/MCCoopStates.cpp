#include "stdafx.h"
#include "logistics/MCCoopStates.h"
#include "lib/MCZstd.h"

// xxHash (src/lib/xxHash-0.8.4, BSD), its code inlined here: XXH3.
#define XXH_INLINE_ALL
#include "xxhash.h"

namespace
{
    /// <summary>The digest a change names a state by.</summary>
    uint64_t DigestOf(std::span<const uint8_t> bytes)
    {
        return XXH3_64bits(bytes.data(), bytes.size());
    }

    /// <summary>A part's length before it, as laid out.</summary>
    using MCPartBytes = uint32_t;

    /// <summary>The parts of a save <paramref name="laid"/> holds one after another, each after its length; none when cut short.</summary>
    std::optional<std::vector<std::vector<uint8_t>>> PartsLaid(std::span<const uint8_t> laid)
    {
        std::vector<std::vector<uint8_t>> parts;

        while (!laid.empty())
        {
            MCPartBytes bytes = 0;

            if (laid.size() < sizeof(bytes))
            {
                return std::nullopt;
            }

            std::memcpy(&bytes, laid.data(), sizeof(bytes));
            laid = laid.subspan(sizeof(bytes));

            if (bytes == 0 || bytes > laid.size())
            {
                return std::nullopt;
            }

            parts.emplace_back(laid.begin(), laid.begin() + static_cast<ptrdiff_t>(bytes));
            laid = laid.subspan(bytes);
        }

        return parts;
    }
}

std::expected<std::vector<uint8_t>, std::string> MCCoopLaidOut(const MCCoopUnsaved& unsaved,
                                                               std::span<const uint8_t> image)
{
    const std::expected<std::vector<std::vector<uint8_t>>, std::string> parts = MCCoopImageParts(image);

    if (!parts.has_value())
    {
        return std::unexpected(parts.error());
    }

    std::vector<uint8_t> laid;

    for (const std::vector<uint8_t>& part : *parts)
    {
        const auto bytes = static_cast<MCPartBytes>(part.size());
        const auto length = std::bit_cast<std::array<uint8_t, sizeof(bytes)>>(bytes);
        laid.insert(laid.end(), length.begin(), length.end());
        laid.insert(laid.end(), part.begin(), part.end());
    }

    return MCCoopStateImage(unsaved, laid);
}

std::expected<std::vector<uint8_t>, std::string> MCCoopStateOf(std::span<const uint8_t> laid)
{
    const std::optional<MCCoopSeatState> state = MCReadCoopState(laid);
    const std::optional<std::vector<std::vector<uint8_t>>> parts =
        state.has_value() ? PartsLaid(state->Image) : std::nullopt;

    if (!parts.has_value())
    {
        return std::unexpected("it isn't a seat's state laid out");
    }

    return MCCoopImageOf(*parts).transform([&state](const std::vector<uint8_t>& image)
                                           { return MCCoopStateImage(state->Unsaved, image); });
}

void MCCoopStates::Begin(std::span<const std::vector<uint8_t>> images)
{
    _Told.clear();
    std::ranges::transform(images, std::back_inserter(_Told),
                           [](const std::vector<uint8_t>& image) { return MCTold{.Image = image}; });
}

std::optional<MCCoopSeatChange> MCCoopStates::Tell(size_t seat, const MCCoopUnsaved& unsaved,
                                                   std::span<const uint8_t> image)
{
    std::expected<std::vector<uint8_t>, std::string> laid = MCCoopLaidOut(unsaved, image);

    if (!laid.has_value())
    {
        SDL_Log("Co-op: seat %zu's state is sent whole: %s", seat, laid.error().c_str());
        return std::nullopt;
    }

    const std::expected<std::span<const uint8_t>, std::string> last = Last(seat);
    const uint64_t base = last.has_value() ? DigestOf(*last) : 0;
    std::expected<std::vector<uint8_t>, std::string> packed =
        last.and_then([&laid](std::span<const uint8_t> before) { return MCZstd::PackChange(*laid, before); });
    const auto size = static_cast<uint32_t>(laid->size());

    // (Told whole or not, it's the last told.)
    if (seat >= _Told.size())
    {
        _Told.resize(seat + 1);
    }

    _Told[seat] = {.Laid = std::move(*laid)};

    if (!packed.has_value())
    {
        SDL_Log("Co-op: seat %zu's state is sent whole: %s", seat, packed.error().c_str());
        return std::nullopt;
    }

    return MCCoopSeatChange{
        .Base = base, .Made = DigestOf(MCCoopStateImage(unsaved, image)), .Size = size, .Packed = std::move(*packed)};
}

std::expected<std::vector<uint8_t>, std::string> MCCoopStates::Take(size_t seat, const MCCoopSeatChange& change)
{
    const std::expected<std::span<const uint8_t>, std::string> last = Last(seat);

    if (!last.has_value())
    {
        return std::unexpected(last.error());
    }

    if (DigestOf(*last) != change.Base)
    {
        return std::unexpected("the state it changes isn't the last this game holds");
    }

    std::expected<std::vector<uint8_t>, std::string> laid = MCZstd::UnpackChange(change.Packed, change.Size, *last);

    if (!laid.has_value())
    {
        return std::unexpected(std::move(laid.error()));
    }

    std::expected<std::vector<uint8_t>, std::string> state = MCCoopStateOf(*laid);

    if (state.has_value() && DigestOf(*state) != change.Made)
    {
        return std::unexpected("the state it makes isn't the host's");
    }

    if (state.has_value())
    {
        _Told[seat] = {.Laid = std::move(*laid)};
    }

    return state;
}

void MCCoopStates::Hold(size_t seat, std::span<const uint8_t> state)
{
    if (seat >= _Told.size())
    {
        _Told.resize(seat + 1);
    }

    // (One that doesn't read is refused where it's taken too: the next change finds no state to change, and asks.)
    _Told[seat] = {};
    const std::optional<MCCoopSeatState> read = MCReadCoopState(state);

    if (std::expected<std::vector<uint8_t>, std::string> laid =
            read.has_value() ? MCCoopLaidOut(read->Unsaved, read->Image) : std::unexpected(std::string("cut short"));
        laid.has_value())
    {
        _Told[seat].Laid = std::move(*laid);
    }
    else
    {
        SDL_Log("Co-op: seat %zu's state isn't one to change: %s", seat, laid.error().c_str());
    }
}

std::expected<std::span<const uint8_t>, std::string> MCCoopStates::Last(size_t seat)
{
    if (seat >= _Told.size())
    {
        return std::unexpected("no state of it told yet");
    }

    MCTold& told = _Told[seat];

    if (told.Laid.empty())
    {
        std::expected<std::vector<uint8_t>, std::string> laid = MCCoopLaidOut({}, told.Image);

        if (!laid.has_value())
        {
            return std::unexpected(std::move(laid.error()));
        }

        told = {.Laid = std::move(*laid)};
    }

    return std::span<const uint8_t>(told.Laid);
}
