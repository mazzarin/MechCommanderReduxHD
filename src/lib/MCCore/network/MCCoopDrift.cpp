#include "stdafx.h"
#include "network/MCCoopDrift.h"
#include "lib/MCFatal.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerMessages.h"
#include "object/MCElemental.h"
#include "object/MCGroundVehicle.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectType.h"
#include "object/MCSensorSystem.h"
#include "object/MCTrain.h"
#include "object/MCTrainCar.h"
#include "sound/MCRadio.h"

#include <algorithm>
#include <cmath>

// xxHash, header-only: its functions inline in this file alone.
#define XXH_INLINE_ALL
#include "xxhash.h"

namespace
{
    /// <summary>A game object's status (MCGameObject::Status) as the mover sets it.</summary>
    enum MoverStatus : int32_t
    {
        Normal = 0,
        Disabled = 1,
        Destroyed = 2,
        StartingUp = 3,
        ShuttingDown = 4,
        Shut = 5,
    };

    /// <summary>The cause a resend's disabling or destruction gives the pilot's alarm: none of the game's own.</summary>
    constexpr uint32_t ResentCause = 0;
    /// <summary>A mover's engine not counting down to blowing (MCMover::EngineBlowTime's own).</summary>
    constexpr float NoEngineBlow = -1.0f;

    /// <summary>The status co-op compares for <paramref name="status"/>, a mover's.</summary>
    MCCoopStatus CoopStatusOf(int32_t status)
    {
        switch (status)
        {
            case Disabled:
                return MCCoopStatus::Disabled;
            case Destroyed:
                return MCCoopStatus::Destroyed;
            case ShuttingDown:
            case Shut:
                return MCCoopStatus::ShutDown;
            default:
                return MCCoopStatus::Running;
        }
    }

    /// <summary>
    /// The one location a state gives an Elemental, which has no body or armor locations of its own: its damage state
    /// says whether it rides in its carrier (<see cref="InCarrier"/>), its internal structure is its health.
    /// </summary>
    constexpr size_t ElementalLocations = 1;
    /// <summary>The Elemental's location's damage state while it rides in its carrier.</summary>
    constexpr uint8_t InCarrier = 1;

    /// <summary>
    /// The locations a train car's state has (MCCoopStateOf): its flags and the damage it has left, and the damage it has
    /// taken.
    /// </summary>
    constexpr size_t CarLocations = 2;

    /// <summary>How many body locations a state gives <paramref name="mover"/>.</summary>
    size_t LocationsOf(const MCMover& mover)
    {
        return mover.ObjectClass == MCObjectClass::Elemental ? ElementalLocations : mover.Body.size();
    }

    /// <summary>
    /// Sets an Elemental as <paramref name="state"/> has it: its health, out of its carrier where the host's is, and
    /// its death where the host's is dead (as its last hit kills it: MCElemental::Incapacitate).
    /// </summary>
    void SetElementalState(MCElemental& elemental, const MCCoopUnitState& state)
    {
        elemental.CurHealth = static_cast<int32_t>(state.Internal.front());

        if (elemental.InTransport() != 0 && state.DamageStates.front() != InCarrier)
        {
            elemental.LeaveCarrier(elemental.GetPosition());
        }

        if (state.Status >= MCCoopStatus::Disabled && CoopStatusOf(elemental.Status) < MCCoopStatus::Disabled)
        {
            elemental.Incapacitate();
        }
    }

    /// <summary>
    /// Whether a pilot's status (MCMechWarrior::Status) has him in his unit: normal, or 1, as MCBattleMech::HandleEjection
    /// takes it (not withdrawn, ejected or dead).
    /// </summary>
    bool PilotAboard(int32_t status)
    {
        return status == 0 || status == 1;
    }

