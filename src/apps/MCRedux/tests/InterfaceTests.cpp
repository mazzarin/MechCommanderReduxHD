#include "stdafx.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "abl/MCAblEffects.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCCamera.h"
#include "camera/MCMainWindow.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCommandParser.h"
#include "iface/MCJumpRing.h"
#include "iface/MCKeyBindings.h"
#include "iface/MCMechBar.h"
#include "iface/MCOrderSink.h"
#include "iface/MCTacticalInterface.h"
#include "main/MCGameContext.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCForces.h"
#include "object/MCGroundVehicle.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectType.h"
#include "platform/MCDisplay.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCSpriteManager.h"
#include "terrain/MCTerrain.h"

#include <numbers>
#include <set>

// The tactical interface (iface/): the command parser's subject limits, the mover ranking, and, on a booted mission,
// the key bindings, the click orders, the selection and the cursor the mouse state picks.

namespace
{
    /// <summary>An order the interface gave, as the recording sink saw it.</summary>
    struct MCRecordedOrder
    {
        /// <summary>The mover's part id, or the lance's id for a lance order.</summary>
        int32_t Subject = 0;
        bool ToLance = false;
        bool Queued = false;
        MCTacticalOrder Order;
    };

    /// <summary>An order sink that records the orders instead of giving them.</summary>
    class MCRecordingOrderSink final : public MCOrderSink
    {
    public:
        void Give(MCMover& mover, MCTacticalOrder& order) override
        {
            Orders.push_back({mover.PartId, false, false, order});
        }

        void Give(MCMoverGroup& group, MCTacticalOrder& order, std::span<const MCVector3D>) override
        {
            Orders.push_back({group.GetId(), true, false, order});
        }

        void Queue(MCMover& mover, MCTacticalOrder& order) override
        {
            Orders.push_back({mover.PartId, false, true, order});
        }

        void SendToServer(MCTacticalOrder&, bool, std::span<int32_t> moverParts,
                          std::span<const std::weak_ptr<MCMoverGroup>>, bool) override
        {
            ServerOrders++;
            ServerParts.assign(moverParts.begin(), moverParts.end());
        }

        std::vector<MCRecordedOrder> Orders;
        int32_t ServerOrders = 0;
        /// <summary>The part ids of the movers the last order sent to the server was for.</summary>
        std::vector<int32_t> ServerParts;
    };

    /// <summary>Sends the interface a key going down (type 9) or up (type 8).</summary>
    void SendKey(int16_t scanCode, uint32_t modifiers = 0, bool down = true)
    {
        MCGuiEvent event;
        event.Clear();
        event.Type = down ? 9 : 8;
        event.ScanCode = scanCode;
        event.ShiftKey = (modifiers & KeyShift) != 0 ? 1 : 0;
        event.CtrlKey = (modifiers & KeyCtrl) != 0 ? 1 : 0;
        event.AltKey = (modifiers & KeyAlt) != 0 ? 1 : 0;
        TacticalInterface()->HandleEvent(event);
    }

    /// <summary>The middle of the main view, in screen coordinates.</summary>
    std::pair<int32_t, int32_t> ViewCentre()
    {
        std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
        return {pane->GlobalX() + pane->Width() / 2, pane->GlobalY() + pane->Height() / 2};
    }

    /// <summary>A left click (down, then up) on the main view at (<paramref name="x"/>, <paramref name="y"/>).</summary>
    void Click(int32_t x, int32_t y, bool shift = false)
    {
        for (const int32_t type : {1, 4})
        {
            MCGuiEvent event;
            event.Clear();
            event.Type = type;
            event.X = x;
            event.Y = y;
            event.ShiftKey = shift ? 1 : 0;
            event.Target = MainHolder()->GetActivePane();
            TacticalInterface()->HandleEvent(event);
        }
    }

    /// <summary>Selects every active mover on the mech bar, as a shift-click on each does.</summary>
    std::vector<int32_t> SelectWholeForce()
    {
        std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
        iface->ClearMechSelection();
        std::vector<int32_t> selected;

        for (const std::shared_ptr<MCFriendlyMechIcon>& button : iface->MechBar->Buttons())
        {
            if (button->Unit->Active)
            {
                iface->SelectMech(button->PartId);
                iface->CommandParser->AddSubject(button->PartId);
                selected.push_back(button->PartId);
            }
        }

        return selected;
    }

    /// <summary>The orders recorded for movers (not lances), by part id, all with <paramref name="code"/>.</summary>
    std::vector<int32_t> OrderedMovers(const MCRecordingOrderSink& sink, MCTacticalOrderCode code)
    {
        std::vector<int32_t> movers;

        for (const MCRecordedOrder& recorded : sink.Orders)
        {
            if (!recorded.ToLance && recorded.Order.Code == code)
            {
                movers.push_back(recorded.Subject);
            }
        }

        std::ranges::sort(movers);
        return movers;
    }
}

TEST_CASE("iface: the parser orders twelve movers and all four lances (OB-068)")
{
    MCTacticalInterface iface;
    MCCommandParser parser(iface);

    for (int32_t partId = 100; partId < 111; partId++)
    {
        CHECK(parser.AddSubject(partId));
    }

    // A mover already there is not added twice; a thirteenth is refused (the full check comes first).
    CHECK(parser.AddSubject(105));
    CHECK_EQ(parser.Subjects.size(), size_t{11});
    CHECK(parser.AddSubject(111));
    CHECK_EQ(parser.Subjects.size(), size_t{12});
    CHECK(!parser.AddSubject(112));
    CHECK(!parser.IsSubject(112));

    const std::array lances = {std::make_shared<MCMoverGroup>(0), std::make_shared<MCMoverGroup>(1),
                               std::make_shared<MCMoverGroup>(2), std::make_shared<MCMoverGroup>(3)};
    CHECK(parser.AddSubject(lances[0]));
    CHECK(parser.AddSubject(lances[1]));
    CHECK(parser.AddSubject(lances[2]));
    // OB-068 (fixed): the original refused the fourth, though the commander has four.
    CHECK(parser.AddSubject(lances[3]));
    CHECK(parser.IsSubject(*lances[2]));
    CHECK(parser.IsSubject(*lances[3]));

    // One already there is not added twice.
    CHECK(parser.AddSubject(lances[0]));
    CHECK_EQ(parser.GroupSubjects.size(), lances.size());

    parser.RemoveSubject(*lances[0]);
    CHECK(!parser.IsSubject(*lances[0]));
    CHECK_EQ(parser.GroupSubjects.size(), size_t{3});

    parser.ClearSubjects();
    CHECK(parser.Subjects.empty());
    CHECK(parser.GroupSubjects.empty());
}

TEST_CASE("iface: movers rank nearest first; equal distances keep the original qsort's order")
{
    CHECK((RankByDistance(std::vector<float>{5.0f, 1.0f, 3.0f}) == std::vector<size_t>{1, 2, 0}));

    // The Visual C++ 6 qsort sorts a short run by moving the largest (the first of equals) to the end: three equal
    // distances come out as 1, 2, 0.
    CHECK((RankByDistance(std::vector<float>{2.0f, 2.0f, 2.0f}) == std::vector<size_t>{1, 2, 0}));

    // A missing mover's distance (nearly FLT_MAX) ranks it last.
    const float missing = std::bit_cast<float>(0x7f7fc99eu);
    CHECK((RankByDistance(std::vector<float>{missing, 10.0f, 4.0f}) == std::vector<size_t>{2, 1, 0}));
    CHECK(RankByDistance({}).empty());
}

TEST_CASE("iface: the aimed shots aim at the body locations their keys show")
{
    // The keypad's layout over a mech: 8 head, 7/9 left/right torso, 5 centre torso, 4/6 arms, 1/3 legs.
    CHECK_EQ(AimedLocation(MCInterfaceMode::AimHead), 0);
    CHECK_EQ(AimedLocation(MCInterfaceMode::AimCenterTorso), 1);
    CHECK_EQ(AimedLocation(MCInterfaceMode::AimLeftTorso), 2);
    CHECK_EQ(AimedLocation(MCInterfaceMode::AimRightTorso), 3);
    CHECK_EQ(AimedLocation(MCInterfaceMode::AimLeftArm), 4);
    CHECK_EQ(AimedLocation(MCInterfaceMode::AimRightArm), 5);
    CHECK_EQ(AimedLocation(MCInterfaceMode::AimLeftLeg), 6);
    CHECK_EQ(AimedLocation(MCInterfaceMode::AimRightLeg), 7);
    CHECK(IsAttackMode(MCInterfaceMode::AttackConservingAmmo));
    CHECK(!IsAttackMode(MCInterfaceMode::Jump));
    CHECK(IsLanceLink(MCInterfaceMode::LinkLance3));
    CHECK_EQ(LinkedLance(MCInterfaceMode::LinkLance3), 2);
}

