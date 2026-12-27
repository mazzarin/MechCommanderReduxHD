#include "stdafx.h"
#include "network/MCCoopSeatMessages.h"
#include "lib/MCFatal.h"
#include "lib/MCRandomId.h"
#include "lib/MCSha256.h"
#include "logistics/MCMechBay.h"
#include "main/MCFanCampaign.h"
#include "network/MCCoopDrift.h"
#include "network/MCMultiPlayer.h"
#include "network/MCNameFilter.h"

#include <algorithm>
#include <utility>

namespace
{
    /// <summary>
    /// Whether each of <paramref name="values"/> has its place in the list as its number: 0, 1, 2 and on, none twice.
    /// </summary>
    template <typename T, size_t Count> consteval bool NumberedInOrder(const std::array<T, Count>& values)
    {
        for (size_t number = 0; number < Count; number++)
        {
            if (static_cast<size_t>(std::to_underlying(values[number])) != number)
            {
                return false;
            }
        }

        return true;
    }

    // What co-op sends as a number, each in its number's place, as released builds read it: a new one goes last in its
    // list, and nothing in a list moves or goes.
    constexpr auto Ops = std::to_array<MCCoopOp>({
        MCCoopOp::BuyMechs,    MCCoopOp::BuyVehicles,     MCCoopOp::BuyParts,    MCCoopOp::HirePilot,
        MCCoopOp::SellMech,    MCCoopOp::SellVehicle,     MCCoopOp::SellParts,   MCCoopOp::FirePilot,
        MCCoopOp::JoinForce,   MCCoopOp::LeaveForce,      MCCoopOp::BoardPilot,  MCCoopOp::PilotOut,
        MCCoopOp::RepairMech,  MCCoopOp::RepairForce,     MCCoopOp::MoveKnob,    MCCoopOp::RefitMech,
        MCCoopOp::RefitForce,  MCCoopOp::FitPart,         MCCoopOp::TakeOutPart, MCCoopOp::MovePilot,
        MCCoopOp::RefitSpares, MCCoopOp::StripUnrepaired, MCCoopOp::SaveTaken,   MCCoopOp::StateWanted,
        MCCoopOp::Borrow,      MCCoopOp::PayBack,         MCCoopOp::Lease,       MCCoopOp::ReturnLease,
    });
    static_assert(NumberedInOrder(Ops), "a co-op order's number changed: other builds read it as another order");
    static_assert(Ops.size() == MCCoopOps, "a new co-op order goes last in MCCoopOp and in this list");
    static_assert(NumberedInOrder(std::to_array({MCCoopAnswer::None, MCCoopAnswer::Done, MCCoopAnswer::NotThere,
                                                 MCCoopAnswer::Refused})),
                  "an answer's number changed: other builds read it as another");
    static_assert(NumberedInOrder(std::to_array({MCCoopCopyKept::KeptOrHeldBack, MCCoopCopyKept::NotKept})),
                  "what became of a guest's copy changed its number: other builds read it as another");
    static_assert(NumberedInOrder(std::to_array({MCCoopUnitKind::Mech, MCCoopUnitKind::Vehicle})),
                  "a kind of unit's number changed: other builds read it as another");
    static_assert(NumberedInOrder(std::to_array({MCCoopBayList::Force, MCCoopBayList::Spare})),
                  "a 'Mech bay list's number changed: other builds read it as another");
    static_assert(NumberedInOrder(std::to_array({MCMechBay::MCKnob::Armor, MCMechBay::MCKnob::Internal,
                                                 MCMechBay::MCKnob::Engine})),
                  "a repair knob's number changed: other builds read it as another");
    static_assert(NumberedInOrder(std::to_array({MCCoopStatus::Running, MCCoopStatus::ShutDown, MCCoopStatus::Disabled,
                                                 MCCoopStatus::Destroyed})),
                  "a unit status's number changed: other builds read it as another");
    static_assert(NumberedInOrder(std::to_array({MCCoopPlace::X, MCCoopPlace::Y, MCCoopPlace::Z, MCCoopPlace::Speed,
                                                 MCCoopPlace::DesiredSpeed, MCCoopPlace::Count})),
                  "a train car's place changed its order: other builds read it as another");

    /// <summary>The control character after the printable ASCII ones (DEL); those before it are below the space.</summary>
    constexpr unsigned char DeleteCharacter = 0x7f;

    /// <summary>The most of one thing an order counts: 1998's purchase dialog's (MCStore::MostInADeal).</summary>
    constexpr int16_t MostOrderCount = 199;

    /// <summary><paramref name="id"/> as a message carries it: its digits, or zeros for none.</summary>
    MCMPCoopId WireId(std::string_view id)
    {
        Assert(id.empty() || MCIsRandomId(id), 0, " MCCoopSeatMessages: an id that isn't one ");
        MCMPCoopId wire{};

        if (MCIsRandomId(id))
        {
            std::ranges::copy(id, wire.begin());
        }

        return wire;
    }