    /// <summary>
    /// Brings back <paramref name="mover"/>, which this game disabled and the host's has running or shut down (a hit that
    /// landed twice here: the 6 Dec review's c9-6), from what its disabling took from it here: its status (running; the
    /// host's shutdown follows), its fall (it stands up as it moves on), its engine's countdown (the host's runs, so its
    /// engine does), its sensors, a vehicle's smoke, and its pilot back in it with his radio where the host's is in his.
    /// The state gives the rest: its body, armor and pilot's status and wounds.
    /// </summary>
    void Revive(MCMover& mover, const MCCoopUnitState& state)
    {
        mover.Status = Normal;
        mover.DisableThisFrame = false;
        mover.EngineBlowTime = NoEngineBlow;

        if (const std::shared_ptr<MCSensorSystem> sensors = mover.SensorSystem.lock(); sensors != nullptr)
        {
            sensors->SetTeam(mover.GetTeam());
        }

        if (mover.ObjectClass == MCObjectClass::GroundVehicle)
        {
            static_cast<MCGroundVehicle&>(mover).Smoke.reset();
        }

        const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();

        if (pilot != nullptr && PilotAboard(state.PilotStatus))
        {
            mover.EjectOrderGiven = 0;

            if (const std::shared_ptr<MCRadio> radio = pilot->Radio.lock(); radio != nullptr)
            {
                radio->Enabled = true;
            }
        }
    }

    /// <summary>
    /// Blows <paramref name="mover"/> apart as the host's game did, by its type's own (its wreck, explosion and crater, its
    /// pilot told): a guest's game leaves that to the host's (MCMover::FollowsHost). One on its way out isn't any more
    /// (OB-324). Set bare where the type doesn't.
    /// </summary>
    void Destroy(MCMover& mover)
    {
        mover.Withdrawing = false;
        mover.ObjType->HandleDestruction(mover, ResentCause);

        if (mover.IsDestroyed() == 0)
        {
            mover.Status = Destroyed;
        }
    }

    /// <summary>Appends <paramref name="state"/> as a resend carries it (its index first).</summary>
    void AppendState(std::vector<uint8_t>& bytes, const MCCoopUnitState& state)
    {
        AppendLinkupMessage(bytes, state.Index);
        AppendLinkupMessage(bytes, state.Status);
        AppendLinkupMessage(bytes, state.Exists);
        AppendLinkupMessage(bytes, state.Awake);
        AppendLinkupMessage(bytes, state.Alignment);
        AppendLinkupMessage(bytes, state.PilotStatus);
        AppendLinkupMessage(bytes, state.PilotWounds);
        AppendLinkupMessage(bytes, static_cast<uint8_t>(state.DamageStates.size()));
        AppendLinkupMessage(bytes, static_cast<uint8_t>(state.Armor.size()));
        AppendLinkupMessage(bytes, static_cast<uint8_t>(state.Place.size()));

        for (size_t i = 0; i < state.DamageStates.size(); i++)
        {
            AppendLinkupMessage(bytes, state.DamageStates[i]);
            AppendLinkupMessage(bytes, state.Internal[i]);
        }

        for (const float armor : state.Armor)
        {
            AppendLinkupMessage(bytes, armor);
        }

        for (const float value : state.Place)
        {
            AppendLinkupMessage(bytes, value);
        }
    }

    /// <summary>Reads <paramref name="count"/> finite floats at <paramref name="at"/> into <paramref name="values"/>.</summary>
    bool ReadFloats(std::span<const uint8_t> bytes, size_t& at, uint8_t count, std::vector<float>& values)
    {
        for (uint8_t i = 0; i < count; i++)
        {
            const auto value = ReadNextLinkup<float>(bytes, at);

            if (!value || !std::isfinite(*value))
            {
                return false;
            }

            values.push_back(*value);
        }

        return true;
    }

