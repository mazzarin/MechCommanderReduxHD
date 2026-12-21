#include "stdafx.h"
#include "iface/MCTacticalInterface.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCCamera.h"
#include "camera/MCMainWindow.h"
#include "gui/MCFloatHelp.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCommandParser.h"
#include "iface/MCFriendlyMechIcon.h"
#include "iface/MCMechBar.h"
#include "iface/MCOrderSink.h"
#include "main/MCMissionGlobals.h"
#include "network/MCMultiPlayer.h"
#include "object/MCForces.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectSystem.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCTacticalMap.h"

// Port-only (Redux HD): what a click on a unit's card or a lance's icon does, and the cursor over a card: the controller's,
// whichever style draws the cards (1998's card and lance icon did it themselves: iface/MCFriendlyMechIcon.cpp,
// iface/MCLanceIcon.cpp).

namespace
{
    /// <summary>
    /// A single-mover order: sent to the server in a multiplayer client, otherwise given to the mover straight away.
    /// </summary>
    void GiveMoverOrder(MCTacticalOrder& order, MCMover& mover)
    {
        MCOrderSink& sink = TacticalInterface()->Orders();

        if (MultiPlayer() != nullptr && MultiPlayer()->IsServer == 0)
        {
            int32_t partId = mover.PartId;
            sink.SendToServer(order, false, std::span(&partId, 1), {}, false);
        }
        else
        {
            sink.Give(mover, order);
        }
    }
}

auto MCTacticalInterface::FocusUnit(std::shared_ptr<MCBaseObject> mover) const -> void
{
    // Port fix: with no active pane the original used the icon itself as the camera, calling its resize (slot 0x20)
    // with the mover pointer.
    std::shared_ptr<MCCamera> camera;

    if (MainHolder()->GetActivePane() != nullptr)
    {
        camera = MainHolder()->GetActivePane()->GetCamera();
    }

    if (camera == nullptr)
    {
        return;
    }

    camera->ChangeTarget(std::move(mover), false);
    FloatingTags[0]->ShowGuiWindow(true);
}

// NOLINTNEXTLINE(readability-make-member-function-const): declared in upstream's MCTacticalInterface.h
auto MCTacticalInterface::ShowUnitData(int32_t partId) -> void
{
    ShowPage(MCTacmapPage::Info);
    SetDataUnit(partId);
}

auto MCTacticalInterface::SetDataUnit(int32_t partId) const -> void
{
    if (const std::shared_ptr<MCTacticalMap> map = TacticalMap(); map != nullptr)
    {
        map->SetID(partId);
        return;
    }

    // Without the tactical map, its rule: only a unit that moves is DATA's, and nothing clears it only while DATA is
    // closed.
    const auto obj = std::static_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(partId));

    if (obj != nullptr ? IsMoverClass(obj->ObjectClass) : _Battle->Page != MCTacmapPage::Info)
    {
        _Battle->DataObject = obj;
    }
}