    /// <summary>The id a message carries: none for zeros; refused (none at all) when it's neither zeros nor an id.</summary>
    std::optional<std::string> IdOf(const MCMPCoopId& wire)
    {
        if (std::ranges::all_of(wire, [](char c) { return c == 0; }))
        {
            return std::string();
        }

        std::string id(wire.begin(), wire.end());
        return MCIsRandomId(id) ? std::optional(std::move(id)) : std::nullopt;
    }

    static_assert(std::is_same_v<MCMPCoopKey, MCSha256::MCDigest>, "a seat's key is spelled as a SHA-256 hash is");

    /// <summary><paramref name="key"/> (MCCoopIsKey's, or none) as a message carries it: its bytes, or zeros for none.</summary>
    MCMPCoopKey WireKey(std::string_view key)
    {
        Assert(key.empty() || MCCoopIsKey(key), 0, " MCCoopSeatMessages: a key that isn't one ");
        return MCCoopIsKey(key) ? MCSha256::FromHex(key).value_or(MCMPCoopKey{}) : MCMPCoopKey{};
    }

    /// <summary>The key a message carries, spelled as MCCoopIsKey's: empty for zeros.</summary>
    std::string KeyOf(const MCMPCoopKey& wire)
    {
        return std::ranges::all_of(wire, [](uint8_t byte) { return byte == 0; }) ? std::string() : MCSha256::Hex(wire);
    }

    /// <summary><paramref name="name"/> cut to MCCoopMostName bytes (at a character's start, UTF-8's).</summary>
    std::string_view CutName(std::string_view name)
    {
        constexpr unsigned char continuationMask = 0xc0;
        constexpr unsigned char continuationBits = 0x80;

        if (name.size() <= MCCoopMostName)
        {
            return name;
        }

        size_t cut = MCCoopMostName;

        while (cut > 0 && (static_cast<unsigned char>(name[cut]) & continuationMask) == continuationBits)
        {
            cut--;
        }

        return name.substr(0, cut);
    }

    /// <summary>Appends <paramref name="text"/>'s bytes.</summary>
    void AppendText(std::vector<uint8_t>& bytes, std::string_view text)
    {
        bytes.insert(bytes.end(), text.begin(), text.end());
    }

    /// <summary>
    /// The <paramref name="length"/> bytes at <paramref name="at"/> as a name a save holds, moving past them; none when
    /// short or not such a name.
    /// </summary>
    std::optional<std::string> ReadName(std::span<const uint8_t> bytes, size_t& at, size_t length)
    {
        if (at > bytes.size() || bytes.size() - at < length)
        {
            return std::nullopt;
        }

        std::string name(reinterpret_cast<const char*>(bytes.data() + at), length);
        at += length;
        return MCCoopNameHolds(name) ? std::optional(std::move(name)) : std::nullopt;
    }

    /// <summary>Whether <paramref name="type"/> carries a co-op image's pieces.</summary>
    bool CarriesImage(MCMPMessageType type)
    {
        return type == MCMPMessageType::CoopSave || type == MCMPMessageType::CoopSeatState ||
               type == MCMPMessageType::CoopSeatChange;
    }

    static_assert(std::tuple_size_v<decltype(MCMPCoopUnsavedMech::Armor)> == MCLogMech::NumArmorLocations &&
                      std::tuple_size_v<decltype(MCMPCoopUnsavedMech::Internals)> == MCLogMech::NumBodyLocations,
                  "a 'Mech's locations as a seat state carries them aren't the 'Mech's");

    /// <summary>A repair slider's place, on its track (what another machine sent may not be).</summary>
    int32_t OnTrack(int16_t place)
    {
        return std::clamp<int32_t>(place, MCMechBay::KnobLeft, MCMechBay::KnobRight);
    }

    /// <summary>The most bytes of an image one message carries.</summary>
    constexpr size_t PieceBytes = MCMultiPlayer::MaxWireMessage - sizeof(MCMPCoopImageMessage);
}