    /// <summary>Reads a state at <paramref name="at"/>, moving past it; none when malformed.</summary>
    std::optional<MCCoopUnitState> ReadState(std::span<const uint8_t> bytes, size_t& at)
    {
        MCCoopUnitState state;
        const auto index = ReadNextLinkup<uint16_t>(bytes, at);
        const auto status = ReadNextLinkup<MCCoopStatus>(bytes, at);
        const auto exists = ReadNextLinkup<uint8_t>(bytes, at);
        const auto awake = ReadNextLinkup<uint8_t>(bytes, at);
        const auto alignment = ReadNextLinkup<int32_t>(bytes, at);
        const auto pilotStatus = ReadNextLinkup<int32_t>(bytes, at);
        const auto wounds = ReadNextLinkup<float>(bytes, at);
        const auto body = ReadNextLinkup<uint8_t>(bytes, at);
        const auto armor = ReadNextLinkup<uint8_t>(bytes, at);
        const auto place = ReadNextLinkup<uint8_t>(bytes, at);

        // The wounds' test also refuses a value that isn't a number.
        if (!index || !status || !exists || !awake || !alignment || !pilotStatus || !wounds || !body || !armor ||
            !place || *status > MCCoopStatus::Destroyed || !(*wounds >= 0.0f && *wounds <= MCCoopMostWounds) ||
            *body > MCCoopMaxLocations || *armor > MCCoopMaxLocations || *place > MCCoopMaxPlace)
        {
            return std::nullopt;
        }

        state = {.Index = *index,
                 .Status = *status,
                 .Exists = *exists,
                 .Awake = *awake,
                 .Alignment = *alignment,
                 .PilotStatus = *pilotStatus,
                 .PilotWounds = *wounds};

        for (uint8_t i = 0; i < *body; i++)
        {
            const auto damage = ReadNextLinkup<uint8_t>(bytes, at);
            const auto internal = ReadNextLinkup<float>(bytes, at);

            if (!damage || !internal || !std::isfinite(*internal))
            {
                return std::nullopt;
            }

            state.DamageStates.push_back(*damage);
            state.Internal.push_back(*internal);
        }

        if (!ReadFloats(bytes, at, *armor, state.Armor) || !ReadFloats(bytes, at, *place, state.Place))
        {
            return std::nullopt;
        }

        return state;
    }

    /// <summary>
    /// Messages of a head <typeparamref name="Head"/> (made by <paramref name="head"/> from its first item's place and
    /// count), each holding as many of <paramref name="items"/> as fit a message (<paramref name="append"/> writing one);
    /// one with none for no items.
    /// </summary>
    template <typename Head, typename Item, typename MakeHead, typename Append>
    std::vector<std::vector<uint8_t>> Paged(std::span<const Item> items, MakeHead head, Append append)
    {
        std::vector<std::vector<uint8_t>> messages;
        size_t first = 0;

        do
        {
            std::vector<uint8_t> body;
            size_t count = 0;

            for (; first + count < items.size(); count++)
            {
                std::vector<uint8_t> item;
                append(item, items[first + count]);

                if (sizeof(Head) + body.size() + item.size() > MCMultiPlayer::MaxWireMessage)
                {
                    break;
                }

                body.insert(body.end(), item.begin(), item.end());
            }

            Assert(count > 0 || items.empty(), 0, " MCCoopDrift: an item longer than a message carries ");
            std::vector<uint8_t> bytes;
            AppendLinkupMessage(bytes, head(first, count));
            bytes.insert(bytes.end(), body.begin(), body.end());
            messages.push_back(std::move(bytes));
            first += count;
        } while (first < items.size());

        return messages;
    }
}

std::string MCCoopDescribe(const MCCoopUnitState& state)
{
    std::string text = std::format("unit {}: status {}, exists {}, awake {}, side {}, pilot {} ({} wounds); body",
                                   state.Index, static_cast<int32_t>(state.Status), state.Exists, state.Awake,
                                   state.Alignment, state.PilotStatus, state.PilotWounds);

    for (size_t i = 0; i < state.DamageStates.size(); i++)
    {
        text += std::format(" {}/{}", state.DamageStates[i], state.Internal[i]);
    }

    text += "; armor";

    for (const float armor : state.Armor)
    {
        text += std::format(" {}", armor);
    }

    if (!state.Place.empty())
    {
        text += "; place";

        for (const float value : state.Place)
        {
            text += std::format(" {}", value);
        }
    }

    return text;
}