auto MCTacticalInterface::ClickUnit(int32_t partId, const std::shared_ptr<MCMover>& mover, bool shift,
                                    const std::function<void()>& rehover) -> void
{
    MCTacticalOrder order;
    order.Reset();

    // An attack mode (or aimed shot, which only a mech can take) makes the selection attack this mover.
    MCInterfaceMode mode = CurrentMode();

    if ((IsAttackMode(mode) || IsAimedShot(mode)) && AnySelected(true))
    {
        if (mover->ObjectClass != MCObjectClass::BattleMech && IsAimedShot(mode))
        {
            mode = MCInterfaceMode::AttackOptimalRange;
        }

        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
        order.Target = mover != nullptr ? mover->SharedAs<MCGameObject>() : nullptr;
        order.AttackParams.Type = 1;
        order.AttackParams.Method = 0;
        order.AttackParams.Range = -4;
        order.AttackParams.Pursue = -1;

        // Only the range modes and from-position change the order here (no ammunition conserving, no aimed shot).
        switch (mode)
        {
            case MCInterfaceMode::AttackOptimalRange:
                order.AttackParams.Range = -1;
                break;
            case MCInterfaceMode::AttackLongRange:
                order.AttackParams.Range = 2;
                break;
            case MCInterfaceMode::AttackMediumRange:
                order.AttackParams.Range = 1;
                break;
            case MCInterfaceMode::AttackShortRange:
                order.AttackParams.Range = 0;
                break;
            case MCInterfaceMode::AttackFromPosition:
                order.AttackParams.Pursue = 0;
                break;
            default:
                break;
        }

        CommandParser->SendTacOrder(order, true);
        UpdateInterface();
        return;
    }

    switch (CurrentMode())
    {
        case MCInterfaceMode::None:
        {
            // Select the mover; shift adds it to (or takes it out of) the selection.
            if (!shift)
            {
                DeselectEnemy();
                ClearMechSelection();
                CommandParser->ClearSubjects();

                if (!AnySelected())
                {
                    SetDataUnit(partId);
                }

                SelectMech(partId);
            }
            else
            {
                if (IsSelected(partId))
                {
                    DeselectMech(partId);
                    CommandParser->RemoveSubject(partId);
                    UpdateInterface();
                    return;
                }

                SelectMech(partId);
                DeselectEnemy();
            }

            CommandParser->AddSubject(partId);
            SoundSystem()->PlayInterfaceSample(0x10);
            break;
        }

        case MCInterfaceMode::Eject:
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Eject, 0);
            GiveMoverOrder(order, *mover);
            UpdateInterface();
            return;
        }
        case MCInterfaceMode::Stop:
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::HoldFire, 0);
            GiveMoverOrder(order, *mover);
            UpdateInterface();
            return;
        }
        case MCInterfaceMode::Refit:
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Refit, 0);
            order.Target = mover != nullptr ? mover->SharedAs<MCGameObject>() : nullptr;
            CommandParser->SendTacOrder(order, false);
            UpdateInterface();
            return;
        }
        case MCInterfaceMode::Guard:
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Guard, 0);
            order.Target = mover != nullptr ? mover->SharedAs<MCGameObject>() : nullptr;
            order.MoveParams.WayPath.Mode[0] = 0;
            order.MoveParams.Wait = -1;
            CommandParser->SendTacOrder(order, true);
            UpdateInterface();
            return;
        }
        case MCInterfaceMode::PowerUp:
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::PowerUp, 0);
            GiveMoverOrder(order, *mover);
            UpdateInterface();
            return;
        }
        case MCInterfaceMode::PowerDown:
        {
            order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::PowerDown, 0);
            GiveMoverOrder(order, *mover);
            UpdateInterface();
            return;
        }
        case MCInterfaceMode::LinkLance1:
        case MCInterfaceMode::LinkLance2:
        case MCInterfaceMode::LinkLance3:
        case MCInterfaceMode::LinkLance4:
        {
            // Make the selection the lance, with this mover as its point.
            SoundSystem()->PlayBettySample(5);
            const int32_t groupId = LinkedLance(CurrentMode());

            if (!IsSelected(mover->PartId))
            {
                SelectMech(mover->PartId);
            }

            std::vector<std::shared_ptr<MCMover>> movers(SelectedMovers.size());
            // Port fix: the original leaves the point index unset when no selected button holds this mover.
            int32_t pointIndex = 0;

            for (size_t i = 0; i < SelectedMovers.size(); i++)
            {
                const std::shared_ptr<MCForceUnit> unit = _Battle->FindUnit(SelectedMovers[i]);

                if (unit == nullptr)
                {
                    continue;
                }

                movers[i] = std::static_pointer_cast<MCMover>(LockObject(unit->Mover));
                unit->IsPoint = movers[i] == mover;

                if (unit->IsPoint)
                {
                    pointIndex = static_cast<int32_t>(i);
                }
            }

            SetUnit(groupId, movers, pointIndex);
            PlaceCards();
            SetMode(MCInterfaceMode::None);
            GuiSystem().CursorHidden = false;
            rehover();
            SelectLance(HomeCommander()->GetGroup(groupId));
            CommandParser->AddSubject(HomeCommander()->GetGroup(groupId));
            UpdateInterface();
            return;
        }

        case MCInterfaceMode::Info:
        {
            ShowUnitData(partId);
            UpdateInterface();
            return;
        }
        case MCInterfaceMode::CameraFollow:
            FocusUnit(mover);
            break;
        default:
            break;
    }

    UpdateInterface();
}