bool MCCoopIsKey(std::string_view key)
{
    constexpr size_t keyDigits = 2 * std::tuple_size_v<MCMPCoopKey>;
    return key.size() == keyDigits &&
           std::ranges::all_of(key, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool MCCoopNameHolds(std::string_view name)
{
    return name.size() <= MCCoopMostName && std::ranges::all_of(name,
                                                                [](char c)
                                                                {
                                                                    const auto byte = static_cast<unsigned char>(c);
                                                                    return c != '"' && byte >= ' ' &&
                                                                           byte != DeleteCharacter;
                                                                });
}

std::vector<uint8_t> MCCoopSeatMessage(const MCCoopSeatAsk& ask)
{
    const std::string_view name = CutName(ask.Name);
    MCMPCoopSeatMessage head;
    head.Header = GuaranteedHeader(MCMPMessageType::CoopSeat);
    head.Key = WireKey(ask.Key);
    head.Signature = ask.Signature;
    head.NameLength = static_cast<uint8_t>(name.size());
    std::vector<uint8_t> bytes;
    AppendLinkupMessage(bytes, head);
    AppendText(bytes, name);
    return bytes;
}

std::optional<MCCoopSeatAsk> MCReadCoopSeat(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopSeatMessage))
    {
        return std::nullopt;
    }

    const auto head = ReadLinkupMessage<MCMPCoopSeatMessage>(message);
    std::string key = KeyOf(head.Key);
    size_t at = sizeof(MCMPCoopSeatMessage);
    std::optional<std::string> name = ReadName(message, at, head.NameLength);

    // A guest has a key.
    if (key.empty() || !name.has_value() || at != message.size())
    {
        return std::nullopt;
    }

    // Port-only (Redux HD): the player's name checked here (ReadName reads 'Mechs' and pilots' too).
    return MCCoopSeatAsk{.Key = std::move(key), .Signature = head.Signature, .Name = MCNameFilter::PlayerName(*name)};
}

std::vector<uint8_t> MCCoopSeatsMessage(const MCCoopSeatTable& table)
{
    Assert(table.Rows.size() <= MCCoopMostSeats, static_cast<int32_t>(table.Rows.size()),
           " MCCoopSeatMessages: a table of more seats than a campaign has ");
    const size_t rows = std::min(table.Rows.size(), MCCoopMostSeats);
    MCMPCoopSeatsMessage head;
    head.Header = GuaranteedHeader(MCMPMessageType::CoopSeats);
    head.CampaignId = WireId(table.CampaignId);
    head.Nonce = WireId(table.Nonce);
    head.HostKey = WireKey(table.HostKey);
    head.HostSignature = table.HostSignature;
    head.Serial = table.Serial;
    head.CopyPlayer = table.CopyPlayer;
    head.CopySaved = table.CopySaved;
    head.Mission = table.Mission;
    head.Difficulty = table.Difficulty;
    head.Planet = table.Planet;

    if (table.Opening.has_value())
    {
        head.HasOpening = 1;
        head.OpeningMechs = table.Opening->Mechs;
        head.OpeningPilots = table.Opening->Pilots;
        head.OpeningPoints = table.Opening->Points;
    }

    head.Count = static_cast<uint8_t>(rows);
    std::vector<uint8_t> bytes;
    AppendLinkupMessage(bytes, head);

    for (const MCCoopSeatRow& row : std::span(table.Rows).first(rows))
    {
        const std::string_view name = CutName(row.Name);
        MCMPCoopSeatsEntry entry;
        entry.Player = row.Player;
        entry.Present = row.Present ? 1 : 0;
        entry.NameLength = static_cast<uint8_t>(name.size());
        entry.Mechs = row.Stock.Mechs;
        entry.Pilots = row.Stock.Pilots;
        entry.Points = row.Stock.Points;
        AppendLinkupMessage(bytes, entry);
        AppendText(bytes, name);
    }

    if (table.Package.has_value())
    {
        MCMPCoopSeatsPackage package;
        package.Key = table.Package->Key;
        package.IdLength = static_cast<uint8_t>(table.Package->Id.size());
        AppendLinkupMessage(bytes, package);
        AppendText(bytes, table.Package->Id);
    }

    return bytes;
}