uint32_t MCCoopUnitDigest(const MCCoopUnitState& state)
{
    MCCoopUnitState unindexed = state;
    unindexed.Index = 0;
    unindexed.Place.clear();
    std::vector<uint8_t> bytes;
    AppendState(bytes, unindexed);
    return static_cast<uint32_t>(XXH3_64bits(bytes.data(), bytes.size()));
}

uint64_t MCCoopObjectivesDigest(std::span<const uint32_t> statuses, std::span<const uint32_t> types)
{
    std::vector<uint32_t> words(statuses.begin(), statuses.end());
    words.insert(words.end(), types.begin(), types.end());
    return XXH3_64bits(words.data(), words.size() * sizeof(uint32_t));
}

std::vector<std::vector<uint8_t>> MCCoopDigestMessages(uint64_t objectives, std::span<const uint32_t> units)
{
    return Paged<MCMPCoopDigestMessage>(
        units,
        [objectives](size_t first, size_t count)
        {
            MCMPCoopDigestMessage head;
            head.Header = PlainHeader(MCMPMessageType::CoopDigest);
            head.Objectives = objectives;
            head.First = static_cast<uint16_t>(first);
            head.Count = static_cast<uint16_t>(count);
            return head;
        },
        [](std::vector<uint8_t>& bytes, uint32_t digest) { AppendLinkupMessage(bytes, digest); });
}

std::optional<MCCoopDigest> MCReadCoopDigest(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopDigestMessage))
    {
        return std::nullopt;
    }

    const auto head = ReadLinkupMessage<MCMPCoopDigestMessage>(message);
    MCCoopDigest digest{.Objectives = head.Objectives, .First = head.First};
    size_t at = sizeof(MCMPCoopDigestMessage);

    for (uint16_t i = 0; i < head.Count; i++)
    {
        const std::optional<uint32_t> unit = ReadNextLinkup<uint32_t>(message, at);

        if (!unit.has_value())
        {
            return std::nullopt;
        }

        digest.Units.push_back(*unit);
    }

    return at == message.size() ? std::optional(digest) : std::nullopt;
}

std::vector<std::vector<uint8_t>> MCCoopDriftMessages(const MCCoopDriftReport& report)
{
    return Paged<MCMPCoopDriftMessage>(
        std::span(report.Units),
        [&report](size_t first, size_t count)
        {
            MCMPCoopDriftMessage head;
            head.Header = GuaranteedHeader(MCMPMessageType::CoopDrift);
            // The objectives ride the first message alone.
            head.Objectives = report.Objectives && first == 0 ? 1 : 0;
            head.Count = static_cast<uint16_t>(count);
            return head;
        },
        [](std::vector<uint8_t>& bytes, uint16_t index) { AppendLinkupMessage(bytes, index); });
}

std::optional<MCCoopDriftReport> MCReadCoopDrift(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopDriftMessage))
    {
        return std::nullopt;
    }

    const auto head = ReadLinkupMessage<MCMPCoopDriftMessage>(message);
    MCCoopDriftReport report{.Objectives = head.Objectives != 0};
    size_t at = sizeof(MCMPCoopDriftMessage);

    for (uint16_t i = 0; i < head.Count; i++)
    {
        const std::optional<uint16_t> index = ReadNextLinkup<uint16_t>(message, at);

        if (!index.has_value())
        {
            return std::nullopt;
        }

        report.Units.push_back(*index);
    }

    return at == message.size() ? std::optional(report) : std::nullopt;
}

std::vector<std::vector<uint8_t>> MCCoopUnitMessages(std::span<const MCCoopUnitState> units)
{
    return Paged<MCMPCoopUnitsMessage>(
        units,
        [](size_t, size_t count)
        {
            MCMPCoopUnitsMessage head;
            head.Header = GuaranteedHeader(MCMPMessageType::CoopUnits);
            head.Count = static_cast<uint16_t>(count);
            return head;
        },
        AppendState);
}