/// <summary>
/// Each key of the default bindings picks the mode its help text names, and the order keys order the selection at
/// once: backspace stops, page up and page down power up and down.
/// </summary>
TEST_CASE_ISOLATED("game: the default keys pick their modes and the order keys order the selection")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    const auto sinkPin = std::make_shared<MCRecordingOrderSink>();
    MCRecordingOrderSink& sink = *sinkPin;
    iface->SetOrderSink(sinkPin);
    std::vector<int32_t> force = SelectWholeForce();
    std::ranges::sort(force);
    REQUIRE(!force.empty());
    REQUIRE(iface->AnySelected(true));

    struct MCModeBinding
    {
        std::string_view Name;
        int16_t ScanCode;
        uint32_t Modifiers;
        MCInterfaceMode Mode;
    };

    const MCModeBinding bindings[] = {
        {"home ejects", 0x147, 0, MCInterfaceMode::Eject},
        {"space runs", 0x39, 0, MCInterfaceMode::Run},
        {"ctrl+space runs", 0x39, KeyCtrl, MCInterfaceMode::Run},
        {"O attacks from the optimal range", 0x18, 0, MCInterfaceMode::AttackOptimalRange},
        {"L attacks from long range", 0x26, 0, MCInterfaceMode::AttackLongRange},
        {"M attacks from medium range", 0x32, 0, MCInterfaceMode::AttackMediumRange},
        {"S attacks from short range", 0x1f, 0, MCInterfaceMode::AttackShortRange},
        {"C attacks from position", 0x2e, 0, MCInterfaceMode::AttackFromPosition},
        {"A attacks conserving ammunition", 0x1e, 0, MCInterfaceMode::AttackConservingAmmo},
        {"J jumps", 0x24, 0, MCInterfaceMode::Jump},
        {"G guards", 0x22, 0, MCInterfaceMode::Guard},
        {"keypad 8 aims at the head", 0x48, 0, MCInterfaceMode::AimHead},
        {"keypad 7 aims at the left torso", 0x47, 0, MCInterfaceMode::AimLeftTorso},
        {"keypad 9 aims at the right torso", 0x49, 0, MCInterfaceMode::AimRightTorso},
        {"keypad 5 aims at the centre torso", 0x4c, 0, MCInterfaceMode::AimCenterTorso},
        {"keypad 4 aims at the left arm", 0x4b, 0, MCInterfaceMode::AimLeftArm},
        {"keypad 6 aims at the right arm", 0x4d, 0, MCInterfaceMode::AimRightArm},
        {"keypad 1 aims at the left leg", 0x4f, 0, MCInterfaceMode::AimLeftLeg},
        {"keypad 3 aims at the right leg", 0x51, 0, MCInterfaceMode::AimRightLeg},
        {"I shows info", 0x17, 0, MCInterfaceMode::Info},
        {"T follows with the camera", 0x14, 0, MCInterfaceMode::CameraFollow},
    };

    for (const MCModeBinding& binding : bindings)
    {
        MCTest::Scope scope(binding.Name);
        iface->SetMode(MCInterfaceMode::None);
        SendKey(binding.ScanCode, binding.Modifiers);
        CHECK_EQ(static_cast<int32_t>(iface->CurrentMode()), static_cast<int32_t>(binding.Mode));
    }

    CHECK(sink.Orders.empty());

    // The order keys: the mode, and the order to every selected mover now.
    struct MCOrderBinding
    {
        std::string_view Name;
        int16_t ScanCode;
        MCInterfaceMode Mode;
        MCTacticalOrderCode Code;
    };

    const MCOrderBinding orderKeys[] = {
        {"backspace stops", 0xe, MCInterfaceMode::Stop, MCTacticalOrderCode::Stop},
        {"page up powers up", 0x149, MCInterfaceMode::PowerUp, MCTacticalOrderCode::PowerUp},
        {"page down powers down", 0x151, MCInterfaceMode::PowerDown, MCTacticalOrderCode::PowerDown},
    };

    for (const MCOrderBinding& binding : orderKeys)
    {
        MCTest::Scope scope(binding.Name);
        sink.Orders.clear();
        SendKey(binding.ScanCode);
        CHECK_EQ(static_cast<int32_t>(iface->CurrentMode()), static_cast<int32_t>(binding.Mode));
        CHECK(OrderedMovers(sink, binding.Code) == force);
        CHECK_EQ(sink.Orders.size(), force.size());
    }

    // F9 held makes the next click a forced order; let go, it doesn't. Releasing a key off the map also ends the mode.
    SendKey(0x43);
    CHECK(iface->ForcingOrder);
    SendKey(0x43, 0, false);
    CHECK(!iface->ForcingOrder);
    CHECK(iface->CurrentMode() == MCInterfaceMode::None);

    // With nothing selected the attack keys pick nothing, and the order keys order nobody.
    iface->ClearMechSelection();
    iface->SetMode(MCInterfaceMode::None);
    sink.Orders.clear();
    SendKey(0x26);
    CHECK(iface->CurrentMode() == MCInterfaceMode::None);
    SendKey(0xe);
    CHECK(iface->CurrentMode() == MCInterfaceMode::Stop);
    CHECK(sink.Orders.empty());

    iface->SetOrderSink(nullptr);
}

/// <summary>
/// Port: the keys the player bound on the CONTROLS screen are the ones a mission listens to (the scenario takes them
/// when it starts, TakePlayerKeys). Jump on K and guard on shift+J: K jumps, J (no longer a key) does nothing,
/// shift+J guards; the salvage page keeps the key it was given instead of the multiplayer swap's.
/// </summary>
TEST_CASE_ISOLATED("game: a mission takes the keys the player bound")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    CHECK_EQ(iface->Key(MCKeyCommand::Jump), MCKeyBindings::Defaults()[static_cast<size_t>(MCKeyCommand::Jump)]);
    MCKeyBindings::MCKeyTable keys = MCKeyBindings::Defaults();
    MCKeyBindings::Bind(keys, MCKeyCommand::Jump, 0x25);
    MCKeyBindings::Bind(keys, MCKeyCommand::Guard, 0x24 | KeyShift);
    MCKeyBindings::Bind(keys, MCKeyCommand::SalvagePage, 0x2f | KeyAlt);
    MCKeyBindings::SetPlayer(keys);
    iface->TakePlayerKeys();
    CHECK_EQ(iface->Key(MCKeyCommand::Jump), 0x25u);
    CHECK_EQ(iface->Key(MCKeyCommand::SalvagePage), 0x2fu | KeyAlt);
    SelectWholeForce();

    iface->SetMode(MCInterfaceMode::None);
    SendKey(0x25);
    CHECK(iface->CurrentMode() == MCInterfaceMode::Jump);
    SendKey(0x25, 0, false);

    iface->SetMode(MCInterfaceMode::None);
    SendKey(0x24);
    CHECK(iface->CurrentMode() == MCInterfaceMode::None);
    SendKey(0x24, 0, false);

    SendKey(0x24, KeyShift);
    CHECK(iface->CurrentMode() == MCInterfaceMode::Guard);
    SendKey(0x24, KeyShift, false);

    MCKeyBindings::SetPlayer(MCKeyBindings::Defaults());
}

/// <summary>
/// Port: with the CONTROLS screen's LAPTOP keys, a mission aims with shift and the letters (the keypad's 3x3 shape),
/// powers up and down with P and shift+P, ejects with shift+E, and forces a run with R held and a jump with H held;
/// the keypad aims no more.
/// </summary>
TEST_CASE_ISOLATED("game: the LAPTOP keys aim, power, eject and force a run or a jump")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    const auto sinkPin = std::make_shared<MCRecordingOrderSink>();
    MCRecordingOrderSink& sink = *sinkPin;
    iface->SetOrderSink(sinkPin);
    MCKeyBindings::SetPlayer(MCKeyBindings::Laptop());
    iface->TakePlayerKeys();
    std::vector<int32_t> force = SelectWholeForce();
    std::ranges::sort(force);
    REQUIRE(!force.empty());

    struct MCLaptopKey
    {
        std::string_view Name;
        int16_t ScanCode;
        uint32_t Modifiers;
        MCInterfaceMode Mode;
    };

    const MCLaptopKey modeKeys[] = {
        {"shift+I aims at the head", 0x17, KeyShift, MCInterfaceMode::AimHead},
        {"shift+U aims at the left torso", 0x16, KeyShift, MCInterfaceMode::AimLeftTorso},
        {"shift+O aims at the right torso", 0x18, KeyShift, MCInterfaceMode::AimRightTorso},
        {"shift+K aims at the centre torso", 0x25, KeyShift, MCInterfaceMode::AimCenterTorso},
        {"shift+J aims at the left arm", 0x24, KeyShift, MCInterfaceMode::AimLeftArm},
        {"shift+L aims at the right arm", 0x26, KeyShift, MCInterfaceMode::AimRightArm},
        {"shift+M aims at the left leg", 0x32, KeyShift, MCInterfaceMode::AimLeftLeg},
        {"shift+. aims at the right leg", 0x34, KeyShift, MCInterfaceMode::AimRightLeg},
        {"shift+E ejects", 0x12, KeyShift, MCInterfaceMode::Eject},
        {"I still shows info", 0x17, 0, MCInterfaceMode::Info},
        {"keypad 8 aims no more", 0x48, 0, MCInterfaceMode::None},
    };

    for (const MCLaptopKey& binding : modeKeys)
    {
        MCTest::Scope scope(binding.Name);
        iface->SetMode(MCInterfaceMode::None);
        SendKey(binding.ScanCode, binding.Modifiers);
        CHECK_EQ(static_cast<int32_t>(iface->CurrentMode()), static_cast<int32_t>(binding.Mode));
        SendKey(binding.ScanCode, binding.Modifiers, false);
    }

    sink.Orders.clear();
    SendKey(0x19);
    CHECK(OrderedMovers(sink, MCTacticalOrderCode::PowerUp) == force);
    SendKey(0x19, 0, false);
    sink.Orders.clear();
    SendKey(0x19, KeyShift);
    CHECK(OrderedMovers(sink, MCTacticalOrderCode::PowerDown) == force);
    SendKey(0x19, KeyShift, false);

    // R held forces the next click's order and runs; let go, it doesn't.
    iface->SetMode(MCInterfaceMode::None);
    SendKey(0x13);
    CHECK(iface->ForcingOrder);
    CHECK(iface->CurrentMode() == MCInterfaceMode::Run);
    SendKey(0x13, 0, false);
    CHECK(!iface->ForcingOrder);
    SendKey(0x23);
    CHECK(iface->ForcingOrder);
    CHECK(iface->CurrentMode() == MCInterfaceMode::Jump);
    SendKey(0x23, 0, false);
    CHECK(!iface->ForcingOrder);

    // Port fix (Redux HD): R let go with Shift pressed since still ends it; Shift let go meanwhile doesn't.
    constexpr int16_t ShiftScanCode = 0x2a;
    SendKey(0x13);
    SendKey(ShiftScanCode, KeyShift);
    SendKey(ShiftScanCode, 0, false);
    CHECK(iface->ForcingOrder);
    SendKey(0x13, KeyShift, false);
    CHECK(!iface->ForcingOrder);

    iface->SetOrderSink(nullptr);
    MCKeyBindings::SetPlayer(MCKeyBindings::Defaults());
}

/// <summary>
/// A click on open ground orders the selection by the mode: walk there (no mode), run there, attack the point with
/// the range of an attack mode; a jump needs jump jets, which mission 1's Uller W has none of.
/// </summary>
TEST_CASE_ISOLATED("game: a click on the ground moves, runs or attacks the point by the mode")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    const auto sinkPin = std::make_shared<MCRecordingOrderSink>();
    MCRecordingOrderSink& sink = *sinkPin;
    iface->SetOrderSink(sinkPin);
    std::vector<int32_t> force = SelectWholeForce();
    std::ranges::sort(force);
    REQUIRE(!force.empty());
    const auto [x, y] = ViewCentre();

    auto clickGround = [&](MCInterfaceMode mode)
    {
        sink.Orders.clear();
        iface->SetMode(mode);
        iface->MouseTarget = MCMouseTarget::Nothing;
        iface->MouseObject.reset();
        Click(x, y);
    };

    {
        MCTest::Scope scope("walk");
        clickGround(MCInterfaceMode::None);
        CHECK(OrderedMovers(sink, MCTacticalOrderCode::MoveToPoint) == force);

        for (const MCRecordedOrder& recorded : sink.Orders)
        {
            CHECK_EQ(recorded.Order.MoveParams.WayPath.Mode[0], uint8_t{0});
            CHECK_EQ(recorded.Order.MoveParams.WayPath.NumPoints, 1);
        }
    }

    {
        MCTest::Scope scope("run");
        clickGround(MCInterfaceMode::Run);
        CHECK(OrderedMovers(sink, MCTacticalOrderCode::MoveToPoint) == force);

        for (const MCRecordedOrder& recorded : sink.Orders)
        {
            CHECK_EQ(recorded.Order.MoveParams.WayPath.Mode[0], uint8_t{1});
        }
    }

    {
        MCTest::Scope scope("attack the point from long range");
        clickGround(MCInterfaceMode::AttackLongRange);
        CHECK(OrderedMovers(sink, MCTacticalOrderCode::AttackPoint) == force);

        for (const MCRecordedOrder& recorded : sink.Orders)
        {
            CHECK_EQ(recorded.Order.AttackParams.Range, 2);
        }
    }

    {
        MCTest::Scope scope("lay mines");
        clickGround(MCInterfaceMode::LayMines);
        CHECK(OrderedMovers(sink, MCTacticalOrderCode::MoveToPoint) == force);

        for (const MCRecordedOrder& recorded : sink.Orders)
        {
            CHECK_EQ(recorded.Order.MoveParams.Mode, 1);
        }
    }

    {
        MCTest::Scope scope("no jump jets, no jump");
        CHECK(!iface->CanSelectionJump());
        CHECK(!iface->CanSelectionJumpTo(iface->MouseWorldPos, nullptr, false));
        clickGround(MCInterfaceMode::Jump);
        CHECK(sink.Orders.empty());
    }

    CHECK_EQ(sink.ServerOrders, 0);
    iface->SetOrderSink(nullptr);
}

