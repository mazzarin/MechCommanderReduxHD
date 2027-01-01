#include "stdafx.h"
#include "iface/MCFriendlyMechIcon.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCCamera.h"
#include "camera/MCMainWindow.h"
#include "gui/MCGuiFont.h"
#include "gui/MCFloatHelp.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCommandParser.h"
#include "iface/MCMechBar.h"
#include "iface/MCOrderSink.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFatal.h"
#include "lib/MCFile.h"
#include "main/MCGamePaths.h"
#include "main/MCMissionGlobals.h"
#include "network/MCMultiPlayer.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectType.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCTacticalMap.h"
#include "vfx/MCVfxFunctions.h"
#include "sprite/MCShapeFile.h"

namespace
{
    /// <summary>The art file's picture (MCGuiSystem::ArtFile) of a wounded pilot's portrait.</summary>
    constexpr int32_t WoundedPilotPicture = 3;
    /// <summary>The art file's picture of a dead or missing pilot's portrait.</summary>
    constexpr int32_t DeadPilotPicture = 4;
    /// <summary>Where a card writes its callsign or vehicle's name on its lance's plate.</summary>
    constexpr int32_t NameX = 5;
    constexpr int32_t NameY = 3;
    /// <summary>The plate's last column, its colour filled from column 2.</summary>
    constexpr int16_t PlateRight = 0x31;
    static_assert(PlateRight + 1 - NameX == MCFriendlyMechIcon::NameRoom);

    /// <summary>
    /// OB-308 (fixed): shorter names for the vehicles whose own overrun their card's plate, as the game's own Mbl Artlry
    /// and Elem. Carrier are shortened.
    /// </summary>
    constexpr std::pair<std::string_view, std::string_view> ShortNames[] = {
        {"Armored Car", "Armd Car"},        {"LRM Carrier", "LRM Carr."},       {"SRM Carrier", "SRM Carr."},
        {"Elem. Carrier", "Elem. Carr."},   {"Artillery Loader", "Artlry Ldr"}, {"Towed Turret", "Towed Trt"},
        {"AeroSpace Spotter", "Aero Sptr"}, {"Ordnance Truck", "Ord. Truck"},   {"Lt. Transport", "Lt. Transp."},
        {"Semi-Tractor", "Semi-Trctr"},     {"Armed Flatbed", "Armd Fltbd"},    {"Armed Farm Truck", "Armd Farm"},
        {"Salvage Truck", "Salv. Truck"},   {"Ammo Truck", "Ammo Trk"},
    };
}

auto MCFriendlyMechIcon::CardName(std::string_view name) -> std::string_view
{
    const auto* const shorter =
        std::ranges::find(ShortNames, name, &std::pair<std::string_view, std::string_view>::first);
    return shorter != std::ranges::end(ShortNames) ? shorter->second : name;
}

auto MCFriendlyMechIcon::Init(int32_t xPos, int32_t yPos, int32_t width, int32_t height, std::string_view bitmapName)
    -> int32_t
{
    ShowingWoundedPilot = false;
    ShowingDeadPilot = false;
    const int32_t result = MCMechIcon::Init(xPos, yPos, width, height, bitmapName);

    if (result != 0)
    {
        return result;
    }

    PilotImage = std::make_unique<MCGuiPort>();
    PilotPictureShown.clear();
    DiagramX = 6;
    DiagramY = 0x10;
    return 0;
}

auto MCFriendlyMechIcon::OnDestroy() -> void
{
    PilotImage.reset();
    IconBackground.reset();
    MCMechIcon::OnDestroy();
}

auto MCFriendlyMechIcon::Enter() -> void
{
    std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    MCFloatHelp& tag = *iface->FloatingTags[0];
    const auto bar = std::static_pointer_cast<MCMechBar>(ParentObject());
    const auto shown = std::static_pointer_cast<MCGameObject>(LockObject(Mover));
    bar->HighlightId = PartId;
    bar->Draw();

    // The pilot's tag, shown when the mover was seen this turn.
    if (shown != nullptr && Unit->Active && shown->GetPilot() != nullptr)
    {
        MCTacticalInterface::TagMover(tag, *shown);

        if (shown->GetWindowsVisible() == Turn)
        {
            tag.ShowGuiWindow(true);
        }
    }

    // The cursor for the current mode (an attack mode with no armed mover selected leaves it as it is).
    iface->EnterCard(shown);

    MCGuiObject::Enter();
}

auto MCFriendlyMechIcon::Draw() -> void
{
    DrawIcon(*DisplayPort);
}