std::optional<MCCoopSeatTable> MCReadCoopSeats(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopSeatsMessage))
    {
        return std::nullopt;
    }

    const auto head = ReadLinkupMessage<MCMPCoopSeatsMessage>(message);
    std::optional<std::string> id = IdOf(head.CampaignId);
    std::optional<std::string> nonce = IdOf(head.Nonce);
    std::string hostKey = KeyOf(head.HostKey);

    // A table names its campaign, and its room's nonce and host.
    if (!id.has_value() || id->empty() || !nonce.has_value() || nonce->empty() || hostKey.empty() ||
        head.Count > MCCoopMostSeats || head.Difficulty >= MCCoopDifficulties || head.Planet >= MCCoopPlanets ||
        head.HasOpening > 1)
    {
        return std::nullopt;
    }

    MCCoopSeatTable table{.CampaignId = std::move(*id),
                          .Nonce = std::move(*nonce),
                          .HostKey = std::move(hostKey),
                          .HostSignature = head.HostSignature,
                          .Serial = head.Serial,
                          .CopyPlayer = head.CopyPlayer,
                          .CopySaved = head.CopySaved,
                          .Planet = head.Planet,
                          .Mission = head.Mission,
                          .Difficulty = head.Difficulty};

    if (head.HasOpening != 0)
    {
        table.Opening =
            MCCoopStock{.Mechs = head.OpeningMechs, .Pilots = head.OpeningPilots, .Points = head.OpeningPoints};
    }

    size_t at = sizeof(MCMPCoopSeatsMessage);

    for (uint8_t row = 0; row < head.Count; row++)
    {
        const std::optional<MCMPCoopSeatsEntry> entry = ReadNextLinkup<MCMPCoopSeatsEntry>(message, at);

        if (!entry.has_value() || entry->Present > 1)
        {
            return std::nullopt;
        }

        std::optional<std::string> name = ReadName(message, at, entry->NameLength);

        if (!name.has_value())
        {
            return std::nullopt;
        }

        table.Rows.push_back({.Name = MCNameFilter::PlayerName(*name),
                              .Player = entry->Player,
                              .Present = entry->Present != 0,
                              .Stock = {.Mechs = entry->Mechs, .Pilots = entry->Pilots, .Points = entry->Points}});
    }

    if (at == message.size())
    {
        return table;
    }

    const std::optional<MCMPCoopSeatsPackage> package = ReadNextLinkup<MCMPCoopSeatsPackage>(message, at);

    if (!package.has_value() || message.size() - at != package->IdLength)
    {
        return std::nullopt;
    }

    const std::span<const uint8_t> idBytes = message.subspan(at);
    std::string packageId(idBytes.begin(), idBytes.end());

    if (!MCFanCampaign::IsId(packageId))
    {
        return std::nullopt;
    }

    table.Package = MCCoopPackage{.Id = std::move(packageId), .Key = package->Key};
    return table;
}

std::vector<uint8_t> MCCoopResultsMessage(const MCCoopResults& results)
{
    Assert(results.Shares.size() <= MCCoopMostSeats && results.Pilots.size() <= MCCoopMostGains,
           static_cast<int32_t>(results.Pilots.size()), " MCCoopSeatMessages: results of more than a mission has ");
    const size_t seats = std::min(results.Shares.size(), MCCoopMostSeats);
    const size_t pilots = std::min(results.Pilots.size(), MCCoopMostGains);
    MCMPCoopResultsMessage head;
    head.Header = GuaranteedHeader(MCMPMessageType::CoopResults);
    head.Seats = static_cast<uint8_t>(seats);
    head.Pilots = static_cast<uint8_t>(pilots);
    std::vector<uint8_t> bytes;
    AppendLinkupMessage(bytes, head);

    for (const int32_t share : std::span(results.Shares).first(seats))
    {
        AppendLinkupMessage(bytes, share);
    }

    for (const MCCoopGains& gains : std::span(results.Pilots).first(pilots))
    {
        AppendLinkupMessage(bytes, MCMPCoopGainsEntry{.Fielded = gains.Fielded,
                                                      .Before = gains.Before,
                                                      .After = gains.After,
                                                      .OldRank = gains.OldRank,
                                                      .Rank = gains.Rank});
    }

    return bytes;
}

std::optional<MCCoopResults> MCReadCoopResults(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopResultsMessage))
    {
        return std::nullopt;
    }

    const auto head = ReadLinkupMessage<MCMPCoopResultsMessage>(message);

    if (head.Seats > MCCoopMostSeats)
    {
        return std::nullopt;
    }

    MCCoopResults results;
    size_t at = sizeof(MCMPCoopResultsMessage);

    for (uint8_t seat = 0; seat < head.Seats; seat++)
    {
        const std::optional<int32_t> share = ReadNextLinkup<int32_t>(message, at);

        if (!share.has_value())
        {
            return std::nullopt;
        }

        results.Shares.push_back(*share);
    }

    constexpr auto HighestRank = static_cast<uint8_t>(MCPilotRank::Elite);

    for (uint8_t pilot = 0; pilot < head.Pilots; pilot++)
    {
        const std::optional<MCMPCoopGainsEntry> entry = ReadNextLinkup<MCMPCoopGainsEntry>(message, at);

        if (!entry.has_value() || entry->OldRank > HighestRank || entry->Rank > HighestRank)
        {
            return std::nullopt;
        }

        results.Pilots.push_back(MCCoopGains{.Fielded = entry->Fielded,
                                             .Before = entry->Before,
                                             .After = entry->After,
                                             .OldRank = entry->OldRank,
                                             .Rank = entry->Rank});
    }

    return at == message.size() ? std::optional(std::move(results)) : std::nullopt;
}