/// <summary>
/// F and ctrl+F pick the lay-mines mode for one selected mine layer (a ground vehicle with mines left), as MCX.EXE
/// tests class 3 and GroundVehicle's mineLayer and minesToLay; a mech, a plain vehicle, two movers or an empty layer
/// get no mode. The boot skips logistics, where the player buys a mine layer, so the scenario's first ground vehicle is
/// made one as a mine layer's type makes it (mines to lay, hence a layer).
/// </summary>
TEST_CASE_ISOLATED("game: F picks the lay-mines mode for one selected mine layer only")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(5));
    std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    std::shared_ptr<MCGroundVehicle> layer;

    for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId && layer == nullptr; partId++)
    {
        if (std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
            mover != nullptr && mover->ObjectClass == MCObjectClass::GroundVehicle)
        {
            layer = std::static_pointer_cast<MCGroundVehicle>(mover);
        }
    }

    std::shared_ptr<MCMover> mech;

    for (const std::shared_ptr<MCFriendlyMechIcon>& button : iface->MechBar->Buttons())
    {
        if (const auto mover = std::static_pointer_cast<MCMover>(LockObject(button->Mover));
            button->Unit->Active && mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech)
        {
            mech = mover;
            break;
        }
    }

    REQUIRE(layer != nullptr);
    REQUIRE(mech != nullptr);
    REQUIRE(!layer->MineLayer);

    // The selection as the key reads it (SelectMech refuses the scenario's vehicles, which start disabled).
    auto select = [&](std::initializer_list<int32_t> partIds)
    {
        iface->ClearMechSelection();
        iface->SelectedMovers.assign(partIds);
        iface->SetMode(MCInterfaceMode::None);
    };

    constexpr int16_t KeyF = 0x21;

    {
        MCTest::Scope scope("F with a vehicle that lays no mines");
        select({layer->PartId});
        SendKey(KeyF);
        CHECK(iface->CurrentMode() == MCInterfaceMode::None);
        SendKey(KeyF, 0, false);
    }

    layer->MinesToLay = 10;
    layer->MineLayer = true;

    {
        MCTest::Scope scope("F with the mine layer");
        select({layer->PartId});
        SendKey(KeyF);
        CHECK(iface->CurrentMode() == MCInterfaceMode::LayMines);
        SendKey(KeyF, 0, false);
        CHECK(iface->CurrentMode() == MCInterfaceMode::None);
    }

    {
        MCTest::Scope scope("ctrl+F with the mine layer");
        select({layer->PartId});
        SendKey(KeyF, KeyCtrl);
        CHECK(iface->CurrentMode() == MCInterfaceMode::LayMines);
        SendKey(KeyF, KeyCtrl, false);
    }

    {
        MCTest::Scope scope("F with a mech");
        select({mech->PartId});
        SendKey(KeyF);
        CHECK(iface->CurrentMode() == MCInterfaceMode::None);
        SendKey(KeyF, 0, false);
    }

    {
        MCTest::Scope scope("F with the mine layer and a mech");
        select({layer->PartId, mech->PartId});
        SendKey(KeyF);
        CHECK(iface->CurrentMode() == MCInterfaceMode::None);
        SendKey(KeyF, 0, false);
    }

    {
        MCTest::Scope scope("F with a mine layer out of mines");
        layer->MinesToLay = 0;
        select({layer->PartId});
        SendKey(KeyF);
        CHECK(iface->CurrentMode() == MCInterfaceMode::None);
        SendKey(KeyF, 0, false);
    }

    iface->ClearMechSelection();
}

/// <summary>
/// Clicking one of the player's movers selects it alone; shift adds another and takes a selected one out; F1 selects
/// the first lance; the selection never passes twelve movers.
/// </summary>
TEST_CASE_ISOLATED("game: clicks and lance keys select movers; shift adds and removes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    const auto sinkPin = std::make_shared<MCRecordingOrderSink>();
    MCRecordingOrderSink& sink = *sinkPin;
    iface->SetOrderSink(sinkPin);
    const auto [x, y] = ViewCentre();
    std::vector<std::shared_ptr<MCMover>> movers;

    for (const std::shared_ptr<MCFriendlyMechIcon>& button : iface->MechBar->Buttons())
    {
        if (const auto mover = std::static_pointer_cast<MCMover>(LockObject(button->Mover));
            button->Unit->Active && mover != nullptr)
        {
            movers.push_back(mover);
        }
    }

    REQUIRE(movers.size() >= 2);

    auto clickMover = [&](std::shared_ptr<MCMover> mover, bool shift)
    {
        iface->SetMode(MCInterfaceMode::None);
        iface->MouseTarget = MCMouseTarget::OwnMover;
        iface->MouseObject = mover;
        Click(x, y, shift);
    };

    iface->ClearMechSelection();
    clickMover(movers[0], false);
    CHECK((iface->SelectedMovers == std::vector<int32_t>{movers[0]->PartId}));
    CHECK(iface->CommandParser->IsSubject(movers[0]->PartId));

    clickMover(movers[1], true);
    CHECK(iface->IsSelected(movers[0]->PartId));
    CHECK(iface->IsSelected(movers[1]->PartId));
    CHECK(iface->CommandParser->IsSubject(movers[1]->PartId));

    clickMover(movers[0], true);
    CHECK(!iface->IsSelected(movers[0]->PartId));
    CHECK(!iface->CommandParser->IsSubject(movers[0]->PartId));
    CHECK(iface->IsSelected(movers[1]->PartId));

    // A plain click starts over with the one mover.
    clickMover(movers[0], false);
    CHECK((iface->SelectedMovers == std::vector<int32_t>{movers[0]->PartId}));
    CHECK(sink.Orders.empty());

    // F1: the first lance, mover by mover (it isn't linked), when it has any.
    std::shared_ptr<MCMoverGroup> lance = HomeCommander()->GetGroup(0);

    if (lance->NumMovers() > 0)
    {
        SendKey(0x3b);
        CHECK(iface->CommandParser->IsSubject(*lance));

        for (const std::shared_ptr<MCMover>& member : lance->GetMovers())
        {
            CHECK(iface->IsSelected(member->PartId));
        }
    }

    // SelectMech leaves repeats to its callers (they ask IsSelected first); the selection stops at twelve.
    for (int32_t round = 0; round < 20; round++)
    {
        iface->SelectMech(movers[round % movers.size()]->PartId);
    }

    CHECK_EQ(iface->SelectedMovers.size(), MCTacticalInterface::MaxSelectedMovers);
    iface->ClearMechSelection();
    CHECK(!iface->AnySelected());
    CHECK(iface->CommandParser->Subjects.empty());
    iface->SetOrderSink(nullptr);
}

/// <summary>
/// The mouse state picks the cursor by what the mouse is over and the mode: over open ground the move (or run)
/// cursor where the ground is passable, the attack mode's cursor in an attack mode, the plain one with nothing
/// selected; over one of the player's movers, its kind (an own mover) is seen and the plain cursor shows.
/// </summary>
TEST_CASE_ISOLATED("game: the mouse state picks the cursor for what is under the mouse")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
    REQUIRE(pane != nullptr);

    auto hover = [&](int32_t x, int32_t y)
    {
        MCGuiEvent event;
        event.Clear();
        event.Type = 7;
        event.X = x;
        event.Y = y;
        event.Target = pane;
        iface->UpdateMouseState(event);
        return static_cast<MCInterfaceCursor>(GuiSystem().CurrentCursor);
    };

    // A spot of open ground: the first point of a coarse grid with nothing under it.
    std::optional<std::pair<int32_t, int32_t>> ground;
    std::optional<std::pair<int32_t, int32_t>> ownMover;

    iface->ClearMechSelection();
    iface->SetMode(MCInterfaceMode::None);

    for (int32_t y = pane->GlobalY() + 8; y < pane->GlobalY() + pane->Height() - 8 && !ownMover.has_value(); y += 6)
    {
        for (int32_t x = pane->GlobalX() + 8; x < pane->GlobalX() + pane->Width() - 8; x += 6)
        {
            hover(x, y);

            if (!ground.has_value() && iface->MouseTarget == MCMouseTarget::Nothing)
            {
                ground = std::pair(x, y);
            }

            if (!ownMover.has_value() && iface->MouseTarget == MCMouseTarget::OwnMover)
            {
                ownMover = std::pair(x, y);
            }
        }
    }

    REQUIRE(ground.has_value());
    const auto [groundX, groundY] = *ground;

    // Nothing selected: the plain cursor.
    iface->ClearMechSelection();
    iface->SetMode(MCInterfaceMode::None);
    CHECK(hover(groundX, groundY) == MCInterfaceCursor::Normal);

    SelectWholeForce();
    REQUIRE(iface->AnySelected(true));
    const MCInterfaceCursor walk = hover(groundX, groundY);
    CHECK(walk == MCInterfaceCursor::Move || walk == MCInterfaceCursor::Forbidden);

    if (walk == MCInterfaceCursor::Move)
    {
        iface->SetMode(MCInterfaceMode::Run);
        CHECK(hover(groundX, groundY) == MCInterfaceCursor::Run);
    }

    const std::pair<MCInterfaceMode, MCInterfaceCursor> attacks[] = {
        {MCInterfaceMode::AttackLongRange, MCInterfaceCursor::LongRange},
        {MCInterfaceMode::AttackMediumRange, MCInterfaceCursor::MediumRange},
        {MCInterfaceMode::AttackShortRange, MCInterfaceCursor::ShortRange},
        {MCInterfaceMode::AttackFromPosition, MCInterfaceCursor::FromPosition},
        {MCInterfaceMode::AttackOptimalRange, MCInterfaceCursor::OptimalRange},
        {MCInterfaceMode::Guard, MCInterfaceCursor::Guard},
    };

    for (const auto& [mode, cursor] : attacks)
    {
        iface->SetMode(mode);
        CHECK_EQ(static_cast<int32_t>(hover(groundX, groundY)), static_cast<int32_t>(cursor));
    }

    // Aimed shots over open ground: a plain attack.
    iface->SetMode(MCInterfaceMode::AimHead);
    CHECK(hover(groundX, groundY) == MCInterfaceCursor::Attack);

    // The camera-follow mode always shows the plain cursor.
    iface->SetMode(MCInterfaceMode::CameraFollow);
    CHECK(hover(groundX, groundY) == MCInterfaceCursor::Normal);

    if (ownMover.has_value())
    {
        // Over one of the player's movers with no mode: the plain cursor; with the guard mode, guard it.
        iface->SetMode(MCInterfaceMode::None);
        CHECK(hover(ownMover->first, ownMover->second) == MCInterfaceCursor::Normal);
        CHECK(iface->MouseTarget == MCMouseTarget::OwnMover);
        iface->SetMode(MCInterfaceMode::Guard);
        CHECK(hover(ownMover->first, ownMover->second) == MCInterfaceCursor::Guard);
    }

    iface->ClearMechSelection();
}