auto MCFriendlyMechIcon::UpdateModel() -> void
{
    MCMechIcon::UpdateModel();
    const auto shown = std::static_pointer_cast<MCGameObject>(LockObject(Mover));

    if (shown == nullptr || !Unit->Active)
    {
        return;
    }

    std::shared_ptr<MCMechWarrior> pilot = shown->GetPilot();

    if (pilot == nullptr)
    {
        return;
    }

    // Wounded (6 or more wounds), then dead or gone: the portrait changes once. (The original did this as it drew
    // the pilot.)
    if (6.0f <= pilot->Wounds && !ShowingWoundedPilot)
    {
        PilotImage->Init(WoundedPilotPicture);
        PilotPictureShown.clear();
        ShowingWoundedPilot = true;
    }

    const int32_t status = pilot->Status;

    if ((status == 3 || status == 5 || status == 6) && !ShowingDeadPilot)
    {
        PilotImage->Init(DeadPilotPicture);
        PilotPictureShown.clear();
        ShowingDeadPilot = true;
    }
}

auto MCFriendlyMechIcon::DrawIcon(MCGuiPort& target) -> void
{
    // The icon's picture held its background, drawn over each time.
    if (IconBackground != nullptr)
    {
        IconBackground->CopyTo(target.Frame(), 0, 0, false);
    }

    const auto shown = std::static_pointer_cast<MCMover>(LockObject(Mover));
    DrawWeapon(target);
    MCMechIcon::DrawIcon(target);
    FillPortBox(target, 2, 2, PlateRight, 9, LanceColors[Unit->Lance]);

    // A vehicle with a name shows it instead of its pilot. OB-308 (fixed): a name too long for the plate shortened, and
    // one the table doesn't know (a mod's) cut at the plate's end; the original wrote 14 of them past it, cut off at the
    // card's (Ammo Truc).
    if (shown->ObjectClass == MCObjectClass::GroundVehicle)
    {
        WhiteFont->WriteString(target.Frame(), NameX, NameY, CardName(shown->GetIfaceName()), NameRoom);
        return;
    }

    DrawPilot(target);
}

auto MCFriendlyMechIcon::Display() -> void
{
    if (Unit->Active)
    {
        MCMechIcon::Display();
    }
}

auto MCFriendlyMechIcon::DrawBox(uint8_t color, int32_t left, int32_t top, int32_t right, int32_t bottom) -> void
{
    if (TacticalInterface()->MechBar->Dancing)
    {
        return;
    }

    if (left == -1)
    {
        left = 0;
    }

    if (top == -1)
    {
        top = 0;
    }

    if (right == -1)
    {
        right = Width() - 1;
    }

    if (bottom == -1)
    {
        bottom = Height() - 1;
    }

    VfxLineDraw(Frame(), left, top, right, top, color);
    VfxLineDraw(Frame(), left, top, left, bottom, color);
    VfxLineDraw(Frame(), left, bottom, right, bottom, color);
    VfxLineDraw(Frame(), right, top, right, bottom, color);
}

auto MCFriendlyMechIcon::DrawPilot(MCGuiPort& target) -> void
{
    const auto shown = std::static_pointer_cast<MCGameObject>(LockObject(Mover));

    if (shown == nullptr || !Unit->Active)
    {
        return;
    }

    std::shared_ptr<MCMechWarrior> pilot = shown->GetPilot();

    if (pilot == nullptr)
    {
        return;
    }

    // The health bar loses 3 pixels per wound from its right end.
    if (0.0f < pilot->Wounds)
    {
        const auto left = static_cast<int16_t>(47.0f - pilot->Wounds * 3.0f);
        FillPortBox(target, left, 0xb, 0x30, 0xd, 0x10);
    }

    VfxPaneCopy(PilotImage->Frame(), 0, 0, target.Frame(), 0x1c, 0xe, 0xfff);

    if (shown->ObjectClass == MCObjectClass::BattleMech && !pilot->Callsign.empty())
    {
        WhiteFont->WriteString(target.Frame(), NameX, NameY, pilot->Callsign.data(), -1);
    }
}

auto MCFriendlyMechIcon::DrawWeapon(MCGuiPort& target) -> void
{
    // The bar runs from x 2 on a mech (beside the portrait), from 0xd otherwise.
    int32_t start = 2;
    const auto shown = std::static_pointer_cast<MCMover>(LockObject(Mover));

    if (shown == nullptr || shown->ObjectClass != MCObjectClass::BattleMech)
    {
        FillPortBox(target, 2, 0xb, 0x2e, 0xc, 0x10);
        start = 0xd;
    }
    else
    {
        FillPortBox(target, 2, 0xb, 0x1b, 0xc, 0x10);
    }

    if (shown == nullptr)
    {
        return;
    }

    const float effectiveness = shown->GetTotalEffectiveness();
    int32_t length = static_cast<int16_t>(std::floor(static_cast<double>(effectiveness) * 25.0));

    if (length == 0 && 0.001 < static_cast<double>(effectiveness))
    {
        length = 3;
    }

    uint32_t color;

    if (effectiveness < 0.5f)
    {
        color = effectiveness <= 0.2f ? 0xef : 0xf2;
    }
    else
    {
        color = 0xe;
    }

    if (length == 0)
    {
        return;
    }

    // A two-pixel bar, lit on its top and left, shaded (colour - 1) on its bottom and right.
    const int32_t end = length + start;
    VfxLineDraw(target.Frame(), start, 0xb, start, 0xc, color);
    VfxLineDraw(target.Frame(), start, 0xb, end, 0xb, color);
    VfxLineDraw(target.Frame(), start + 1, 0xc, end, 0xc, color - 1);
    VfxLineDraw(target.Frame(), end, 0xb, end, 0xc, color - 1);
}

