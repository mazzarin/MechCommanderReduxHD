#include "stdafx.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "iface/MCBattleModel.h"
#include "iface/MCInterfaceTypes.h"
#include "iface/MCMechBar.h"
#include "iface/MCTacticalInterface.h"
#include "object/MCGroundVehicle.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCMover.h"
#include "object/MCMoverGameSystem.h"
#include "object/MCMechWarrior.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "terrain/MCTerrain.h"
#include "terrain/MCTacticalMap.h"

using namespace MCScreenInput;

/// <summary>
/// The tactical map's video window shows the idle picture, and while a pilot speaks on the radio the pilot's name over
/// it, with a line from the window to the pilot's unit on the map. Recorded on the code before the window drew itself
/// each frame (renderer phase 3, step 4).
/// </summary>
TEST_CASE_ISOLATED("game: the tactical map's video window matches the pre-renderer frames")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(map != nullptr);
    REQUIRE(map->VideoWindow != nullptr);
    std::shared_ptr<MCMover> mover = GetMoverFromPartId(0x200);
    REQUIRE(mover != nullptr);
    std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
    REQUIRE(pilot != nullptr);

    uint32_t presents = 0x811c9dc5;
    REQUIRE(MCInput::Display() != nullptr);
    MCTestGame::OnPresent = [&] { presents = (presents ^ ScreenHash()) * 0x01000193; };

    const auto settle = [](std::string_view name)
    {
        for (int32_t frame = 0; frame < 10; frame++)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }

        const uint32_t hash = ScreenHash();
        SaveShot(std::format("video {}", name), hash);
        return hash;
    };

    // (Recorded again for OB-182: the map's objective numbers at the font's double scale under the hover tag; and for
    // OB-310: the palette's arrow pushed over the open palette.)
    CHECK_EQ(settle("idle"), 0x3a7de7f1u);
    map->VideoWindow->SetStar(pilot);
    CHECK_EQ(settle("speaking"), 0xf4fbe1a9u);
    map->VideoWindow->SetStar(nullptr);
    CHECK_EQ(settle("done"), 0x553b5b46u);
    MCTestGame::OnPresent = nullptr;
    CHECK_EQ(presents, 0xe9271292u);
}

namespace
{
    void Frames(int32_t frames)
    {
        for (int32_t frame = 0; frame < frames; frame++)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }
    }

    /// <summary>Frames enough for a page or a change on it to be drawn.</summary>
    constexpr int32_t DrawnFrames = 10;
}

/// <summary>
/// The DATA page shows a vehicle as a pilot comes aboard (a prison captured): the next draw listed the newcomer with a
/// picture never loaded, and crashed.
/// </summary>
TEST_CASE_ISOLATED("game: DATA draws a pilot who comes aboard the vehicle it shows")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCGroundVehicle> vehicle;

    for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId && vehicle == nullptr; partId++)
    {
        vehicle = std::dynamic_pointer_cast<MCGroundVehicle>(GetMoverFromPartId(partId));
    }

    REQUIRE(vehicle != nullptr);
    vehicle->Seats = 2;
    REQUIRE(vehicle->Passengers[0].expired());
    TacticalInterface()->ShowUnitData(vehicle->PartId);
    Frames(DrawnFrames);
    const uint32_t empty = ScreenHash();

    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(mech != nullptr);
    REQUIRE(mech->GetPilot() != nullptr);
    // The second seat: the pictures are loaded by seat.
    vehicle->Passengers[1] = mech->GetPilot();
    Frames(DrawnFrames);
    CHECK(ScreenHash() != empty);
    CHECK(TacticalInterface()->Battle().DataObject.lock().get() == vehicle.get());
}

namespace
{
    /// <summary>An object that doesn't move with a part of its own (a building), the first in the default list.</summary>
    std::shared_ptr<MCBaseObject> FixedObject()
    {
        for (const std::shared_ptr<MCBaseObject>& object : ObjectList()->DefaultList())
        {
            if (!IsMoverClass(object->ObjectClass) && object->PartId > 0 &&
                ObjectList()->FindObjectFromPart(object->PartId) == object)
            {
                return object;
            }
        }

        return nullptr;
    }
}