/// <summary>
/// The arrows scroll the map while held, two of them diagonally; letting go of one leaves the other scrolling, and
/// another key's key-up doesn't stop them (OB-174). Ctrl+arrows do the same for the tactical map.
/// </summary>
TEST_CASE_ISOLATED("game: held arrow keys scroll together, diagonally, until each is let go (OB-174)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);

    // The directions run clockwise from up: 0 up, 2 right, 4 down, 6 left, the odd ones between.
    constexpr int16_t up = 0x148;
    constexpr int16_t down = 0x150;
    constexpr int16_t left = 0x14b;
    constexpr int16_t right = 0x14d;
    CHECK_EQ(iface->ScrollDirection, -1);

    SendKey(up);
    CHECK_EQ(iface->ScrollDirection, 0);
    SendKey(left);
    CHECK_EQ(iface->ScrollDirection, 7);

    // Another key's key-up leaves the arrows held.
    SendKey(0x17, 0, false);
    CHECK_EQ(iface->ScrollDirection, 7);

    SendKey(up, 0, false);
    CHECK_EQ(iface->ScrollDirection, 6);
    SendKey(down);
    CHECK_EQ(iface->ScrollDirection, 5);
    SendKey(right);
    CHECK_EQ(iface->ScrollDirection, 4);
    SendKey(left, 0, false);
    CHECK_EQ(iface->ScrollDirection, 3);
    SendKey(down, 0, false);
    CHECK_EQ(iface->ScrollDirection, 2);
    SendKey(up);
    CHECK_EQ(iface->ScrollDirection, 1);

    // A key let go with ctrl down is still that arrow.
    SendKey(up, KeyCtrl, false);
    SendKey(right, 0, false);
    CHECK_EQ(iface->ScrollDirection, -1);

    // Ctrl+arrows: the tactical map, the same way.
    SendKey(down, KeyCtrl);
    SendKey(right, KeyCtrl);
    CHECK_EQ(iface->TacScrollDirection, 3);
    CHECK_EQ(iface->ScrollDirection, -1);
    SendKey(down, KeyCtrl, false);
    CHECK_EQ(iface->TacScrollDirection, 2);

    // Losing focus lets go of every scroll key.
    SendKey(up);
    iface->ReleaseHeldKeys();
    CHECK_EQ(iface->ScrollDirection, -1);
    CHECK_EQ(iface->TacScrollDirection, -1);
    SendKey(left);
    CHECK_EQ(iface->ScrollDirection, 6);
}

namespace
{
    /// <summary>The right arrow (SCROLL RIGHT): it scrolls the camera along +x and +y alike.</summary>
    constexpr int16_t ScrollRightKey = 0x14d;

    /// <summary>How far one frame of <paramref name="seconds"/> moves the eye along x.</summary>
    float ScrolledInFrame(float seconds)
    {
        const float before = Eye()->Position.X;
        MCTestGame::RunFrame(seconds);
        return Eye()->Position.X - before;
    }
}

/// <summary>
/// SCROLL SPEED (PREFS "ScrollSpeed") multiplies the battlefield's scrolling, by the scroll keys and at the screen's
/// edge alike, from the original's pace across the screen (AUTO). At AUTO in the tests' 480 lines, the original's
/// speed: a 15th of a second at one world pixel per screen pixel scrolls iface.fit's Scroll Speed (48) halved, as the
/// original did at full size.
/// </summary>
TEST_CASE_ISOLATED("game: SCROLL SPEED multiplies the scrolling by the keys and at the screen's edge")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    REQUIRE(Eye() != nullptr);
    REQUIRE_EQ(Eye()->View()->WorldScaleY(), 1.0f);
    REQUIRE_EQ(GScrollSpeed, AutoScrollSpeed);
    constexpr float frame = 1.0f / 15.0f;
    const auto original = static_cast<float>(iface->ScrollSpeed / 2);
    CHECK_EQ(original, 24.0f);
    // The original's pace: the screen's lines over the original's 480 (the tests' 640x480 screen: 1), times the choice
    // (AUTO: 1).
    const auto scaled = [original](int percent)
    {
        const float pace =
            std::max(static_cast<float>(GuiSystem().Height()) / static_cast<float>(MCDisplay::OriginalLines), 1.0f);
        return original * pace * static_cast<float>(percent == AutoScrollSpeed ? OriginalScrollSpeed : percent) /
               static_cast<float>(OriginalScrollSpeed);
    };

    // The keys: right, at each speed in turn.
    SendKey(ScrollRightKey);

    for (const int percent : ScrollSpeeds)
    {
        MCTest::Scope scope(std::format("keys at {}%", percent));
        GScrollSpeed = percent;
        const float beforeY = Eye()->Position.Y;
        CHECK_EQ(ScrolledInFrame(frame), scaled(percent));
        CHECK_EQ(Eye()->Position.Y - beforeY, scaled(percent));
    }

    SendKey(ScrollRightKey, 0, false);
    GScrollSpeed = AutoScrollSpeed;
    CHECK_EQ(ScrolledInFrame(frame), 0.0f);

    // The mouse at the left edge: back the other way, once the interface's start delay is over.
    MCScreenInput::RealMove(0, GuiSystem().Height() / 2);
    MCTestGame::RunFrame(frame);

    for (const int percent : ScrollSpeeds)
    {
        MCTest::Scope scope(std::format("edge at {}%", percent));
        GScrollSpeed = percent;
        CHECK_EQ(ScrolledInFrame(frame), -scaled(percent));
    }

    GScrollSpeed = AutoScrollSpeed;
    MCScreenInput::RealMove(GuiSystem().Width() / 2, GuiSystem().Height() / 2);
    CHECK_EQ(ScrolledInFrame(frame), 0.0f);
}

/// <summary>
/// OB-184 (fixed): the scrolling keeps its speed at any frame rate. The original scrolled a whole step a frame and
/// dropped the rest, so a second of 100 frames scrolled 300 world pixels instead of 360, and one of 500 frames none (a
/// step of 0.72). The rest now carries into the next frame.
/// </summary>
TEST_CASE_ISOLATED("game: the scrolling keeps its speed at any frame rate (OB-184)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    REQUIRE(Eye() != nullptr);
    REQUIRE_EQ(Eye()->View()->WorldScaleY(), 1.0f);

    // MCX.EXE's 15 steps a second (a hair under), each of Scroll Speed halved.
    constexpr float stepsPerSecond = 15.0f;
    const float perSecond = stepsPerSecond * static_cast<float>(iface->ScrollSpeed / 2);
    SendKey(ScrollRightKey);

    for (const int32_t framesPerSecond : {100, 500})
    {
        MCTest::Scope scope(std::format("{} frames a second", framesPerSecond));
        const float before = Eye()->Position.X;

        for (int32_t frame = 0; frame < framesPerSecond; frame++)
        {
            MCTestGame::RunFrame(1.0f / static_cast<float>(framesPerSecond));
        }

        // Whole steps: the last one may still be a hair short.
        const float scrolled = Eye()->Position.X - before;
        CHECK(scrolled <= perSecond);
        CHECK(scrolled >= perSecond - 1.0f);
    }

    SendKey(ScrollRightKey, 0, false);
}

TEST_CASE_ISOLATED("game: edge scrolling follows the window's new size (a window made full screen)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCDisplay> display = GuiSystem().Display();
    REQUIRE(display != nullptr);

    // The mouse scrolls once it is past these edges: one pixel in at the top left, four at the bottom right.
    constexpr int32_t grownWidth = 1600;
    constexpr int32_t grownHeight = 1000;
    REQUIRE(SDL_SetWindowSize(&display->Window(), grownWidth, grownHeight));
    SDL_SyncWindow(&display->Window());
    MCTestGame::RunFrame(1.0f / 15.0f);

    int32_t width = 0;
    int32_t height = 0;
    display->WindowScreenSize(width, height);
    REQUIRE_EQ(GuiSystem().Width(), width);
    REQUIRE_EQ(GuiSystem().Height(), height);
    const tagRECT area = GuiSystem().ScrollRect;
    CHECK_EQ(area.left, 1);
    CHECK_EQ(area.top, 1);
    CHECK_EQ(area.right, width - 4);
    CHECK_EQ(area.bottom, height - 4);
}

/// <summary>
/// OB-303 (fixed): the move arrow points from the selected units in play: mis0103's Raven stands in a lance across the
/// map before it is found, and a lost unit stays selected for a while.
/// </summary>
TEST_CASE_ISOLATED("interface: the move arrow points from the units in play alone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t EscortRaven = 3;
    constexpr int32_t Found = 512;
    constexpr int32_t Other = 513;
    constexpr int32_t Raven = 524;
    constexpr float Aside = 100.0f;
    constexpr int32_t Turns = 30;

    // The arrow's 32 directions, clockwise from the left.
    struct MCWay
    {
        MCVector2D From;
        int32_t Arrow;
    };

    constexpr int32_t Left = 0;
    constexpr int32_t Up = 8;
    constexpr int32_t Right = 16;
    constexpr int32_t Down = 24;

    REQUIRE(MCTestGame::StartMission(EscortRaven));

    for (int32_t turn = 0; turn < Turns; turn++)
    {
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    }

    MCTacticalInterface& iface = *TacticalInterface();
    const std::shared_ptr<MCForceUnit> raven = iface.Battle().FindUnit(Raven);
    REQUIRE(raven != nullptr);
    REQUIRE(!raven->Active);

    const auto pointsFrom = [&iface](int32_t partId)
    {
        const MCVector2D at = GetMoverFromPartId(partId)->GetScreenPos(0);

        for (const auto& [from, arrow] : {MCWay{{-Aside, 0.0f}, Left}, MCWay{{0.0f, -Aside}, Up},
                                          MCWay{{Aside, 0.0f}, Right}, MCWay{{0.0f, Aside}, Down}})
        {
            iface.SetCursorOffset(MCVector2D(at.X + from.X, at.Y + from.Y));
            CHECK_EQ(iface.CursorOffset, arrow);
        }
    };

    iface.ClearMechSelection();
    iface.SelectMech(Found);
    // (Picked with its lance, as it was till OB-304's fix: a battle saved before has it so.)
    iface.SelectedMovers.push_back(Raven);
    pointsFrom(Found);

    iface.ClearMechSelection();
    iface.SelectMech(Found);
    iface.SelectMech(Other);
    MCMover& lost = *GetMoverFromPartId(Other);
    lost.GetObjectType()->HandleDestruction(lost, 0);
    REQUIRE(lost.IsDisabled() != 0);
    REQUIRE_EQ(iface.SelectedMovers.size(), size_t{2});
    pointsFrom(Found);
}