auto MCFriendlyMechIcon::SetID(int32_t newPartId) -> void
{
    std::shared_ptr<MCBaseObject> object = ObjectList()->FindObjectFromPart(newPartId);

    if (object == nullptr)
    {
        return;
    }

    const MCObjectClass objectClass = object->ObjectClass;

    if (objectClass != MCObjectClass::BattleMech && objectClass != MCObjectClass::GroundVehicle &&
        objectClass != MCObjectClass::Elemental && objectClass != MCObjectClass::Mover)
    {
        return;
    }

    std::string shapeName;

    if (objectClass == MCObjectClass::BattleMech)
    {
        DiagramX = 2;
        DiagramY = 0xe;
        shapeName = std::format("mi{:02}", object->GetObjectType()->IconNumber);
    }
    else
    {
        DiagramX = 0xe;
        DiagramY = 0xe;
        shapeName = std::format("vi{}", object->GetObjectType()->IconNumber);
    }

    // Port: the original loaded the background into the icon's own picture; it is kept apart, and the icon's view
    // takes its size. Port-only (the first-use rule): read once, when the icon is first given a mover (the bar is made
    // at the load), not again as a script activates it in play (MCTacticalInterface::ActivateMech).
    if (IconBackground == nullptr)
    {
        IconBackground = std::make_unique<MCGuiPort>();
        IconBackground->Init(const_cast<char*>("guiub00.tga"));
    }

    Port().InitView(IconBackground->Width(), IconBackground->Height());

    std::string shapeKey = shapeName;
    std::ranges::transform(shapeKey, shapeKey.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    // Port-only (the first-use rule): the same diagram as the icon holds (its mover again, activated) isn't read again.
    if (DamageShapeName != shapeKey)
    {
        MCShapeFile shapeFile;

        const bool drawn = shapeFile.Open(GamePath(ArtPath, shapeName, ".shp")) == 0;

        if (!drawn)
        {
            // OB-333 (fixed): a player's vehicle without a diagram (1998's support trucks and civilian cars, whose
            // IconNumber is 0) has none on the bar. The original ended the game as the mission loaded. A 'Mech's is
            // still needed.
            if (objectClass == MCObjectClass::BattleMech)
            {
                Fatal(0, "Unable to open damage display shape file");
            }

            SDL_Log("MCFriendlyMechIcon: part %d's damage diagram, %s.shp, isn't there: shown without", newPartId,
                    shapeName.c_str());
        }

        DamageShapes = {};

        // An empty file still fails, as it did when the GUI heap's malloc(0) returned null.
        if (drawn && shapeFile.GetLength() == 0)
        {
            shapeFile.Close();
            Fatal(0, "Not enough memory for damage display shape file");
        }

        if (drawn)
        {
            DamageShapes = MCRegisteredBlock(shapeFile.GetLength(), MCDataKind::Shapes);
            shapeFile.Read(DamageShapes.Bytes());
            shapeFile.Close();
        }

        DamageShapeName = std::move(shapeKey);
        AttachHdArt();
    }

    auto shown = std::static_pointer_cast<MCMover>(object);
    NumParts = shown->NumBodyLocations();
    Mover = object;
    PartId = newPartId;
    Unit->Mover = object;

    // Port-only (the first-use rule): a portrait the icon shows already isn't read again.
    if (shown->GetPilot() != nullptr && !shown->GetPilot()->Picture.empty() &&
        PilotPictureShown != shown->GetPilot()->Picture)
    {
        PilotImage->Init(shown->GetPilot()->Picture.data());
        PilotPictureShown = shown->GetPilot()->Picture;
    }

    Unit->IsPoint = shown == shown->GetPoint();
    // The original drew the icon here; it draws itself each frame.
    UpdateModel();
}

auto MechIconHandleEvent(MCGuiObject& icon, MCGuiEvent& event) -> void
{
    auto& mechIcon = static_cast<MCMechIcon&>(icon);
    const auto mover = std::static_pointer_cast<MCMover>(LockObject(mechIcon.Mover));

    if (event.Type == 1)
    {
        GuiSystem().Grab(icon.weak_from_this());
        return;
    }

    if (event.Type == 6)
    {
        TacticalInterface()->FocusUnit(mover);
        return;
    }

    if (event.Type != 4 || GuiSystem().GrabbedObject().get() != &icon || mover == nullptr)
    {
        return;
    }

    GuiSystem().Release();
    TacticalInterface()->ClickUnit(mechIcon.PartId, mover, event.ShiftKey != 0, [&icon] { icon.Enter(); });
}