std::vector<uint8_t> MCCoopSpoilsMessage(std::span<const MCCoopSpoil> spoils)
{
    const std::span<const MCCoopSpoil> told = spoils.first(std::min(spoils.size(), MCCoopMostSpoils));
    MCMPCoopSpoilsMessage head;
    head.Header = GuaranteedHeader(MCMPMessageType::CoopSpoils);
    head.Count = static_cast<uint16_t>(told.size());
    std::vector<uint8_t> bytes;
    AppendLinkupMessage(bytes, head);

    for (const MCCoopSpoil& spoil : told)
    {
        AppendLinkupMessage(
            bytes, MCMPCoopSpoilEntry{
                       .Unit = spoil.Unit, .Count = spoil.Count, .Seat = spoil.Seat, .MasterId = spoil.MasterId});
    }

    return bytes;
}

std::optional<std::vector<MCCoopSpoil>> MCReadCoopSpoils(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopSpoilsMessage))
    {
        return std::nullopt;
    }

    const auto head = ReadLinkupMessage<MCMPCoopSpoilsMessage>(message);
    std::vector<MCCoopSpoil> spoils;
    size_t at = sizeof(MCMPCoopSpoilsMessage);

    for (uint16_t i = 0; i < head.Count; i++)
    {
        const std::optional<MCMPCoopSpoilEntry> entry = ReadNextLinkup<MCMPCoopSpoilEntry>(message, at);

        if (!entry.has_value() || entry->Seat >= MCCoopMostSeats || entry->Count == 0)
        {
            return std::nullopt;
        }

        spoils.push_back(
            {.Seat = entry->Seat, .Unit = entry->Unit, .MasterId = entry->MasterId, .Count = entry->Count});
    }

    return head.Count <= MCCoopMostSpoils && at == message.size() ? std::optional(std::move(spoils)) : std::nullopt;
}

std::vector<std::vector<uint8_t>> MCCoopImageMessages(MCMPMessageType type, const MCCoopImageHead& head,
                                                      std::span<const uint8_t> image)
{
    Assert(CarriesImage(type) && !image.empty() && image.size() <= MCCoopMostImage, static_cast<int32_t>(image.size()),
           " MCCoopSeatMessages: an image no message carries ");
    std::vector<std::vector<uint8_t>> messages;

    if (!CarriesImage(type) || image.empty() || image.size() > MCCoopMostImage)
    {
        return messages;
    }

    for (size_t offset = 0; offset < image.size(); offset += PieceBytes)
    {
        const std::span<const uint8_t> piece = image.subspan(offset, std::min(PieceBytes, image.size() - offset));
        MCMPCoopImageMessage wire;
        wire.Header = GuaranteedHeader(type);
        wire.CampaignId = WireId(head.CampaignId);
        wire.Serial = head.Serial;
        wire.Revision = head.Revision;
        wire.Offset = static_cast<uint32_t>(offset);
        wire.Total = static_cast<uint32_t>(image.size());
        wire.Count = static_cast<uint16_t>(piece.size());
        wire.Order = head.Order;
        wire.Seat = head.Seat;
        wire.Answer = static_cast<uint8_t>(head.Answer);
        wire.Next = head.Next;
        std::vector<uint8_t> bytes;
        AppendLinkupMessage(bytes, wire);
        bytes.insert(bytes.end(), piece.begin(), piece.end());
        messages.push_back(std::move(bytes));
    }

    return messages;
}

std::vector<uint8_t> MCCoopStateImage(const MCCoopUnsaved& unsaved, std::span<const uint8_t> image)
{
    std::vector<uint8_t> bytes;
    AppendLinkupMessage(bytes, MCMPCoopUnsavedCounts{.Mechs = static_cast<uint16_t>(unsaved.Mechs.size()),
                                                     .Vehicles = static_cast<uint16_t>(unsaved.Vehicles.size())});

    for (const MCCoopUnsaved::MCMech& mech : unsaved.Mechs)
    {
        MCMPCoopUnsavedMech wire{.Number = mech.Number,
                                 .Price = mech.Price,
                                 .Rating = mech.Rating,
                                 .EngineHits = mech.Arrived.EngineHits,
                                 .ArmorSlider = static_cast<int16_t>(mech.Sliders.Armor),
                                 .InternalSlider = static_cast<int16_t>(mech.Sliders.Internal),
                                 .EngineSlider = static_cast<int16_t>(mech.Sliders.Engine)};
        // (Each location's points are a byte's, as the 'Mech's are.)
        const auto points = [](int32_t arrived) { return static_cast<uint8_t>(arrived); };
        std::ranges::transform(mech.Arrived.Armor, wire.Armor.begin(), points);
        std::ranges::transform(mech.Arrived.Internals, wire.Internals.begin(), points);
        AppendLinkupMessage(bytes, wire);
    }

    for (const MCCoopUnsaved::MCVehicle& vehicle : unsaved.Vehicles)
    {
        AppendLinkupMessage(bytes, MCMPCoopUnsavedVehicle{.Number = vehicle.Number, .Price = vehicle.Price});
    }

    bytes.insert(bytes.end(), image.begin(), image.end());
    return bytes;
}