/// <summary>
/// OB-304 (fixed): mis0103's Raven, in the second lance and still to be found, takes none of the lance's orders: not
/// picked with it, and waiting where it is once found, whatever it held from before; from then on it is of the lance.
/// </summary>
TEST_CASE_ISOLATED("interface: a 'Mech still to be found takes none of its lance's orders")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t EscortRaven = 3;
    constexpr int32_t First = 512;
    constexpr int32_t Second = 513;
    constexpr int32_t Raven = 524;
    constexpr int32_t SecondLance = 1;
    constexpr int16_t SecondLanceKey = 0x3c;
    constexpr int16_t ForceOrderKey = 0x43;
    constexpr int32_t Turns = 30;
    constexpr int32_t TenSeconds = 150;
    constexpr float Meters = 300.0f;

    const auto run = [](int32_t turns)
    {
        for (int32_t turn = 0; turn < turns; turn++)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        }
    };

    REQUIRE(MCTestGame::StartMission(EscortRaven));
    run(Turns);
    MCTacticalInterface& iface = *TacticalInterface();
    const std::shared_ptr<MCForceUnit> raven = iface.Battle().FindUnit(Raven);
    REQUIRE(raven != nullptr);
    REQUIRE(!raven->Active);
    const std::shared_ptr<MCMover> hidden = GetMoverFromPartId(Raven);
    const std::shared_ptr<MCMover> walker = GetMoverFromPartId(Second);
    REQUIRE(hidden->GetPilot() != nullptr);

    // Alone in its lance: the lance's key does what an empty lance's does, nothing.
    REQUIRE_EQ(raven->Lance, SecondLance);
    iface.ClearMechSelection();
    iface.SelectMech(First);
    SendKey(SecondLanceKey);
    CHECK(iface.SelectedMovers == std::vector{First});

    const std::array lance{walker, hidden};
    iface.SetUnit(SecondLance, lance, 0);
    REQUIRE_EQ(raven->Lance, SecondLance);
    SendKey(SecondLanceKey);
    CHECK(iface.SelectedMovers == std::vector{Second});

    // Waypoints clicked for the lance.
    const MCVector2D at = walker->GetScreenPos(0);
    SendKey(ForceOrderKey);

    for (const int32_t aside : {60, 90})
    {
        const auto x = static_cast<int32_t>(at.X) + aside;
        const auto y = static_cast<int32_t>(at.Y) + aside;
        MCScreenInput::SendMouse(7, x, y, false);
        run(1);
        MCScreenInput::SendMouse(1, x, y, true);
        MCScreenInput::SendMouse(4, x, y, false);
    }

    SendKey(ForceOrderKey, 0, false);
    CHECK_EQ(walker->GetPilot()->GetTacOrderQueueSize(), 2);
    CHECK_EQ(hidden->GetPilot()->GetTacOrderQueueSize(), 0);

    // The whole lance sent off, and waypoints it already held.
    const auto moveTo = [](const MCVector3D& goal)
    {
        MCTacticalOrder order;
        order.Reset();
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        const MCWayPathPoint point{goal, true};
        order.InitWayPath(std::span(&point, 1));
        order.MoveParams.Wait = 0;
        return order;
    };

    const MCVector3D goal = walker->GetPosition();
    iface.CommandParser->SendTacOrder(moveTo(goal), true);
    MCTacticalOrder queued = moveTo(goal);
    queued.Pack();
    REQUIRE_EQ(hidden->GetPilot()->AddQueuedTacOrder(queued), 0);
    REQUIRE_EQ(hidden->GetPilot()->AddQueuedTacOrder(queued), 0);

    // Found, as the mission's script brings it in: picked with its lance, and waiting for an order.
    static_cast<void>(MCAblEffects::Apply({.Routine = MCAblRoutineKey::SetObjectActive, .Integers = {Raven, 1}}));
    REQUIRE(raven->Active);
    CHECK(iface.IsSelected(Raven));
    CHECK_EQ(hidden->GetPilot()->GetTacOrderQueueSize(), 0);
    const MCVector3D found = hidden->GetPosition();
    run(TenSeconds);
    CHECK_EQ(hidden->GetPosition().X, found.X);
    CHECK_EQ(hidden->GetPosition().Y, found.Y);

    // The lance's next order is its too.
    iface.CommandParser->SendTacOrder(moveTo(MCVector3D(found.X + Meters, found.Y - Meters, found.Z)), true);
    run(TenSeconds);
    const MCVector3D moved = hidden->GetPosition();
    CHECK(moved.X != found.X || moved.Y != found.Y);
}

namespace
{
    /// <summary>
    /// An open cell <paramref name="away"/> world units from <paramref name="from"/>, the first round the compass that
    /// <paramref name="fits"/>.
    /// </summary>
    MCVector3D OpenPointAway(
        const MCVector3D& from, float away,
        const std::function<bool(const MCVector3D&)>& fits = [](const MCVector3D&) { return true; })
    {
        constexpr int32_t Bearings = 72;

        for (int32_t turn = 0; turn < Bearings; turn++)
        {
            const double angle = 2.0 * std::numbers::pi * turn / Bearings;
            MCVector3D point(static_cast<float>(from.X + std::cos(angle) * away),
                             static_cast<float>(from.Y + std::sin(angle) * away), 0.0f);
            point.Z = MCTerrain::GetTerrainElevation(point);

            if (GameMap().CellPassable(point) != 0 && fits(point))
            {
                return point;
            }
        }

        FAIL_CHECK(std::format("no open cell {} world units away", away));
        return from;
    }
}

/// <summary>
/// Port-only (SPEC-first-use.md): an enemy 'Mech's jump to come has its frames read ahead (MCMechActor::MovesAhead) as a
/// player's has, the take-off's at the facing it jumps from first of all, and met in the air those it draws next;
/// ordered to walk, or nothing, the enemy's moves ask for nothing there.
/// </summary>
TEST_CASE_ISOLATED("game: an enemy 'Mech's jump to come is read ahead, its walk not")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
    const std::shared_ptr<MCTeam> enemies = MCBusyBattle::EnemyTeam();
    REQUIRE(enemies != nullptr);
    std::shared_ptr<MCBattleMech> mech;

    for (const std::shared_ptr<MCMover>& mover : enemies->GetRoster())
    {
        if (mech = std::dynamic_pointer_cast<MCBattleMech>(mover);
            mech != nullptr && mech->CanJump() != 0 && mech->GetPilot() != nullptr)
        {
            break;
        }

        mech = nullptr;
    }

    REQUIRE(mech != nullptr);
    MCMechActor& actor = static_cast<MCMechActor&>(*mech->Appearance);
    REQUIRE(actor.MechTree != nullptr);
    std::vector<MCHdArt::PacketAhead> starts;
    std::vector<MCHdArt::PacketAhead> soon;
    std::vector<MCHdArt::PacketAhead> later;
    std::vector<MCHdArt::PacketAhead> opening;
    constexpr float WithinReach = 0.75f;
    const MCVector3D goal = OpenPointAway(mech->GetPosition(), WithinReach * mech->GetJumpRange());
    const auto orderedTo = [&](MCTacticalOrderCode code)
    {
        const MCWayPathPoint point{goal, true};
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Self, code, 0);
        order.InitWayPath(std::span(&point, 1));
        mech->GetPilot()->CurTacOrder = order;
        mech->GetPilot()->MoveOrders.Path[0] = nullptr;
        return actor.MovesAhead(*mech, starts, soon, later, opening);
    };

    // A walk there: where it goes is known, and nothing asked for.
    const MCMovesAsked walk = orderedTo(MCTacticalOrderCode::MoveToPoint);
    CHECK(!mech->MoveAhead().Facings.empty());
    CHECK(!walk.Jump);
    CHECK(!walk.FirstSteps.has_value());
    CHECK((starts.empty() && soon.empty() && later.empty() && opening.empty()));

    // A jump there.
    const MCMovesAsked jump = orderedTo(MCTacticalOrderCode::JumpToPoint);
    CHECK(mech->MoveAhead().Landing.has_value());
    CHECK(jump.Jump);
    CHECK(!jump.FirstSteps.has_value());
    CHECK(opening.empty());
    constexpr int32_t JumpGesture = 20;
    const std::optional<MCGesturePacket> legs = actor.MechTree->GesturePacket(JumpGesture, 0, actor.LegsFacing(*mech));
    REQUIRE(legs.has_value());
    const std::filesystem::path takeOff =
        MCHdArt::FolderOf(MCHdArt::MechShapeKey{SpriteManager()->PartFileName(MCMechPart::Legs, true),
                                                actor.MechTree->FileNumbers[MCMechPart::Legs], legs->Packet});
    REQUIRE(!starts.empty());
    CHECK(starts.front().Folder == takeOff);

    // Met in the air: the frames it draws next as it faces now, first of all.
    mech->InJump = true;
    mech->JumpGoal = goal;
    actor.InJump = true;
    actor.Airborne = true;
    const auto frame = static_cast<int32_t>(actor.MechTree->Gestures[JumpGesture].NumFrames) / 2;
    actor.CurrentFrame[MCMechPart::Legs] = frame;
    starts.clear();
    CHECK(actor.MovesAhead(*mech, starts, soon, later, opening).Jump);
    REQUIRE(!starts.empty());
    CHECK(starts.front().Folder == takeOff);
    CHECK_EQ(starts.front().First, frame);
}

/// <summary>
/// OB-307: a player's jump order out of a 'Mech's reach is refused as the jump would start, whichever way it was given:
/// a queued jump and a lance's jump, three times the reach away, leave the 'Mech where it stands (the original's flew
/// clear across the map); a lance's jump within the reach still lands there.
/// </summary>
TEST_CASE_ISOLATED("game: a queued or a lance's jump past a 'Mech's reach is refused, one within it lands (OB-307)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
    std::shared_ptr<MCMover> mech = GetMoverFromPartId(MCBusyBattle::PlayerPart);
    std::shared_ptr<MCMover> wing = GetMoverFromPartId(MCBusyBattle::PlayerPart + 1);
    REQUIRE(mech != nullptr);
    REQUIRE(wing != nullptr);
    REQUIRE(mech->CanJump() != 0);
    // The reach in world units, as the jump cursor measures it, and in meters.
    const float reach = mech->GetJumpRange();
    const double reachMeters = mech->JumpReachMeters();
    constexpr float PastReach = 3.0f;
    constexpr float WithinReach = 0.75f;
    constexpr int32_t TwentySeconds = 300;
    const auto openPointAway = [&](float away) { return OpenPointAway(mech->GetPosition(), away); };

    const auto jumpTo = [](const MCVector3D& goal)
    {
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::JumpToPoint, 0);
        const MCWayPathPoint point{goal, true};
        order.InitWayPath(std::span(&point, 1));
        order.MoveParams.Wait = 0;
        return order;
    };

    // The farthest the 'Mech goes from where it stood, in meters, over twenty seconds.
    const auto farthestMove = [&]
    {
        MCVector3D start = mech->GetPosition();
        double farthest = 0.0;

        for (int32_t frame = 0; frame < TwentySeconds; frame++)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
            farthest = std::max(farthest, mech->DistanceFrom(start));
        }

        return farthest;
    };

    // A queued jump: run from the queue, from where the 'Mech stands.
    MCTacticalOrder queued = jumpTo(openPointAway(PastReach * reach));
    queued.Pack();
    REQUIRE_EQ(mech->GetPilot()->AddQueuedTacOrder(queued), 0);
    mech->GetPilot()->TacOrderQueueExecuting = true;
    CHECK(farthestMove() < reachMeters);
    CHECK_EQ(mech->GetPilot()->CurTacOrder.IsJumpOrder(), 0);

    // A lance's jump: each member's own goal round the point.
    std::shared_ptr<MCMoverGroup> lance = HomeCommander()->GetGroup(3);
    REQUIRE(lance != nullptr);
    lance->Disband();
    lance->Add(mech);
    lance->Add(wing);
    MCTacticalOrder far = jumpTo(openPointAway(PastReach * reach));
    lance->HandleTacticalOrder(far, 1, {}, 0);
    CHECK(farthestMove() < reachMeters);
    CHECK_EQ(mech->GetPilot()->CurTacOrder.IsJumpOrder(), 0);

    // Within the reach, the lance's jump lands there.
    MCTacticalOrder near = jumpTo(openPointAway(WithinReach * reach));
    lance->HandleTacticalOrder(near, 1, {}, 0);
    CHECK(farthestMove() > WithinReach * reachMeters / 2.0);
}