/// <summary>
/// DATA open on a 'Mech, then asked for something that doesn't move (a click on a friendly train's car): the 'Mech stays
/// on the page with its pilot's picture, where the picture went and the next draw crashed.
/// </summary>
TEST_CASE_ISOLATED("game: DATA keeps its 'Mech when asked for an object that isn't a unit")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(mech != nullptr);
    TacticalInterface()->ShowUnitData(mech->PartId);
    Frames(DrawnFrames);
    const std::shared_ptr<MCBaseObject> fixed = FixedObject();
    REQUIRE(fixed != nullptr);
    TacticalInterface()->SetDataUnit(fixed->PartId);
    TacticalMap()->RefreshPage();
    Frames(DrawnFrames);
    CHECK(TacticalInterface()->Battle().DataObject.lock().get() == mech.get());
}

/// <summary>
/// DATA on a 'Mech, closed, and something that doesn't move taken (a train's car clicked with no unit picked; here a
/// building): DATA keeps its 'Mech, and opens on it with its pilot's picture, and so in MODERN, which has no tactical
/// map. It took the object and opened on an empty page under the 'Mech's buttons and picture, which a save's load showed
/// without them.
/// </summary>
TEST_CASE_ISOLATED("game: DATA keeps its 'Mech when an object that isn't a unit is taken while DATA is closed")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(mech != nullptr);
    MCTacticalInterface& iface = *TacticalInterface();
    iface.ShowUnitData(mech->PartId);
    Frames(DrawnFrames);
    iface.ShowPage(MCTacmapPage::Map);
    Frames(DrawnFrames);
    const std::shared_ptr<MCBaseObject> fixed = FixedObject();
    REQUIRE(fixed != nullptr);

    iface.SetDataUnit(fixed->PartId);
    CHECK(iface.Battle().DataObject.lock().get() == mech.get());
    iface.ShowPage(MCTacmapPage::Info);
    Frames(DrawnFrames);
    CHECK(iface.Battle().DataObject.lock().get() == mech.get());
    REQUIRE(TacticalMap()->InfoPorts[0] != nullptr);
    CHECK(TacticalMap()->InfoPorts[0]->SharedFrame() != nullptr);

    // MODERN: the battle model's own rule.
    GInterfaceStyle = std::to_underlying(MCInterfaceStyle::Modern);
    iface.FollowStyleSetting();
    REQUIRE(iface.Style() == MCInterfaceStyle::Modern);
    iface.ShowPage(MCTacmapPage::Map);
    iface.SetDataUnit(fixed->PartId);
    CHECK(iface.Battle().DataObject.lock().get() == mech.get());
}

/// <summary>
/// A pilot's video whose unit the mission takes away, as it starts and while it plays: the name shows with no unit to
/// point to, where the window read through none and crashed.
/// </summary>
TEST_CASE_ISOLATED("game: a pilot's video plays on when the mission takes the pilot's unit away")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(map != nullptr);
    REQUIRE(map->VideoWindow != nullptr);
    const std::shared_ptr<MCMover> mover = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(mover != nullptr);
    const std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
    REQUIRE(pilot != nullptr);
    const std::shared_ptr<MCGameObject> vehicle = pilot->GetVehicle();

    // Gone as it plays.
    map->VideoWindow->SetStar(pilot);
    Frames(1);
    pilot->Vehicle.reset();
    map->VideoWindow->Update();
    map->VideoWindow->Display();
    CHECK(TacticalInterface()->Battle().Speaker.lock().get() == pilot.get());
    map->VideoWindow->SetStar(nullptr);
    CHECK(TacticalInterface()->Battle().Speaker.expired());

    // Gone before it starts.
    map->VideoWindow->SetStar(pilot);
    CHECK_EQ(TacticalInterface()->MechBar->VideoId, -1);
    map->VideoWindow->SetStar(nullptr);
    pilot->Vehicle = vehicle;
}

/// <summary>
/// A mission ends with a pilot's card lit red for the radio and another under the mouse: the 'Mech bar, the game's for
/// every mission, starts the next (RETRY, REPLAY or the next) with no card lit. Its frames stayed on their part ids,
/// and the next mission's units of those ids showed them till the radio or the mouse changed them.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's end leaves no card lit on the 'Mech bar for the next")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCMechBar> bar = TacticalInterface()->MechBar.Lock();
    REQUIRE(bar != nullptr);
    bar->VideoId = MCMover::FirstPartId;
    bar->HighlightId = MCMover::FirstPartId + 1;
    // As the mission's end (EndScenario) has it.
    bar->CleanUp();
    CHECK_EQ(bar->VideoId, -1);
    CHECK_EQ(bar->HighlightId, -1);
}
