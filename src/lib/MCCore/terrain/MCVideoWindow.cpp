#include "stdafx.h"
#include "terrain/MCVideoWindow.h"
#include "engine/MCFont.h"
#include "gui/MCGuiPort.h"
#include "iface/MCBattleModel.h"
#include "iface/MCClassicWords.h"
#include "iface/MCMechBar.h"
#include "iface/MCTacticalInterface.h"
#include "main/MCMissionGlobals.h"
#include "object/MCBigGameObject.h"
#include "object/MCMechWarrior.h"
#include "object/MCMoverGameSystem.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfxFunctions.h"

namespace
{
    /// <summary>The speaking pilot's callsign over the video: its place and the palette's colour 1998 wrote it in.</summary>
    constexpr int32_t CallsignX = 3;
    constexpr int32_t CallsignY = 3;
    constexpr uint8_t CallsignColor = 0xe3;
}

auto MCVideoWindow::Init(int32_t xPos, int32_t yPos, int32_t w, int32_t h, std::string_view fileName) -> int32_t
{
    // The speaker starts with the battle model, cleared as the scenario loads.
    return MCGuiObject::Init(xPos, yPos, w, h, fileName);
}

auto MCVideoWindow::Draw() -> void
{
    // The picture (the original painted it when no pilot spoke, and a name stayed over it until then).
    if (BackgroundPort != nullptr)
    {
        BackgroundPort->CopyTo(DisplayPort->Frame(), 0, 0, true);
    }

    const std::shared_ptr<MCMechWarrior> star = TacticalInterface()->Battle().Speaker.lock();

    if (star == nullptr)
    {
        return;
    }

    // The pilot's name.
    LineFont()->Scaled = false;
    LineFont()->Scale = 1.0f;
    FillBox(1, 1, static_cast<int16_t>(Width() - 2), 0xb, 0x10);

    // Port-only (Redux HD): in CLASSIC, in the menus' letters (MCClassicWords).
    if (!MCClassicWords::Take(CallsignColor, star->Callsign, GlobalX() + CallsignX, GlobalY() + CallsignY))
    {
        LineFont()->Print(CallsignX, CallsignY, star->Callsign, CallsignColor, DisplayPort->Frame());
    }

    LineFont()->Scale = 2.0f;
    LineFont()->Scaled = true;
}

auto MCVideoWindow::Update() -> void
{
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    const std::shared_ptr<MCMechWarrior> star = iface != nullptr ? iface->Battle().Speaker.lock() : nullptr;

    if (star == nullptr)
    {
        return;
    }

    // Blink the pilot's unit on the mech bar: each update, once half a second has passed since the pilot started.
    if (BlinkTime + 0.5 < ScenarioTime)
    {
        BlinkOn = !BlinkOn;
        const std::shared_ptr<MCGameObject> vehicle = star->GetVehicle();
        iface->MechBar->VideoId = BlinkOn && vehicle != nullptr ? vehicle->PartId : -1;
    }

    // Track the unit on the tactical map.
    TrackStar(StarMapX, StarMapY);
    AnchorX = static_cast<float>(Width() / 2 + GlobalX());
    AnchorY = static_cast<float>(GlobalY());
}

auto MCVideoWindow::TrackStar(float& mapX, float& mapY) -> void
{
    // The unit on the tactical map, or the window's anchor (its bottom centre) when it is off the map area.
    // Port fix: or gone, the mission having taken it away as its pilot spoke (the original read through none).
    const std::shared_ptr<MCMechWarrior> star = TacticalInterface()->Battle().Speaker.lock();
    const std::shared_ptr<MCGameObject> vehicle = star != nullptr ? star->GetVehicle() : nullptr;

    if (vehicle == nullptr)
    {
        mapX = static_cast<float>(Width() / 2 + GlobalX());
        mapY = static_cast<float>(GlobalY());
        return;
    }

    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    MCVector3D position = vehicle->GetPosition();
    map->WorldToTacMap(position, true);
    mapX = static_cast<float>(map->GlobalX()) + position.X;
    mapY = static_cast<float>(map->GlobalY()) + position.Y;

    if (mapX < 6.0f || mapX > 136.0f || mapY < 34.0f || mapY > 164.0f)
    {
        mapX = static_cast<float>(Width() / 2 + GlobalX());
        mapY = static_cast<float>(GlobalY());
    }
}

auto MCVideoWindow::Display() -> void
{
    // The line from the window to the unit, which it follows. (The original's line ran to where the unit was when
    // the window last painted, and from where the window was the paint before.)
    if (!TacticalInterface()->Battle().Speaker.expired())
    {
        float mapX = 0.0f;
        float mapY = 0.0f;
        TrackStar(mapX, mapY);
        VfxLineDraw(TacticalMap()->Frame(), Width() / 2 + GlobalX(), GlobalY(), static_cast<int32_t>(mapX),
                    static_cast<int32_t>(mapY), 0x1f);
    }

    MCGuiObject::Display();
}

auto MCVideoWindow::SetStar(std::shared_ptr<MCMechWarrior> newStar) -> void
{
    // The sound system's end ends its message after the game's interface is gone (the context's teardown): no speaker
    // is left to clear then.
    if (TacticalInterface() == nullptr)
    {
        return;
    }

    if (newStar != nullptr)
    {
        BlinkOn = false;
        TacticalInterface()->Battle().Speaker = newStar;
        BlinkTime = static_cast<float>(ScenarioTime - 0.5);
        const std::shared_ptr<MCGameObject> vehicle = newStar->GetVehicle();
        TacticalInterface()->MechBar->VideoId = vehicle != nullptr ? vehicle->PartId : -1;
        Update();
        return;
    }

    if (const std::shared_ptr<MCMechWarrior> star = TacticalInterface()->Battle().Speaker.lock(); star != nullptr)
    {
        TacticalInterface()->MechBar->VideoId = -1;

        if (const std::shared_ptr<MCGameObject> vehicle = star->GetVehicle(); vehicle != nullptr)
        {
            vehicle->SetSelected(TacticalInterface()->IsSelected(vehicle->PartId) ? 1 : 0);
        }
    }

    TacticalInterface()->Battle().Speaker.reset();
    Update();
}