namespace
{
    /// <summary>The campaign mission whose force has 'Mechs enough for four lances of two.</summary>
    constexpr int32_t EightMechMission = 10;
    constexpr size_t MadeLanceSize = 2;
    /// <summary>F1 to F4, each lance's key.</summary>
    constexpr std::array<int16_t, 4> LanceKeys = {0x3b, 0x3c, 0x3d, 0x3e};

    void PressKey(int16_t scanCode, uint32_t modifiers = 0)
    {
        SendKey(scanCode, modifiers);
        SendKey(scanCode, modifiers, false);
    }

    /// <summary>The player's 'Mechs in play.</summary>
    std::vector<std::shared_ptr<MCMover>> ForceMechs()
    {
        std::vector<std::shared_ptr<MCMover>> mechs;

        for (const int32_t part : SelectWholeForce())
        {
            const auto mover = std::static_pointer_cast<MCMover>(ObjectList()->FindObjectFromPart(part));

            if (mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech)
            {
                mechs.push_back(mover);
            }
        }

        return mechs;
    }

    /// <summary>Makes four lances of two of the force's 'Mechs, as MAKE LANCE does.</summary>
    /// <returns>Their units' part ids, a lance after another.</returns>
    std::vector<int32_t> MakeFourLances(MCTacticalInterface& iface)
    {
        const std::vector<std::shared_ptr<MCMover>> mechs = ForceMechs();
        REQUIRE(mechs.size() >= LanceKeys.size() * MadeLanceSize);
        std::vector<int32_t> parts;

        for (size_t lance = 0; lance < LanceKeys.size(); lance++)
        {
            const auto first = mechs.begin() + static_cast<ptrdiff_t>(lance * MadeLanceSize);
            const std::vector<std::shared_ptr<MCMover>> members(first, first + static_cast<ptrdiff_t>(MadeLanceSize));
            iface.SetUnit(static_cast<int32_t>(lance), members, 0);
            iface.Battle().SetLinked(static_cast<int32_t>(lance), true);

            for (const std::shared_ptr<MCMover>& member : members)
            {
                parts.push_back(member->PartId);
            }
        }

        return parts;
    }

    /// <summary>The orders a click on the ground gives what <paramref name="pick"/> picks.</summary>
    std::vector<MCRecordedOrder> OrdersOf(MCTacticalInterface& iface, const std::function<void()>& pick)
    {
        const auto sink = std::make_shared<MCRecordingOrderSink>();
        iface.SetOrderSink(sink);
        pick();
        iface.SetMode(MCInterfaceMode::None);
        iface.MouseTarget = MCMouseTarget::Nothing;
        iface.MouseObject.reset();
        const auto [x, y] = ViewCentre();
        Click(x, y);
        iface.SetOrderSink(nullptr);
        return sink->Orders;
    }
}

/// <summary>
/// OB-068 (fixed): four lances made with MAKE LANCE (Ctrl+F1 to F4) and picked by their keys all take the order,
/// whichever is picked last. Red before: the last one's 'Mechs lit up as picked and stood where they were.
/// </summary>
TEST_CASE_ISOLATED("game: four lances made by the player and picked by their keys all take the order")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(EightMechMission));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    MakeFourLances(*iface);

    // Each lance picked last in turn: the first by its key alone, then the others added with Shift.
    for (size_t start = 0; start < LanceKeys.size(); start++)
    {
        const MCTest::Scope scope(std::format("the first picked is lance {}", start + 1));
        std::vector<int32_t> told;

        for (const MCRecordedOrder& order : OrdersOf(*iface,
                                                     [start]
                                                     {
                                                         for (size_t i = 0; i < LanceKeys.size(); i++)
                                                         {
                                                             PressKey(LanceKeys[(start + i) % LanceKeys.size()],
                                                                      i == 0 ? 0 : KeyShift);
                                                         }
                                                     }))
        {
            if (order.ToLance)
            {
                told.push_back(order.Subject);
            }
        }

        std::ranges::sort(told);
        CHECK((told == std::vector<int32_t>{0, 1, 2, 3}));
    }
}

/// <summary>
/// OB-311 (fixed): the 'Mechs of a lance broken up with BREAK UP LANCES (F5) stay picked, and take the next order. Red
/// before: they stayed lit, and the order went to the lance they had left.
/// </summary>
TEST_CASE_ISOLATED("game: a lance picked and broken up takes the next order as its units")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int16_t BreakUpLances = 0x3f;
    REQUIRE(MCTestGame::StartMission(EightMechMission));
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(iface != nullptr);
    const std::vector<int32_t> parts = MakeFourLances(*iface);
    std::vector<int32_t> picked;
    std::vector<int32_t> told;

    // The first two lances, so more than one is broken up at once.
    for (const MCRecordedOrder& order : OrdersOf(*iface,
                                                 [&]
                                                 {
                                                     PressKey(LanceKeys[0]);
                                                     PressKey(LanceKeys[1], KeyShift);
                                                     PressKey(BreakUpLances);
                                                     picked = iface->SelectedMovers;
                                                 }))
    {
        CHECK(!order.ToLance);
        told.push_back(order.Subject);
    }

    std::vector<int32_t> expected(parts.begin(), parts.begin() + static_cast<ptrdiff_t>(2 * MadeLanceSize));
    std::ranges::sort(expected);
    std::ranges::sort(picked);
    std::ranges::sort(told);
    CHECK((picked == expected));
    CHECK((told == expected));
    CHECK_EQ(HomeCommander()->GetGroup(0)->NumMovers(), 0);
    CHECK_EQ(HomeCommander()->GetGroup(1)->NumMovers(), 0);

    // The lances left as they were go on being ordered whole.
    const std::vector<MCRecordedOrder> toThird = OrdersOf(*iface, [] { PressKey(LanceKeys[2]); });
    REQUIRE_EQ(toThird.size(), size_t{1});
    CHECK(toThird[0].ToLance);
    CHECK_EQ(toThird[0].Subject, 2);
}

namespace
{
    constexpr uint8_t LanceJets = 4;
    /// <summary>How far, in jumps, a point well within a 'Mech's jump is, one well out of it, and two 'Mechs side by side.</summary>
    constexpr float WellWithin = 0.5f;
    constexpr float WellPast = 3.0f;
    constexpr float SideBySide = 0.25f;
    /// <summary>1998's keys: J picks a jump, F11 held queues one.</summary>
    constexpr int16_t JumpKey = 0x24;
    constexpr int16_t ForceJumpKey = 0x57;

    /// <summary>
    /// Mission 10 with the player's 'Mechs given jump jets, seen from furthest out, for the lances of
    /// <see cref="Make"/> (each picked with its key, F1 to F4).
    /// </summary>
    struct JumpingLances
    {
        JumpingLances()
        {
            REQUIRE(MCTestGame::StartMission(EightMechMission));
            Iface = TacticalInterface();
            REQUIRE(Iface != nullptr);
            Mechs = ForceMechs();
            REQUIRE(Mechs.size() >= size_t{8});

            for (const std::shared_ptr<MCMover>& mech : Mechs)
            {
                std::static_pointer_cast<MCBattleMech>(mech)->NumJumpJets = LanceJets;
            }

            Reach = Mechs[0]->GetJumpRange();
        }

        ~JumpingLances()
        {
            Iface->SetOrderSink(nullptr);
            MCFixedZoomHeight = ZoomWas;
        }

        JumpingLances(const JumpingLances&) = delete;
        JumpingLances& operator=(const JumpingLances&) = delete;

        /// <summary>Makes <paramref name="units"/>, the first its leader, lance <paramref name="lance"/>, and picks it.</summary>
        void Make(size_t lance, const std::vector<std::shared_ptr<MCMover>>& units) const
        {
            Iface->SetUnit(static_cast<int32_t>(lance), units, 0);
            REQUIRE(Iface->Battle().IsLinked(static_cast<int32_t>(lance)));
            Pick(lance);
        }

        static void Pick(size_t lance) { PressKey(LanceKeys[lance]); }

        static void Lose(MCMover& unit)
        {
            unit.GetObjectType()->HandleDestruction(unit, 0);
            REQUIRE(unit.IsDisabled() != 0);
        }

        /// <summary>
        /// A point a jump can go to, <see cref="WellWithin"/> one from <paramref name="from"/>, that the mouse can point at:
        /// nothing over it on the screen, and nobody standing there.
        /// </summary>
        MCVector3D Spot(const MCVector3D& from) const
        {
            LookAt(from);
            return OpenPointAway(from, WellWithin * Reach,
                                 [this](const MCVector3D& at)
                                 {
                                     const auto [x, y] = OnScreen(at);
                                     MCScreenInput::SendMouse(7, x, y, false);
                                     return ScreenWindow()->FindObject(x, y) == MCMainView() &&
                                            Iface->MouseTarget == MCMouseTarget::Nothing;
                                 });
        }

        /// <summary>Whether the interface takes a jump to <paramref name="spot"/>, queued or not (the cursor's own check).</summary>
        bool Takes(const MCVector3D& spot, bool queued = false) const
        {
            return Iface->CanSelectionJumpTo(spot, nullptr, queued);
        }

        /// <summary>
        /// Clicks a jump to <paramref name="spot"/> with J, or queues one with F11 held, the mouse moved there first.
        /// </summary>
        void Click(const MCVector3D& spot, bool queued = false) const
        {
            LookAt(spot);
            ClickInView(spot, queued);
        }