std::optional<std::vector<MCCoopUnitState>> MCReadCoopUnits(std::span<const uint8_t> message)
{
    if (message.size() < sizeof(MCMPCoopUnitsMessage))
    {
        return std::nullopt;
    }

    const auto head = ReadLinkupMessage<MCMPCoopUnitsMessage>(message);
    std::vector<MCCoopUnitState> units;
    size_t at = sizeof(MCMPCoopUnitsMessage);

    for (uint16_t i = 0; i < head.Count; i++)
    {
        std::optional<MCCoopUnitState> state = ReadState(message, at);

        if (!state.has_value())
        {
            return std::nullopt;
        }

        units.push_back(std::move(*state));
    }

    return at == message.size() ? std::optional(units) : std::nullopt;
}

MCCoopUnitState MCCoopStateOf(MCMover& mover, uint16_t index)
{
    MCCoopUnitState state{.Index = index,
                          .Status = CoopStatusOf(mover.Status),
                          .Exists = static_cast<uint8_t>(mover.GetExists() != 0),
                          .Awake = static_cast<uint8_t>(mover.GetAwake() != 0),
                          .Alignment = mover.GetAlignment()};

    if (const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot(); pilot != nullptr)
    {
        state.PilotStatus = pilot->Status;
        state.PilotWounds = pilot->Wounds;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): an Elemental's one location.
    if (mover.ObjectClass == MCObjectClass::Elemental)
    {
        auto& elemental = static_cast<MCElemental&>(mover);
        state.DamageStates.push_back(elemental.InTransport() != 0 ? InCarrier : 0);
        state.Internal.push_back(static_cast<float>(elemental.CurHealth));
    }

    for (const MCBodyLocation& location : mover.Body)
    {
        state.DamageStates.push_back(location.DamageState);
        state.Internal.push_back(location.CurInternalStructure);
    }

    for (const MCArmorLocation& location : mover.Armor)
    {
        state.Armor.push_back(location.CurArmor);
    }

    return state;
}

bool MCCoopSetState(MCMover& mover, const MCCoopUnitState& state)
{
    if (state.DamageStates.size() != LocationsOf(mover) || state.Internal.size() != LocationsOf(mover) ||
        state.Armor.size() != mover.Armor.size())
    {
        return false;
    }

    // The host's unit withdrew at its way out (SPEC-coop.md, "The script"): this one leaves with it, as a withdrawal.
    if (const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();
        pilot != nullptr && state.PilotStatus == MCMechWarrior::WithdrawnStatus &&
        pilot->Status != MCMechWarrior::WithdrawnStatus && mover.IsDestroyed() == 0)
    {
        mover.WithdrawAsHost();
    }

    if (mover.ObjectClass == MCObjectClass::Elemental)
    {
        SetElementalState(static_cast<MCElemental&>(mover), state);
    }

    MCCoopStatus status = CoopStatusOf(mover.Status);

    // Disabled here and living on the host's game: brought back first, then shut down where the host's is.
    if (state.Status < MCCoopStatus::Disabled && status == MCCoopStatus::Disabled)
    {
        Revive(mover, state);
        status = MCCoopStatus::Running;
    }

    if (state.Status >= MCCoopStatus::Disabled && status < MCCoopStatus::Disabled)
    {
        mover.Disable(ResentCause);
    }
    else if (state.Status == MCCoopStatus::ShutDown && status == MCCoopStatus::Running)
    {
        mover.ShutDown();
    }
    else if (state.Status == MCCoopStatus::Running && status == MCCoopStatus::ShutDown)
    {
        mover.StartUp();
    }

    if (state.Status == MCCoopStatus::Destroyed && mover.IsDestroyed() == 0)
    {
        Destroy(mover);
    }

    mover.SetExists(state.Exists);

    // The flag alone: waking a unit powers it up when it's shut down (MCMover::SetAwake), which would start every
    // shut-down unit the host's resend names (6 Dec's sweep: 5-5's ambushers, running on the guests at the end), and
    // one the host's has awake and shut down; its running or not is the status's, set above.
    mover.SetAwakeFlag(state.Awake != 0);

    mover.SetAlignment(state.Alignment);

    if (const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot(); pilot != nullptr)
    {
        pilot->Status = state.PilotStatus;
        pilot->Wounds = state.PilotWounds;
    }

    for (size_t i = 0; i < mover.Body.size(); i++)
    {
        mover.Body[i].DamageState = state.DamageStates[i];
        mover.Body[i].CurInternalStructure = state.Internal[i];
    }

    for (size_t i = 0; i < mover.Armor.size(); i++)
    {
        mover.Armor[i].CurArmor = state.Armor[i];
    }

    return true;
}