std::optional<MCCoopSeatState> MCReadCoopState(std::span<const uint8_t> bytes)
{
    size_t at = 0;
    const std::optional<MCMPCoopUnsavedCounts> counts = ReadNextLinkup<MCMPCoopUnsavedCounts>(bytes, at);

    if (!counts.has_value())
    {
        return std::nullopt;
    }

    MCCoopSeatState state;

    for (uint16_t mech = 0; mech < counts->Mechs; mech++)
    {
        const std::optional<MCMPCoopUnsavedMech> wire = ReadNextLinkup<MCMPCoopUnsavedMech>(bytes, at);

        if (!wire.has_value())
        {
            return std::nullopt;
        }

        MCCoopUnsaved::MCMech& read = state.Unsaved.Mechs.emplace_back();
        read.Number = wire->Number;
        read.Price = wire->Price;
        read.Rating = wire->Rating;
        std::ranges::copy(wire->Armor, read.Arrived.Armor.begin());
        std::ranges::copy(wire->Internals, read.Arrived.Internals.begin());
        read.Arrived.EngineHits = wire->EngineHits;
        read.Sliders = {.Armor = OnTrack(wire->ArmorSlider),
                        .Internal = OnTrack(wire->InternalSlider),
                        .Engine = OnTrack(wire->EngineSlider)};
    }

    for (uint16_t vehicle = 0; vehicle < counts->Vehicles; vehicle++)
    {
        const std::optional<MCMPCoopUnsavedVehicle> wire = ReadNextLinkup<MCMPCoopUnsavedVehicle>(bytes, at);

        if (!wire.has_value())
        {
            return std::nullopt;
        }

        state.Unsaved.Vehicles.push_back({.Number = wire->Number, .Price = wire->Price});
    }

    if (at == bytes.size())
    {
        return std::nullopt;
    }

    state.Image.assign(bytes.begin() + static_cast<ptrdiff_t>(at), bytes.end());
    return state;
}

namespace
{
    /// <summary>A change's lightest drop when its seat has none (MCMPCoopSeatChange::Lightest).</summary>
    constexpr float NoLightest = -1.0f;
}

std::vector<uint8_t> MCCoopChangeImage(const MCCoopSeatChange& change)
{
    std::vector<uint8_t> bytes;
    AppendLinkupMessage(bytes, MCMPCoopSeatChange{.Base = change.Base,
                                                  .Made = change.Made,
                                                  .Size = change.Size,
                                                  .Lightest = change.Lightest.value_or(NoLightest)});
    bytes.insert(bytes.end(), change.Packed.begin(), change.Packed.end());
    return bytes;
}

std::optional<MCCoopSeatChange> MCReadCoopChange(std::span<const uint8_t> bytes)
{
    size_t at = 0;
    const std::optional<MCMPCoopSeatChange> head = ReadNextLinkup<MCMPCoopSeatChange>(bytes, at);

    if (!head.has_value() || at == bytes.size() || head->Size == 0 || head->Size > MCCoopMostLaidOut ||
        !std::isfinite(head->Lightest))
    {
        return std::nullopt;
    }

    const std::span<const uint8_t> packed = bytes.subspan(at);
    return MCCoopSeatChange{.Base = head->Base,
                            .Made = head->Made,
                            .Size = head->Size,
                            .Lightest = head->Lightest < 0.0f ? std::nullopt : std::optional(head->Lightest),
                            .Packed = {packed.begin(), packed.end()}};
}

std::optional<MCCoopImagePiece> MCReadCoopImage(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopImageMessage))
    {
        return std::nullopt;
    }

    const auto wire = ReadLinkupMessage<MCMPCoopImageMessage>(message);
    std::optional<std::string> id = IdOf(wire.CampaignId);

    if (!id.has_value() || id->empty() || wire.Count == 0 || wire.Total == 0 || wire.Total > MCCoopMostImage ||
        wire.Offset >= wire.Total || wire.Total - wire.Offset < wire.Count ||
        message.size() - sizeof(MCMPCoopImageMessage) != wire.Count || wire.Seat >= MCCoopMostSeats ||
        wire.Answer > static_cast<uint8_t>(MCCoopAnswer::Refused))
    {
        return std::nullopt;
    }

    const std::span<const uint8_t> bytes = message.subspan(sizeof(MCMPCoopImageMessage));
    return MCCoopImagePiece{.Head = {.CampaignId = std::move(*id),
                                     .Serial = wire.Serial,
                                     .Revision = wire.Revision,
                                     .Order = wire.Order,
                                     .Seat = wire.Seat,
                                     .Answer = static_cast<MCCoopAnswer>(wire.Answer),
                                     .Next = wire.Next},
                            .Offset = wire.Offset,
                            .Total = wire.Total,
                            .Bytes = std::vector<uint8_t>(bytes.begin(), bytes.end())};
}