        /// <summary>
        /// The orders a jump queued to <paramref name="spot"/> gives with <paramref name="under"/> under the mouse, given to
        /// nobody.
        /// </summary>
        std::vector<MCRecordedOrder> QueuedOver(const MCVector3D& spot,
                                                const std::shared_ptr<MCGameObject>& under) const
        {
            const auto sink = std::make_shared<MCRecordingOrderSink>();
            LookAt(spot);
            const auto [x, y] = OnScreen(spot);
            SendKey(ForceJumpKey);
            MCScreenInput::SendMouse(7, x, y, false);
            REQUIRE(Iface->ForcedOrder == MCForcedOrder::Jump);
            Iface->MouseObject = under;
            Iface->SetOrderSink(sink);
            MCScreenInput::SendMouse(1, x, y, true);
            Iface->SetOrderSink(nullptr);
            MCScreenInput::SendMouse(4, x, y, false);
            SendKey(ForceJumpKey, 0, false);
            return sink->Orders;
        }

        /// <summary><see cref="Click"/>, the view on <paramref name="spot"/> already.</summary>
        static void ClickInView(const MCVector3D& spot, bool queued)
        {
            const auto [x, y] = OnScreen(spot);
            const int16_t key = queued ? ForceJumpKey : JumpKey;
            SendKey(key);
            MCScreenInput::SendMouse(7, x, y, false);
            MCScreenInput::SendMouse(1, x, y, true);
            MCScreenInput::SendMouse(4, x, y, false);
            SendKey(key, 0, false);
        }

        /// <summary>The orders that click gives, given to nobody.</summary>
        std::vector<MCRecordedOrder> Orders(const MCVector3D& spot, bool queued = false) const
        {
            const auto sink = std::make_shared<MCRecordingOrderSink>();
            Iface->SetOrderSink(sink);
            Click(spot, queued);
            Iface->SetOrderSink(nullptr);
            return sink->Orders;
        }

        /// <summary>The part ids a guest's game sends its host as that click queues a jump, given to nobody.</summary>
        std::vector<int32_t> GuestSends(const MCVector3D& spot) const
        {
            const auto sink = std::make_shared<MCRecordingOrderSink>();
            const auto guest = std::make_shared<MCMultiPlayer>();
            guest->IsServer = 0;
            LookAt(spot);
            Iface->SetOrderSink(sink);
            MCGameContext::Current().SetMultiPlayer(guest);
            ClickInView(spot, true);
            MCGameContext::Current().SetMultiPlayer(nullptr);
            Iface->SetOrderSink(nullptr);
            CHECK_EQ(sink->ServerOrders, 1);
            std::ranges::sort(sink->ServerParts);
            return sink->ServerParts;
        }

        /// <summary>Queues a walk to <paramref name="goal"/> on <paramref name="mech"/>'s pilot, not set out on.</summary>
        static void QueueWalk(MCMover& mech, const MCVector3D& goal)
        {
            MCTacticalOrder walk;
            walk.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
            const MCWayPathPoint point{goal, true};
            walk.InitWayPath(std::span(&point, 1));
            walk.Pack();
            REQUIRE_EQ(mech.GetPilot()->AddQueuedTacOrder(walk), 0);
        }

        /// <summary>
        /// Checks that a jump now, or a queued one, is measured from <paramref name="from"/> alone, for the click and the
        /// jump ring alike (each unit is asked as itself and as its lance's).
        /// </summary>
        void MeasuredFrom(const std::vector<MCVector3D>& from, bool queued = false) const
        {
            std::vector<MCJumpReach> jumps;
            Iface->SelectionJumps(queued, jumps);
            const auto at = [](const MCVector3D& a, const MCVector3D& b) { return a.X == b.X && a.Y == b.Y; };

            for (const MCVector3D& point : from)
            {
                CHECK(std::ranges::any_of(jumps, [&](const MCJumpReach& jump) { return at(jump.From, point); }));
            }

            for (const MCJumpReach& jump : jumps)
            {
                CHECK(std::ranges::any_of(from, [&](const MCVector3D& point) { return at(jump.From, point); }));
            }
        }

        std::shared_ptr<MCTacticalInterface> Iface;
        std::vector<std::shared_ptr<MCMover>> Mechs;
        float Reach = 0.0f;

    private:
        static void LookAt(const MCVector3D& at)
        {
            Eye()->SetPosition(at);
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        }

        static std::pair<int32_t, int32_t> OnScreen(const MCVector3D& at)
        {
            const MCVector2D shown = MCMainView()->WorldToScreen(Eye()->Project(at));
            return {static_cast<int32_t>(shown.X), static_cast<int32_t>(shown.Y)};
        }

        float ZoomWas = std::exchange(MCFixedZoomHeight, MCViewWindow::ZoomFurthest);
    };

    /// <summary>The part ids <paramref name="orders"/>, each a jump, went to, unit by unit, in order.</summary>
    std::vector<int32_t> Told(const std::vector<MCRecordedOrder>& orders)
    {
        std::vector<int32_t> told;

        for (const MCRecordedOrder& order : orders)
        {
            CHECK(!order.ToLance);
            CHECK(order.Order.IsJumpOrder());
            told.push_back(order.Subject);
        }

        std::ranges::sort(told);
        return told;
    }
}

/// <summary>
/// OB-317 (fixed): a lance made with MAKE LANCE that has lost a unit jumps where those left can, and they alone go. Red
/// before: a wrecked 'Mech's own reach, from where it lay, refused nearly every jump, and a wrecked vehicle, with none,
/// refused them all. A lance with no 'Mech left that jumps is still refused.
/// </summary>
TEST_CASE_ISOLATED("game: a lance made by the player jumps where those left of it can, its wrecks not asked (OB-317)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t TwentySeconds = 300;
    constexpr double LandsWithinMeters = 15.0;
    const JumpingLances battle;
    MCTacticalInterface& iface = *battle.Iface;
    const std::shared_ptr<MCMover>& lead = battle.Mechs[0];
    const std::shared_ptr<MCMover>& wing = battle.Mechs[1];
    MCVector3D beside = OpenPointAway(lead->GetPosition(), SideBySide * battle.Reach);
    wing->SetPosition(beside);

    // A 'Mech lost far behind, and the lance picked again.
    {
        const MCTest::Scope scope("a wrecked 'Mech");
        const std::shared_ptr<MCMover>& lost = battle.Mechs[2];
        MCVector3D behind = OpenPointAway(lead->GetPosition(), WellPast * battle.Reach);
        lost->SetPosition(behind);
        battle.Make(0, {lead, wing, lost});
        JumpingLances::Lose(*lost);
        JumpingLances::Pick(0);
        REQUIRE(iface.IsSelected(*HomeCommander()->GetGroup(0)));
        const MCVector3D spot = battle.Spot(lead->GetPosition());
        CHECK(iface.CanSelectionJump());
        CHECK(battle.Takes(spot));
        battle.MeasuredFrom({lead->GetPosition(), wing->GetPosition()});
        const std::vector<MCRecordedOrder> orders = battle.Orders(spot);
        REQUIRE_EQ(orders.size(), size_t{1});
        CHECK(orders[0].ToLance);
        CHECK(orders[0].Order.Code == MCTacticalOrderCode::JumpToPoint);

        // Given for good: both left of it land there, and the wreck is told nothing.
        battle.Click(spot);
        CHECK_EQ(lost->GetPilot()->NewTacOrderReceivedOf(MCOrderState::Player), 0);
        const std::array left = {lead, wing};
        std::array<bool, 2> jumped{};

        for (int32_t turn = 0; turn < TwentySeconds; turn++)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);

            for (size_t i = 0; i < left.size(); i++)
            {
                jumped[i] = jumped[i] || std::static_pointer_cast<MCBattleMech>(left[i])->InJump != 0;
            }
        }

        for (size_t i = 0; i < left.size(); i++)
        {
            MCVector3D goal = spot;
            CHECK(jumped[i]);
            CHECK(left[i]->DistanceFrom(goal) < LandsWithinMeters);
        }

        CHECK(!lost->GetPilot()->CurTacOrder.IsJumpOrder());
    }

    // None of those left can jump, and then none is left.
    {
        const MCTest::Scope scope("nobody left who can jump");
        const MCVector3D spot = battle.Spot(lead->GetPosition());
        JumpingLances::Pick(0);
        REQUIRE(battle.Takes(spot));
        std::static_pointer_cast<MCBattleMech>(lead)->NumJumpJets = 0;
        std::static_pointer_cast<MCBattleMech>(wing)->NumJumpJets = 0;
        CHECK(!iface.CanSelectionJump());
        CHECK(!battle.Takes(spot));
        CHECK(battle.Orders(spot).empty());
        std::static_pointer_cast<MCBattleMech>(lead)->NumJumpJets = LanceJets;
        std::static_pointer_cast<MCBattleMech>(wing)->NumJumpJets = LanceJets;
        REQUIRE(battle.Takes(spot));
        JumpingLances::Lose(*lead);
        JumpingLances::Lose(*wing);
        CHECK(!iface.CanSelectionJump());
        CHECK(!battle.Takes(spot));
        CHECK(!battle.Takes(spot, true));
    }
}