MCCoopUnitState MCCoopStateOf(MCTrainCar& car, uint16_t index)
{
    const auto flags =
        static_cast<uint8_t>((car.Derailed ? MCCoopCarDerailed : 0) | (car.Wrecked ? MCCoopCarWrecked : 0));
    const std::shared_ptr<MCTrain> train = car.Train.lock();
    const MCVector3D position = car.GetPosition();
    MCCoopUnitState state{.Index = index,
                          .Status = car.IsDestroyed() != 0 ? MCCoopStatus::Destroyed : MCCoopStatus::Running,
                          .Exists = static_cast<uint8_t>(car.GetExists() != 0),
                          .Awake = static_cast<uint8_t>(car.GetAwake() != 0),
                          .Alignment = car.GetAlignment(),
                          .DamageStates = {flags, 0},
                          .Internal = {car.Damage, car.DamageTaken}};
    state.Place.resize(MCCoopMaxPlace);
    state.Place[static_cast<size_t>(MCCoopPlace::X)] = position.X;
    state.Place[static_cast<size_t>(MCCoopPlace::Y)] = position.Y;
    state.Place[static_cast<size_t>(MCCoopPlace::Z)] = position.Z;
    state.Place[static_cast<size_t>(MCCoopPlace::Speed)] = train != nullptr ? train->Speed : 0.0f;
    state.Place[static_cast<size_t>(MCCoopPlace::DesiredSpeed)] = train != nullptr ? train->DesiredSpeed : 0.0f;
    return state;
}

bool MCCoopSetState(MCTrainCar& car, const MCCoopUnitState& state)
{
    if (state.DamageStates.size() != CarLocations || state.Internal.size() != CarLocations || !state.Armor.empty() ||
        state.Place.size() != MCCoopMaxPlace)
    {
        return false;
    }

    const auto place = [&state](MCCoopPlace value) { return state.Place[static_cast<size_t>(value)]; };
    const uint8_t flags = state.DamageStates.front();
    const bool derailed = (flags & MCCoopCarDerailed) != 0;

    // Where the host's is first, so it leaves the rails there; a car off them on the host's game is in a train of its
    // own, whose speeds aren't its old train's, and moves alone (the cars ahead of it on the host's ran on). A place
    // that would take a car of its train off the map is refused whole: the guest's train, its cells' locks and the rest
    // of its state as they were.
    const MCVector3D position(place(MCCoopPlace::X), place(MCCoopPlace::Y), place(MCCoopPlace::Z));
    std::optional<std::pair<float, float>> speeds;

    if (!derailed)
    {
        speeds.emplace(place(MCCoopPlace::Speed), place(MCCoopPlace::DesiredSpeed));
    }

    if (!car.TakeHostPlace(position, speeds))
    {
        return false;
    }

    if (derailed)
    {
        car.DerailAsHost();
    }

    if (state.Status == MCCoopStatus::Destroyed)
    {
        car.DestroyAsHost();
    }

    if ((flags & MCCoopCarWrecked) != 0)
    {
        car.WreckAsHost();
    }

    car.Damage = state.Internal.front();
    car.DamageTaken = state.Internal.back();
    car.SetExists(state.Exists);
    car.SetAwake(state.Awake);

    // Only a change: a car's side sets its sensor contact again.
    if (car.GetAlignment() != state.Alignment)
    {
        car.SetAlignment(state.Alignment);
    }

    return true;
}