MCCoopAssembly::MCTaken MCCoopAssembly::Take(MCCoopImagePiece piece, std::vector<uint8_t>& whole, MCCoopImageHead& head)
{
    if (piece.Offset == 0)
    {
        _Head = std::move(piece.Head);
        _Total = piece.Total;
        _Bytes.clear();
    }
    else if (!_Head.has_value() || piece.Head != *_Head || piece.Total != _Total || piece.Offset != _Bytes.size())
    {
        _Head.reset();
        _Bytes.clear();
        return MCTaken::OutOfOrder;
    }

    _Bytes.insert(_Bytes.end(), piece.Bytes.begin(), piece.Bytes.end());

    if (_Bytes.size() < _Total)
    {
        return MCTaken::More;
    }

    whole = std::move(_Bytes);
    head = std::move(*_Head);
    _Head.reset();
    _Bytes.clear();
    return MCTaken::Whole;
}

std::vector<uint8_t> MCCoopOrderMessage(const MCCoopOrder& order)
{
    const std::string_view name = CutName(order.Name);
    const std::string_view otherName = CutName(order.OtherName);
    MCMPCoopOrderMessage head;
    head.Header = GuaranteedHeader(MCMPMessageType::CoopOrder);
    head.Number = order.Number;
    head.Op = static_cast<uint8_t>(order.Op);
    head.Kind = static_cast<uint8_t>(order.Kind);
    head.Index = order.Index;
    head.Other = order.Other;
    head.Count = order.Count;
    head.Place = static_cast<uint8_t>(order.Place);
    head.Value = order.Value;
    head.Seat = order.Seat;
    head.Unit = order.Unit;
    head.OtherUnit = order.OtherUnit;
    head.First = order.First;
    head.Pilot = order.Pilot;
    head.NameLength = static_cast<uint8_t>(name.size());
    head.OtherNameLength = static_cast<uint8_t>(otherName.size());
    std::vector<uint8_t> bytes;
    AppendLinkupMessage(bytes, head);
    AppendText(bytes, name);
    AppendText(bytes, otherName);
    return bytes;
}

std::optional<MCCoopOrder> MCReadCoopOrder(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopOrderMessage))
    {
        return std::nullopt;
    }

    const auto head = ReadLinkupMessage<MCMPCoopOrderMessage>(message);
    size_t at = sizeof(MCMPCoopOrderMessage);
    std::optional<std::string> name = ReadName(message, at, head.NameLength);
    std::optional<std::string> otherName =
        name.has_value() ? ReadName(message, at, head.OtherNameLength) : std::nullopt;

    if (!name.has_value() || !otherName.has_value() || at != message.size() || head.Number == 0 ||
        head.Op >= MCCoopOps || head.Kind > static_cast<uint8_t>(MCCoopUnitKind::Vehicle) || head.Index < 0 ||
        head.Other < 0 || head.Count < 1 || head.Count > MostOrderCount ||
        head.Place > static_cast<uint8_t>(MCCoopBayList::Spare) || head.Value < 0 || head.Seat >= MCCoopMostSeats)
    {
        return std::nullopt;
    }

    return MCCoopOrder{.Number = head.Number,
                       .Op = static_cast<MCCoopOp>(head.Op),
                       .Kind = static_cast<MCCoopUnitKind>(head.Kind),
                       .Index = head.Index,
                       .Other = head.Other,
                       .Count = head.Count,
                       .Seat = head.Seat,
                       .Unit = head.Unit,
                       .OtherUnit = head.OtherUnit,
                       .First = head.First,
                       .Pilot = head.Pilot,
                       .Name = std::move(*name),
                       .OtherName = std::move(*otherName),
                       .Place = static_cast<MCCoopBayList>(head.Place),
                       .Value = head.Value};
}

namespace
{
    static_assert(sizeof(MCMPCoopTradeMessage) + MCCoopMostTraded * sizeof(MCMPCoopTradedEntry) <=
                      MCMultiPlayer::MaxWireMessage,
                  "a co-op trade of the most things is longer than a message carries");
    static_assert(NumberedInOrder(std::to_array({MCCoopThing::Mech, MCCoopThing::Vehicle, MCCoopThing::MechWarrior,
                                                 MCCoopThing::Part})),
                  "a traded thing's number changed: other builds read it as another");
    static_assert(NumberedInOrder(std::to_array({MCCoopTradeAct::Make, MCCoopTradeAct::Accept, MCCoopTradeAct::Decline,
                                                 MCCoopTradeAct::TakeBack, MCCoopTradeAct::Out, MCCoopTradeAct::Done,
                                                 MCCoopTradeAct::Declined, MCCoopTradeAct::TakenBack,
                                                 MCCoopTradeAct::Off, MCCoopTradeAct::Refused})),
                  "what's said of a trade changed its number: other builds read it as another");