auto MCTacticalInterface::HoverUnitCursor(const std::shared_ptr<MCGameObject>& shown)
    -> std::optional<MCInterfaceCursor>
{
    if (!AnySelected())
    {
        return MCInterfaceCursor::Normal;
    }

    // An attack mode with no armed mover selected leaves the cursor as it is.
    auto attackCursor = [this](MCInterfaceCursor attack) -> std::optional<MCInterfaceCursor>
    { return AnySelected(true) ? std::optional(attack) : std::nullopt; };

    const MCInterfaceMode mode = CurrentMode();

    switch (mode)
    {
        case MCInterfaceMode::AttackOptimalRange:
        case MCInterfaceMode::AttackConservingAmmo:
            return attackCursor(MCInterfaceCursor::OptimalRange);
        case MCInterfaceMode::AttackLongRange:
            return attackCursor(MCInterfaceCursor::LongRange);
        case MCInterfaceMode::AttackMediumRange:
            return attackCursor(MCInterfaceCursor::MediumRange);
        case MCInterfaceMode::AttackShortRange:
            return attackCursor(MCInterfaceCursor::ShortRange);
        case MCInterfaceMode::Info:
            return MCInterfaceCursor::Info;
        default:
            break;
    }

    if (mode == MCInterfaceMode::AttackFromPosition || IsAimedShot(mode))
    {
        return attackCursor(MCInterfaceCursor::FromPosition);
    }

    // One selected refit vehicle over a mover needing a refit: the refit mode (a card counts as its unit). Port: a card
    // whose unit is gone has none to refit.
    if (SelectedMovers.size() == 1 && shown != nullptr && static_cast<MCMover&>(*shown).NeedsRefit(0) != 0)
    {
        const auto selected =
            std::static_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(SelectedMovers[0]));

        if (selected != nullptr && selected->ObjectClass == MCObjectClass::GroundVehicle &&
            selected->GetRefitPoints() > 0.0f)
        {
            SetMode(MCInterfaceMode::Refit);
            return MCInterfaceCursor::Refit;
        }
    }

    return MCInterfaceCursor::Normal;
}

auto MCTacticalInterface::EnterCard(const std::shared_ptr<MCGameObject>& shown) -> void
{
    if (const std::optional<MCInterfaceCursor> cursor = HoverUnitCursor(shown); cursor.has_value())
    {
        GuiSystem().SetCurrentCursor(static_cast<MCCursorType>(*cursor));
    }
}

auto MCTacticalInterface::ClickLance(const std::weak_ptr<MCMoverGroup>& lance, bool shift) -> void
{
    // The eject, power down and power up modes go to the whole lance.
    const MCInterfaceMode mode = CurrentMode();

    if (mode == MCInterfaceMode::Eject || mode == MCInterfaceMode::PowerUp || mode == MCInterfaceMode::PowerDown)
    {
        MCTacticalOrderCode code = MCTacticalOrderCode::PowerDown;

        if (mode == MCInterfaceMode::Eject)
        {
            code = MCTacticalOrderCode::Eject;
        }
        else if (mode == MCInterfaceMode::PowerUp)
        {
            code = MCTacticalOrderCode::PowerUp;
        }

        MCTacticalOrder order;
        order.Reset();
        order.Reset(MCOrderOrigin::Player, code, 1);

        // Port fix: a guest's goes to the host's game, as any order of theirs does (the original gave it to the pilots
        // here alone, and the host never heard).
        if (MultiPlayer() != nullptr && MultiPlayer()->IsServer == 0)
        {
            Orders().SendToServer(order, false, {}, std::span(&lance, 1), false);
        }
        else
        {
            Orders().Give(*lance.lock(), order, {});
        }

        UpdateInterface();
        return;
    }

    // Otherwise the click selects the lance; shift adds it to the selection or takes it out.
    if (!shift)
    {
        DeselectEnemy();
        ClearMechSelection();
        CommandParser->ClearSubjects();
        SoundSystem()->PlayInterfaceSample(0x30);
        SelectLance(lance);
        CommandParser->AddSubject(lance);
        UpdateInterface();
        return;
    }

    if (const std::shared_ptr<MCMoverGroup> group = lance.lock(); group != nullptr && IsSelected(*group))
    {
        DeselectLance(group);
        CommandParser->RemoveSubject(*group);
        UpdateInterface();
        return;
    }

    DeselectEnemy();
    SoundSystem()->PlayInterfaceSample(0x30);
    SelectLance(lance);
    CommandParser->AddSubject(lance);
    UpdateInterface();
}