/// <summary>
/// OB-317 (fixed): so does one with a wrecked vehicle, which had no reach at all; and one whose leader is lost while it's
/// picked, a 'Mech (its wreck stays among the picked) or a vehicle (JUMP went dim too).
/// </summary>
TEST_CASE_ISOLATED(
    "game: a lance that lost its vehicle, or its leader while picked, jumps where those left can (OB-317)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t MostTurns = 900;
    // As many orders as a queue takes.
    constexpr int32_t FullQueue = 15;
    const JumpingLances battle;
    MCTacticalInterface& iface = *battle.Iface;
    std::vector<std::shared_ptr<MCMover>> vehicles;

    for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId; part++)
    {
        if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part);
            mover != nullptr && mover->ObjectClass == MCObjectClass::GroundVehicle && mover->IsDisabled() == 0)
        {
            vehicles.push_back(mover);
        }
    }

    REQUIRE(vehicles.size() >= size_t{2});

    // (The player's force here has 'Mechs alone: a vehicle of the mission's on a card of the player's.)
    for (const std::shared_ptr<MCMover>& vehicle : std::span(vehicles).first(2))
    {
        if (!iface.IsOurs(vehicle->PartId))
        {
            iface.AddMech(vehicle->PartId, NoLance, true, true);
        }

        REQUIRE(iface.IsOurs(vehicle->PartId));
    }

    {
        const MCTest::Scope scope("a wrecked vehicle");
        const std::shared_ptr<MCMover>& mech = battle.Mechs[0];
        battle.Make(0, {mech, vehicles[0]});
        CHECK(!iface.CanSelectionJump());
        JumpingLances::Lose(*vehicles[0]);
        JumpingLances::Pick(0);
        REQUIRE(iface.IsSelected(*HomeCommander()->GetGroup(0)));
        const MCVector3D spot = battle.Spot(mech->GetPosition());
        CHECK(iface.CanSelectionJump());
        CHECK(battle.Takes(spot));
        battle.MeasuredFrom({mech->GetPosition()});
        CHECK_EQ(battle.Orders(spot).size(), size_t{1});
        CHECK(!battle.Takes(OpenPointAway(mech->GetPosition(), WellPast * battle.Reach)));
    }

    {
        const MCTest::Scope scope("a vehicle leading, lost while picked");
        const std::shared_ptr<MCMover>& mech = battle.Mechs[1];
        battle.Make(1, {vehicles[1], mech});
        JumpingLances::Lose(*vehicles[1]);
        REQUIRE(iface.IsSelected(vehicles[1]->PartId));
        CHECK(iface.CanSelectionJump());
        const MCVector3D spot = battle.Spot(mech->GetPosition());
        CHECK(battle.Takes(spot));
        CHECK((Told(battle.Orders(spot)) == std::vector<int32_t>{mech->PartId}));
    }

    {
        const MCTest::Scope scope("a 'Mech leading, lost while picked");
        const std::shared_ptr<MCMover>& leader = battle.Mechs[2];
        const std::shared_ptr<MCMover>& left = battle.Mechs[3];
        const std::shared_ptr<MCMover>& right = battle.Mechs[4];
        MCVector3D ahead = OpenPointAway(left->GetPosition(), WellPast * battle.Reach);
        MCVector3D beside = OpenPointAway(left->GetPosition(), SideBySide * battle.Reach);
        leader->SetPosition(ahead);
        right->SetPosition(beside);
        battle.Make(2, {leader, left, right});
        JumpingLances::Lose(*leader);
        // As it falls, and once it lies there: its lance is theirs no more, and it is still among the picked.
        const MCVector3D spot = battle.Spot(left->GetPosition());
        CHECK(battle.Takes(spot));

        for (int32_t turn = 0; turn < MostTurns && iface.Battle().IsLinked(2); turn++)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        }

        REQUIRE(!iface.Battle().IsLinked(2));
        REQUIRE(iface.IsSelected(leader->PartId));
        const std::vector<int32_t> two = {left->PartId, right->PartId};
        CHECK(iface.CanSelectionJump());
        CHECK(battle.Takes(spot));
        battle.MeasuredFrom({left->GetPosition(), right->GetPosition()});
        CHECK((Told(battle.Orders(spot)) == two));
        const std::vector<MCRecordedOrder> queued = battle.Orders(spot, true);
        CHECK(std::ranges::all_of(queued, &MCRecordedOrder::Queued));
        CHECK((Told(queued) == two));
        // A guest's host, which would have the wreck take the landing next to the click, is told of the two alone.
        CHECK((battle.GuestSends(spot) == two));

        // Nor does the wreck's queue, full as it fell, keep theirs from taking more.
        for (int32_t i = 0; i < FullQueue; i++)
        {
            JumpingLances::QueueWalk(*leader, spot);
        }

        CHECK((Told(battle.Orders(spot, true)) == two));
    }
}

/// <summary>
/// OB-317 (fixed): a lance with way points queued takes a jump now where its 'Mechs can jump from where they stand, as
/// 'Mechs picked one by one do; a queued jump starts from the last way point. Red before: the lance's were always
/// measured from the last way point.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a lance with way points queued jumps now from where it stands, a queued jump from the last (OB-317)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const JumpingLances battle;
    const std::shared_ptr<MCMover>& lead = battle.Mechs[0];
    const std::shared_ptr<MCMover>& wing = battle.Mechs[1];
    MCVector3D beside = OpenPointAway(lead->GetPosition(), SideBySide * battle.Reach);
    wing->SetPosition(beside);
    battle.Make(0, {lead, wing});
    const MCVector3D first = OpenPointAway(lead->GetPosition(), WellPast * battle.Reach);
    const MCVector3D last = OpenPointAway(first, WellPast * battle.Reach,
                                          [&](const MCVector3D& at)
                                          {
                                              const MCVector3D here = lead->GetPosition();
                                              return std::hypot(at.X - here.X, at.Y - here.Y) > WellPast * battle.Reach;
                                          });
    // Each its own last way point.
    const MCVector3D wingLast = OpenPointAway(last, SideBySide * battle.Reach);
    const MCVector3D here = battle.Spot(lead->GetPosition());
    const MCVector3D there = battle.Spot(last);
    JumpingLances::QueueWalk(*lead, first);
    JumpingLances::QueueWalk(*lead, last);
    JumpingLances::QueueWalk(*wing, first);
    JumpingLances::QueueWalk(*wing, wingLast);

    // Now: from where they stand.
    CHECK(battle.Takes(here));
    CHECK(!battle.Takes(there));
    battle.MeasuredFrom({lead->GetPosition(), wing->GetPosition()});

    // Queued: from the last way point.
    CHECK(battle.Takes(there, true));
    CHECK(!battle.Takes(here, true));
    battle.MeasuredFrom({last, wingLast}, true);
    const std::vector<MCRecordedOrder> queued = battle.Orders(there, true);
    CHECK(std::ranges::all_of(queued, &MCRecordedOrder::Queued));
    CHECK((Told(queued) == std::vector<int32_t>{lead->PartId, wing->PartId}));

    // The click now takes the way points' place.
    const std::vector<MCRecordedOrder> now = battle.Orders(here);
    REQUIRE_EQ(now.size(), size_t{1});
    CHECK(now[0].ToLance);
    battle.Click(here);

    for (const std::shared_ptr<MCMover>& mech : {lead, wing})
    {
        CHECK_EQ(mech->GetPilot()->GetTacOrderQueueSize(), 0);
    }
}

namespace
{
    /// <summary>The map cell <paramref name="at"/> is in.</summary>
    std::pair<int32_t, int32_t> CellOf(const MCVector3D& at)
    {
        int32_t tileR = 0;
        int32_t tileC = 0;
        int32_t cellR = 0;
        int32_t cellC = 0;
        MCScenarioMap::WorldToMapPos(at, tileR, tileC, cellR, cellC);
        return {tileR * MapCellDim + cellR, tileC * MapCellDim + cellC};
    }

    /// <summary>The armor and structure <paramref name="unit"/> has left.</summary>
    int32_t LeftOf(const MCMover& unit)
    {
        int32_t left = 0;

        for (const auto& armor : unit.Armor)
        {
            left += armor.CurArmor;
        }

        for (const auto& part : unit.Body)
        {
            left += static_cast<int32_t>(part.CurInternalStructure);
        }

        return left;
    }
}

/// <summary>
/// OB-329 (fixed): 'Mechs given a jump way point together each land on a spot of their own around it, unhurt, as they do
/// for a jump now. Red before: every one was sent to the point clicked, and each hurt those it came down on.
/// </summary>
TEST_CASE_ISOLATED("game: 'Mechs given a jump way point together land on spots of their own, unhurt (OB-329)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t MostTurns = 900;
    const JumpingLances battle;
    const std::vector<std::shared_ptr<MCMover>> lance(battle.Mechs.begin(), battle.Mechs.begin() + 3);
    MCVector3D second = OpenPointAway(lance[0]->GetPosition(), SideBySide * battle.Reach);
    MCVector3D third = OpenPointAway(lance[0]->GetPosition(), SideBySide * battle.Reach,
                                     [&](const MCVector3D& at) { return CellOf(at) != CellOf(second); });
    lance[1]->SetPosition(second);
    lance[2]->SetPosition(third);
    battle.Make(0, lance);
    const MCVector3D spot = battle.Spot(lance[0]->GetPosition());
    REQUIRE(battle.Takes(spot, true));

    // The orders: a cell each, the first's the one clicked, the same in the packed order a match's players are sent.
    const std::vector<MCRecordedOrder> orders = battle.Orders(spot, true);
    REQUIRE_EQ(orders.size(), lance.size());
    std::set<std::pair<int32_t, int32_t>> cells;

    for (const MCRecordedOrder& given : orders)
    {
        CHECK(given.Queued);
        const std::pair<int32_t, int32_t> cell = CellOf(given.Order.GetWayPoint(0));
        cells.insert(cell);
        MCTacticalOrder sent;
        sent.Reset();
        sent.Data[0] = given.Order.Data[0];
        sent.Data[1] = given.Order.Data[1];
        sent.Unpack();
        CHECK((CellOf(sent.GetWayPoint(0)) == cell));
    }

    CHECK_EQ(cells.size(), lance.size());
    const std::pair<int32_t, int32_t> first = CellOf(orders[0].Order.GetWayPoint(0));
    CHECK((first == CellOf(spot)));

    // Played: they jump, land apart, and none is hurt.
    std::vector<int32_t> before;

    for (const std::shared_ptr<MCMover>& mech : lance)
    {
        before.push_back(LeftOf(*mech));
    }

    battle.Click(spot, true);
    std::set<const MCMover*> jumped;
    const auto landed = [&]
    {
        return jumped.size() == lance.size() &&
               std::ranges::all_of(lance, [](const std::shared_ptr<MCMover>& mech)
                                   { return mech->IsJumping() == 0 && mech->GetPilot()->GetTacOrderQueueSize() == 0; });
    };

    for (int32_t turn = 0; turn < MostTurns && !landed(); turn++)
    {
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);

        for (const std::shared_ptr<MCMover>& mech : lance)
        {
            if (mech->IsJumping() != 0)
            {
                jumped.insert(mech.get());
            }
        }
    }

    REQUIRE(landed());
    std::set<std::pair<int32_t, int32_t>> stood;

    for (size_t i = 0; i < lance.size(); i++)
    {
        stood.insert(CellOf(lance[i]->GetPosition()));
        CHECK_EQ(LeftOf(*lance[i]), before[i]);
    }

    CHECK_EQ(stood.size(), lance.size());
}

/// <summary>
/// OB-329's fix keeps a jump onto an enemy: with one under the mouse, the first unit's way point is the enemy's own spot
/// and the others' are around it.
/// </summary>
TEST_CASE_ISOLATED("game: a jump way point on an enemy still lands the first 'Mech on it (OB-329)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const JumpingLances battle;
    const std::vector<std::shared_ptr<MCMover>> pair(battle.Mechs.begin(), battle.Mechs.begin() + 2);
    MCVector3D second = OpenPointAway(pair[0]->GetPosition(), SideBySide * battle.Reach);
    pair[1]->SetPosition(second);
    battle.Make(0, pair);
    const MCVector3D spot = battle.Spot(pair[0]->GetPosition());
    std::shared_ptr<MCGameObject> enemy;

    for (const std::shared_ptr<MCBaseObject>& object : *ClanMechList())
    {
        if (auto mech = std::static_pointer_cast<MCGameObject>(object); mech->IsDisabled() == 0)
        {
            enemy = std::move(mech);
            break;
        }
    }

    REQUIRE(enemy != nullptr);
    MCVector3D at = spot;
    enemy->SetPosition(at);
    const auto cellsWith = [&](const std::shared_ptr<MCGameObject>& under)
    {
        std::vector<std::pair<int32_t, int32_t>> cells;

        for (const MCRecordedOrder& given : battle.QueuedOver(spot, under))
        {
            cells.push_back(CellOf(given.Order.GetWayPoint(0)));
        }

        REQUIRE_EQ(cells.size(), pair.size());
        CHECK((cells[0] != cells[1]));
        return cells;
    };

    CHECK((cellsWith(enemy)[0] == CellOf(spot)));

    // Not under the mouse: a spot beside it, as a jump now to the ground there.
    CHECK((cellsWith(nullptr)[0] != CellOf(spot)));
}