    /// <summary>The message <paramref name="act"/> goes in: a player's word to the host, or the host's to everyone.</summary>
    MCMPMessageType TradeMessageOf(MCCoopTradeAct act)
    {
        return MCCoopTradeAsked(act) ? MCMPMessageType::CoopTradeAsk : MCMPMessageType::CoopTradeTold;
    }

    /// <summary>The next <paramref name="count"/> things of a trade's <paramref name="message"/> from <paramref name="at"/>; none when malformed.</summary>
    std::optional<std::vector<MCCoopTraded>> ReadTraded(std::span<const uint8_t> message, size_t& at, uint8_t count)
    {
        std::vector<MCCoopTraded> things;

        for (uint8_t i = 0; i < count; i++)
        {
            const std::optional<MCMPCoopTradedEntry> entry = ReadNextLinkup<MCMPCoopTradedEntry>(message, at);
            const auto kind = entry.has_value() ? static_cast<MCCoopThing>(entry->Kind) : MCCoopThing::Mech;

            if (!entry.has_value() || kind > MCCoopThing::Part || entry->Count == 0 ||
                (kind == MCCoopThing::Part ? entry->Thing > std::numeric_limits<uint8_t>::max()
                                           : entry->Thing == 0 || entry->Count != 1))
            {
                return std::nullopt;
            }

            things.push_back({.Kind = kind, .Thing = entry->Thing, .Count = entry->Count});
        }

        return things;
    }
}

std::vector<uint8_t> MCCoopTradeMessage(MCCoopTradeAct act, const MCCoopTrade& trade)
{
    const size_t things = trade.Gives.Things.size() + trade.Asks.Things.size();
    Assert(things <= MCCoopMostTraded, static_cast<int32_t>(things),
           " MCCoopSeatMessages: a trade of more things than a message carries ");
    MCMPCoopTradeMessage head;
    head.Header = GuaranteedHeader(TradeMessageOf(act));
    head.Number = trade.Number;
    head.GivesPoints = trade.Gives.Points;
    head.AsksPoints = trade.Asks.Points;
    head.Act = static_cast<uint8_t>(act);
    head.From = trade.From;
    head.To = trade.To;
    head.Gives = static_cast<uint8_t>(trade.Gives.Things.size());
    head.Asks = static_cast<uint8_t>(trade.Asks.Things.size());
    std::vector<uint8_t> bytes;
    AppendLinkupMessage(bytes, head);

    for (const MCCoopTradeSide* side : {&trade.Gives, &trade.Asks})
    {
        for (const MCCoopTraded& thing : side->Things)
        {
            AppendLinkupMessage(bytes, MCMPCoopTradedEntry{.Thing = thing.Thing,
                                                           .Count = thing.Count,
                                                           .Kind = static_cast<uint8_t>(thing.Kind)});
        }
    }

    return bytes;
}

std::optional<std::pair<MCCoopTradeAct, MCCoopTrade>> MCReadCoopTrade(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopTradeMessage))
    {
        return std::nullopt;
    }

    const auto head = ReadLinkupMessage<MCMPCoopTradeMessage>(message);
    const auto act = static_cast<MCCoopTradeAct>(head.Act);

    if (act > MCCoopTradeAct::Refused ||
        (head.Header & FIMSG_TYPE_MASK) != static_cast<uint16_t>(TradeMessageOf(act)) || head.Number == 0 ||
        head.GivesPoints < 0 || head.AsksPoints < 0 || head.From >= MCCoopMostSeats || head.To >= MCCoopMostSeats ||
        head.From == head.To || size_t{head.Gives} + head.Asks > MCCoopMostTraded)
    {
        return std::nullopt;
    }

    size_t at = sizeof(MCMPCoopTradeMessage);
    std::optional<std::vector<MCCoopTraded>> gives = ReadTraded(message, at, head.Gives);
    std::optional<std::vector<MCCoopTraded>> asks =
        gives.has_value() ? ReadTraded(message, at, head.Asks) : std::nullopt;

    if (!asks.has_value() || at != message.size())
    {
        return std::nullopt;
    }

    return std::pair(act, MCCoopTrade{.Number = head.Number,
                                      .From = head.From,
                                      .To = head.To,
                                      .Gives = {.Things = std::move(*gives), .Points = head.GivesPoints},
                                      .Asks = {.Things = std::move(*asks), .Points = head.AsksPoints}});
}
