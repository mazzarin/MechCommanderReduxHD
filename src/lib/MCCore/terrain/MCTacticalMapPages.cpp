#include "stdafx.h"
#include "terrain/MCTacticalMap.h"
#include "camera/MCCamera.h"
#include "color/MCPalette.h"
#include "engine/MCFont.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiPort.h"
#include "gui/MCGuiScrollTextObject.h"
#include "iface/MCBattleModel.h"
#include "iface/MCClassicWords.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCMsvcSort.h"
#include "main/MCMissionGlobals.h"
#include "main/MCGameStrings.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCArtillery.h"
#include "object/MCArtilleryType.h"
#include "object/MCArtilleryChunk.h"
#include "object/MCCameraDrone.h"
#include "object/MCCameraDroneType.h"
#include "object/MCBuilding.h"
#include "object/MCBuildingType.h"
#include "object/MCBuildingMarines.h"
#include "object/MCObjectDrawing.h"
#include "object/MCMasterComponent.h"
#include "object/MCContactSystem.h"
#include "object/MCBigGameObject.h"
#include "object/MCGroundVehicle.h"
#include "object/MCGroundVehicleType.h"
#include "object/MCGroundVehicleGameSystem.h"
#include "object/MCMover.h"
#include "object/MCMoverGameSystem.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectType.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTreeBuildingType.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "terrain/MCTacticalMapLayout.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfx.h"
#include "vfx/MCVfxFunctions.h"

using namespace MCTacmapLayout;

namespace
{
    /// <summary>Colours of the info page's weapon sections (short, medium, long range, equipment).</summary>
    constexpr std::array<uint8_t, 4> RangeColors = {0x0e, 0xe5, 0xee, 0x14};

    /// <summary>A weapon of the info page's list.</summary>
    struct MCWeaponEntry
    {
        /// <summary>The weapon's MasterComponentList index.</summary>
        uint8_t MasterID = 0;
        /// <summary>0xff damaged, 0 no shots left, 1 ready.</summary>
        uint8_t State = 0;
        /// <summary>The range bracket (0, 10000, 20000) plus the damage: the sort key.</summary>
        int16_t SortKey = 0;
    };

    /// <summary>The part diagram's colour of a location from what is left of it: green, yellow, orange or red.</summary>
    uint8_t DamageColor(float current, uint8_t maximum)
    {
        const auto percent = static_cast<int16_t>(std::floor((current / static_cast<float>(maximum)) * 100.0f));

        if (percent >= 0x4c)
        {
            return 0xb;
        }

        if (percent >= 0x33)
        {
            return 0xf2;
        }

        if (percent >= 0x1a)
        {
            return 0xeb;
        }

        return 0xef;
    }

    /// <summary>
    /// The table the part diagram's shape is drawn through for a <see cref="DamageColor"/> colour: rows of the fade
    /// palettes past the haze levels, or for a destroyed location (0x19) the map's colour remap.
    /// </summary>
    MCColorTable PartColorTable(MCTacticalMap& map, uint8_t color)
    {
        const int32_t row = GamePalette().NumBitmapHazeLevels;
        const auto fades = [](int32_t offset)
        {
            return std::span<const uint8_t>(GamePalette().FadePalettes)
                .subspan(static_cast<size_t>(offset))
                .first<256>();
        };

        switch (color)
        {
            case 0xb:
                return fades((row + 10) * 0x200);
            case 0x19:
                return std::span<const uint8_t>(map.ColorRemap.Bytes()).first<256>();
            case 0xeb:
                return fades(row * 0x200 + 0x1500);
            case 0xef:
                return fades(row * 0x200 + 0x1700);
            case 0xf2:
                return fades((row + 11) * 0x200);
            default:
                return fades((row + 12) * 0x200);
        }
    }

    /// <summary>String <paramref name="id"/> of the string table.</summary>
    std::string TableString(uint32_t id)
    {
        return LoadGameString(id, 0xfe);
    }

    /// <summary>
    /// Writes <paramref name="text"/> in <paramref name="font"/> at (<paramref name="x"/>, <paramref name="y"/>) on
    /// <paramref name="map"/>'s pane <paramref name="pane"/>. Port-only (Redux HD): in CLASSIC, in the menus' letters
    /// (MCClassicWords).
    /// </summary>
    void WriteText(MCGuiObject& map, MCGuiFont& font, MCPane& pane, int32_t x, int32_t y, std::string text)
    {
        if (!MCClassicWords::Take(font, text, map.GlobalX() + x, map.GlobalY() + y))
        {
            font.WriteString(pane, x, y, text.data(), -1);
        }
    }

    /// <summary>The info page's unit line: the column it is centred on, and its letters' top.</summary>
    constexpr int32_t InfoCentreX = 0x47;
    constexpr int32_t InfoLineY = 0x54;

    /// <summary>The width of <paramref name="text"/> in <paramref name="font"/>.</summary>
    int32_t TextWidth(MCGuiFont& font, std::string text)
    {
        return font.Width(text.data());
    }
}

auto MCTacticalMap::Draw() -> void
{
    if (IsShowing() == 0)
    {
        return;
    }

    // The page's background, drawn with its holes (colour 0xff) open.
    switch (DisplayType())
    {
        case MCTacmapPage::Map:
        {
            MapBackground->CopyTo(DisplayPort->Frame(), 0, 0, true);
            DrawMapPage();
            break;
        }
        case MCTacmapPage::Info:
        {
            if (LockObject(TacticalInterface()->Battle().DataObject) == nullptr)
            {
                VfxPaneWipe(DisplayPort->Frame(), 0x10);
            }

            InfoBackground->CopyTo(DisplayPort->Frame(), 0, 0, true);
            DrawInfoPage();
            break;
        }
        case MCTacmapPage::Mission:
        {
            MissionBackground->CopyTo(DisplayPort->Frame(), 0, 0, true);
            break;
        }
        case MCTacmapPage::Salvage:
        {
            SalvageBackground().CopyTo(DisplayPort->Frame(), 0, 0, true);
            break;
        }
    }

    // The status line: a button's help, or the default text.
    FillBox(0x15, 0xe2, 0x87, 0xe8, 0x10);
    WriteText(*this, *BlueFont, Port().Frame(), 0x15, 0xe2, StatusText.has_value() ? *StatusText : TableString(0x97));
    MCGuiObject::Draw();
}

auto MCTacticalMap::DrawInfoPage() -> void
{
    const std::shared_ptr<MCGameObject> obj = LockObject(TacticalInterface()->Battle().DataObject);

    if (obj == nullptr || !IsMoverClass(obj->ObjectClass))
    {
        FillBox(0xe, 0x2a, 0x2c, 0x4c, 0x10);
        return;
    }

    std::shared_ptr<MCMechWarrior> pilot = obj->GetPilot();
    const auto mover = std::static_pointer_cast<MCMover>(obj);
    const bool showPilot = mover->NetPlayerId >= 0;

    if (DataDisplayMode == 2)
    {
        // Payload: the weapon list's background (the list is the info text).
        if (InfoViewBackgrounds[1] != nullptr)
        {
            VfxPaneCopy(InfoViewBackgrounds[1]->Frame(), 0, 0, DisplayPort->Frame(), 6, 0x5d, -1);
        }
    }
    else
    {
        // Armor: the part diagram, over the home side's or the enemy's background.
        const std::unique_ptr<MCGuiPort>& background = InfoViewBackgrounds[obj->GetTeam() == HomeTeam() ? 0 : 2];

        if (background != nullptr)
        {
            VfxPaneCopy(background->Frame(), 0, 0, DisplayPort->Frame(), 6, 0x5d, -1);
        }

        AGShapeDraw(Port().Frame(), PartShapes.Bytes(), PartSilhouette(*mover), 0x22, 0x65);
        DrawParts();
    }

    DrawBar();

    if (obj->ObjectClass == MCObjectClass::BattleMech)
    {
        if (showPilot)
        {
            DrawPilot(*pilot);
        }
        else
        {
            FillBox(6, 0x2a, 0x88, 0x4c, 0x10);
        }

        // "<name> <weight class> <tons>".
        const auto tonnage = static_cast<int32_t>(obj->GetTonnage());
        uint32_t classId = 0x85;

        if (tonnage < 0x28)
        {
            classId = 0x82;
        }
        else if (tonnage < 0x3c)
        {
            classId = 0x83;
        }
        else if (tonnage < 0x50)
        {
            classId = 0x84;
        }

        std::string weightClass = TableString(classId);

        if (weightClass.size() > 9)
        {
            weightClass.resize(9);
        }

        // The original's line held 63 characters.
        std::string line =
            MCFormatPrintf(TableString(0x81).c_str(), mover->GetIfaceName().data(), weightClass.c_str(), tonnage);
        line.resize(std::min<size_t>(line.size(), 63));

        if (!MCClassicWords::TakeCentred(*BlueFont, line, GlobalX(), 2 * InfoCentreX, GlobalY() + InfoLineY))
        {
            BlueFont->WriteString(Port().Frame(), InfoCentreX - TextWidth(*BlueFont, line) / 2, InfoLineY, line.data(),
                                  -1);
        }
    }
    else if (obj->ObjectClass == MCObjectClass::GroundVehicle)
    {
        FillBox(6, 0x2a, 0x88, 0x4c, 0x10);
        std::string line(mover->GetIfaceName());
        line.resize(std::min<size_t>(line.size(), 63));

        // Measured in greenFont, written in blueFont (as the original).
        if (!MCClassicWords::TakeCentred(*BlueFont, line, GlobalX(), 2 * InfoCentreX, GlobalY() + InfoLineY))
        {
            BlueFont->WriteString(Port().Frame(), InfoCentreX - TextWidth(*GreenFont, line) / 2, InfoLineY, line.data(),
                                  -1);
        }

        // The passengers, with their pictures.
        const auto vehicle =
            std::static_pointer_cast<MCGroundVehicle>(LockObject(TacticalInterface()->Battle().DataObject));
        int32_t shown = 0;
        int32_t xPos = 10;

        for (int32_t seat = 0; seat < vehicle->Seats; seat++)
        {
            const std::shared_ptr<MCMechWarrior> passenger = vehicle->Passengers[seat].lock();

            if (passenger == nullptr)
            {
                continue;
            }

            VfxPaneCopy(InfoPorts[static_cast<size_t>(shown)]->Frame(), 0, 0, DisplayPort->Frame(), xPos, 0xc4, 0xfff);
            const int32_t yPos = 0xa6 - (GreenFont->Height() + 2) * shown;
            WriteText(*this, *GreenFont, Port().Frame(), xPos, yPos, passenger->Name);
            shown++;
            xPos += 0x23;
        }
    }
}

auto MCTacticalMap::DrawMapPage() -> void
{
    // The mission timer (or the "no time limit" text), as UpdateMapPage last wrote it.
    MCPane& page = Port().Frame();

    if (Scenario()->TimeLimit < 0)
    {
        WriteText(*this, *WhiteFont, page, 0x3c, 0xab, TableString(0xbc));
    }
    else if (MapTimeShown)
    {
        FillBox(0x37, 0xaa, 0x88, 0xb2, 0x12);
        WriteText(*this, *(MapTimeRed ? RedFont : WhiteFont), page, 0x3c, 0xab, MapTimeText);
    }

    // The minimap, the battle model's, in 1998's square.
    Minimap().Draw(DisplayPort->Frame(), GlobalX(), GlobalY());
}

auto MCTacticalMap::AddSalvageString(MCGameObject& obj) const -> void
{
    MCGuiScrollTextObject& text = *SalvageText;
    // The original's lines held 63 characters.
    const auto print = [&text](std::string line, uint8_t color)
    {
        line.resize(std::min<size_t>(line.size(), 63));
        text.Print(line.data(), color);
    };

    if (obj.ObjectClass == MCObjectClass::BattleMech)
    {
        // A mech: its name, its undamaged weapons, and its sensor if undamaged.
        auto& mech = static_cast<MCMover&>(obj);
        print(std::string(mech.GetIfaceName()), 0xb);
        const uint32_t first = mech.NumOther;
        const uint32_t end = mech.NumWeapons + first;

        for (uint32_t i = first; i < end; i++)
        {
            const MCInventoryItem& item = mech.Inventory[i];

            if (item.Health == static_cast<int8_t>(MasterComponentList[item.MasterID].Health))
            {
                print(std::format("    {}", MasterComponentList[item.MasterID].Abbreviation), 0xc);
            }
        }

        const MCInventoryItem& sensor = mech.Inventory[mech.Sensor];

        if (sensor.Health == static_cast<int8_t>(MasterComponentList[sensor.MasterID].Health))
        {
            print(std::format("    {}", MasterComponentList[sensor.MasterID].Abbreviation), 0x1f);
        }
    }
    else if (obj.ObjectClass == MCObjectClass::GroundVehicle)
    {
        // A vehicle: its name and its salvage.
        print(std::string(static_cast<MCMover&>(obj).GetIfaceName()), 0xb);

        for (const MCSalvageItem& item : obj.GetSalvage())
        {
            print(std::format("    {} {}", item.NumItems, MasterComponentList[item.ItemId].Abbreviation), 0x1f);
        }
    }
    else
    {
        if (obj.IsBuilding() == 0)
        {
            SalvageText->ResetPortSize();
            return;
        }

        // A building or tree building: its name, its salvage.
        std::string name;

        if (obj.ObjectClass == MCObjectClass::Building)
        {
            name = static_cast<MCBuilding&>(obj).Name;
        }
        else if (obj.ObjectClass == MCObjectClass::TreeBuilding)
        {
            name = static_cast<MCTreeBuilding&>(obj).Name;
        }

        print(name, 0xb);

        for (const MCSalvageItem& item : obj.GetSalvage())
        {
            print(std::format("    {} {}", item.NumItems, MasterComponentList[item.ItemId].Abbreviation), 0x1f);
        }
    }

    text.PrintBlank(0x1f);
    SalvageText->ResetPortSize();
}

auto MCTacticalMap::DrawBar() -> void
{
    // The unit's effectiveness: green, yellow below half, red at a fifth.
    if (LockObject(TacticalInterface()->Battle().DataObject) == nullptr)
    {
        return;
    }

    const float effectiveness =
        static_cast<MCMover&>(*LockObject(TacticalInterface()->Battle().DataObject)).GetTotalEffectiveness();
    uint8_t color = 0xb;

    if (!(effectiveness >= 0.5))
    {
        color = effectiveness > 0.2 ? 0xf2 : 0xef;
    }

    FillBox(0x22, 0x5f, 0x6d, 0x61, 0x10);
    const auto length = static_cast<int32_t>(effectiveness * 75.0f);

    if (length != 0)
    {
        FillBox(0x22, 0x5f, static_cast<int16_t>(length + 0x22), 0x61, color);
    }
}

auto MCTacticalMap::DrawParts() -> void
{
    const auto mover = std::static_pointer_cast<MCMover>(LockObject(TacticalInterface()->Battle().DataObject));

    if (mover == nullptr)
    {
        return;
    }

    // The armor locations: a mech's front ones (0..7) or, in the rear view, its rear ones over the rear diagram;
    // other units all of theirs.
    int16_t first = 0;
    int16_t end = mover->ObjectClass == MCObjectClass::BattleMech ? 8 : mover->NumArmorLocations();

    if (DataDisplayMode == 1)
    {
        AGShapeDraw(Port().Frame(), PartShapes.Bytes(), mover->NumBodyLocations() + mover->NumArmorLocations(), 0x22,
                    0x65);
        first = 8;
        end = mover->NumArmorLocations();
    }

    for (int32_t i = first; i < end; i++)
    {
        AGShapeTranslateDraw(Port().Frame(), PartShapes.Bytes(), i, 0x22, 0x65,
                             PartColorTable(*this, ArmorColors[static_cast<size_t>(i)]));
    }

    // A mech's front view also shows its internal structure.
    if (mover->ObjectClass == MCObjectClass::BattleMech && DataDisplayMode == 0)
    {
        for (int32_t i = 0; i < mover->NumBodyLocations(); i++)
        {
            const int8_t numArmor = mover->NumArmorLocations();
            AGShapeTranslateDraw(Port().Frame(), PartShapes.Bytes(), static_cast<int16_t>(numArmor + i), 0x22, 0x65,
                                 PartColorTable(*this, BodyColors[static_cast<size_t>(i)]));
        }
    }
}

auto MCTacticalMap::GetColors() -> void
{
    const auto mover = std::static_pointer_cast<MCMover>(LockObject(TacticalInterface()->Battle().DataObject));

    if (mover == nullptr)
    {
        return;
    }

    for (int32_t i = 0; i < mover->NumBodyLocations(); i++)
    {
        const MCBodyLocation& location = mover->BodyAt(i);
        BodyColors[static_cast<size_t>(i)] =
            location.DamageState == 2 ? 0x19
                                      : DamageColor(location.CurInternalStructure, location.MaxInternalStructure);
    }

    for (int32_t i = 0; i < mover->NumArmorLocations(); i++)
    {
        const MCArmorLocation& location = mover->Armor[i];
        ArmorColors[static_cast<size_t>(i)] =
            location.CurArmor == 0.0 ? 0x19 : DamageColor(location.CurArmor, location.MaxArmor);
    }
}

auto MCTacticalMap::DrawPilot(MCMechWarrior& pilot) -> void
{
    // The picture.
    static constexpr std::array<int32_t, 4> skillOrder = {3, 0, 1, 2};
    FillBox(10, 0x2e, 0x21, 0x4c, 0x10);

    if (static_cast<MCMover&>(*LockObject(pilot.Vehicle)).NetPlayerId >= 0)
    {
        VfxPaneCopy(InfoPorts[0]->Frame(), 0, 0, DisplayPort->Frame(), 10, 0x2e, 0xfff);
    }

    // Four skill bars, 55 pixels at the best skill, each an outlined, shaded bar.
    MCPane& frame = Port().Frame();
    int32_t yPos = 0x2f;

    for (const int32_t skill : skillOrder)
    {
        const auto value = static_cast<float>(pilot.Skills[skill]);
        const auto length = static_cast<int32_t>(((value - MinPilotSkill) * 55.0f) / (MaxPilotSkill - MinPilotSkill));
        const int32_t barEnd = length + 0x4c;
        VfxLineDraw(frame, 0x4e, yPos, 0x4e, yPos + 1, 0xe3);
        VfxLineDraw(frame, 0x4f, yPos - 1, barEnd, yPos - 1, 0xe3);
        AGPixelWrite(frame, length + 0x4d, yPos - 1, 0x10);
        VfxLineDraw(frame, length + 0x4e, yPos - 1, length + 0x4e, yPos + 2, 0x10);
        AGPixelWrite(frame, length + 0x4d, yPos + 2, 0x10);
        VfxLineDraw(frame, length + 0x4d, yPos, length + 0x4d, yPos + 1, 0xe3);
        VfxLineDraw(frame, 0x4f, yPos + 2, barEnd, yPos + 2, 0xe5);
        VfxLineDraw(frame, 0x4f, yPos, barEnd, yPos, 0xe4);
        VfxLineDraw(frame, 0x4f, yPos + 1, barEnd, yPos + 1, 0xe4);
        yPos += 8;
    }

    // The wounds blank out health pips, right to left.
    int16_t pipX = 0x1b;

    for (int32_t i = 0; i < 6 && static_cast<float>(i) < pilot.Wounds; i++)
    {
        FillBox(pipX, 0x2b, static_cast<int16_t>(pipX + 1), 0x2c, 0x10);
        pipX = static_cast<int16_t>(pipX - 3);
    }

    // The callsign and the rank. Port fix: a rank above 3 printed an uninitialised buffer; it prints nothing.
    WriteText(*this, *WhiteFont, frame, 10, 0x23, pilot.Callsign);
    WriteText(*this, *WhiteFont, frame, 0x33, 0x23, pilot.Rank <= 3 ? TableString(0x86 + pilot.Rank) : std::string());
}

auto MCTacticalMap::DrawWeapons() const -> void
{
    MCGuiScrollTextObject& text = *InfoText;
    const int32_t firstPixel = text.FirstPixel;
    text.Clear();
    const auto mover = std::static_pointer_cast<MCMover>(LockObject(TacticalInterface()->Battle().DataObject));

    if (mover == nullptr || !IsMoverClass(mover->ObjectClass))
    {
        return;
    }

    // The weapons, sorted by range bracket (up to 75, 150, beyond) and then damage.
    const int32_t numWeapons = std::max<int32_t>(mover->NumWeapons, 0);
    std::vector<MCWeaponEntry> weapons(static_cast<size_t>(numWeapons));
    const int32_t firstWeapon = mover->NumOther;

    for (int32_t i = firstWeapon; i < numWeapons + firstWeapon; i++)
    {
        const MCInventoryItem& item = mover->Inventory[i];
        MCWeaponEntry& entry = weapons[static_cast<size_t>(i - firstWeapon)];
        entry.MasterID = item.MasterID;
        const MCMasterComponent& component = MasterComponentList[item.MasterID];
        const float longRange = component.WeaponRange[3];
        int16_t bracket = 0;

        if (longRange > 150.0f)
        {
            bracket = 20000;
        }
        else if (longRange > 75.0f)
        {
            bracket = 10000;
        }

        entry.SortKey = static_cast<int16_t>(component.Damage + static_cast<float>(bracket));

        if (item.Disabled != 0 || static_cast<int32_t>(item.Health) < static_cast<int8_t>(component.Health))
        {
            entry.State = 0xff;
        }
        else
        {
            entry.State = mover->GetWeaponShots(i) == 0 ? 0 : 1;
        }
    }

    // The original's qsort (rule R5: equal keys keep its order).
    MCMsvcSort(std::span(weapons),
               [](const MCWeaponEntry& a, const MCWeaponEntry& b)
               {
                   const auto keyA = static_cast<float>(a.SortKey);
                   const auto keyB = static_cast<float>(b.SortKey);

                   if (keyA == keyB)
                   {
                       return 0;
                   }

                   return keyB < keyA ? 1 : -1;
               });

    // Three sections under their headers: red when damaged, yellow without ammo, green ready. Clan weapons get the
    // bracket's clan icon.
    static constexpr std::array<int16_t, 3> bracketLimits = {0x4b, 0x96, 0xe1};
    static constexpr std::array<uint32_t, 3> headerIds = {0x55, 0x50, 0x6d};
    static constexpr std::array<char, 3> bracketIcons = {'{', '|', '}'};
    std::array<int32_t, 4> sectionCounts{};
    int32_t next = 0;
    uint8_t color = 0;

    for (size_t bracket = 0; bracket < 3; bracket++)
    {
        text.Print(TableString(headerIds[bracket]).data(), 0x1f);
        const auto limit = static_cast<float>(bracketLimits[bracket]);

        for (; next < numWeapons; next++)
        {
            const MCWeaponEntry& entry = weapons[static_cast<size_t>(next)];
            const MCMasterComponent& component = MasterComponentList[entry.MasterID];

            if (component.WeaponRange[3] > limit && bracket != 2)
            {
                break;
            }

            if (entry.State == 0xff)
            {
                color = 0xef;
            }
            else if (entry.State == 0)
            {
                color = 0xf2;
            }
            else if (entry.State == 1)
            {
                color = 0xc;
            }

            std::string line = std::format("{}    {}", bracketIcons[bracket], component.Abbreviation);

            if (component.TechBase == 1)
            {
                line[0] = static_cast<char>(0x1d + bracket);
            }

            text.Print(line.data(), color);
            sectionCounts[bracket]++;
        }
    }

    // The equipment: sensor, ECM, jammer, probe; red when disabled or destroyed.
    text.Print(TableString(0x37e).data(), 0x1f);
    const std::array<uint8_t, 4> equipment = {mover->Sensor, mover->Ecm, mover->Jammer, mover->Probe};

    for (const uint8_t index : equipment)
    {
        if (index == 0xff)
        {
            continue;
        }

        const MCInventoryItem& item = mover->Inventory[index];
        color = (item.Disabled != 0 || item.Health == 0) ? 0xef : 0xc;
        std::string line = std::format("    {}", MasterComponentList[item.MasterID].Abbreviation);
        text.Print(line.data(), color);
    }

    // The ammo: red when out, yellow under half.
    const std::string amountFormat = TableString(0x380);

    for (int32_t i = 0; i < mover->NumAmmoTypes(); i++)
    {
        const MCAmmoTally& ammo = mover->AmmoTypeTotal[i];
        const int32_t amount = ammo.CurAmount;

        if (amount == 9999)
        {
            continue;
        }

        if (amount == 0)
        {
            color = 0xef;
        }
        else
        {
            color = ammo.StartAmount / 2 <= amount ? 0xc : 0xf2;
        }

        std::string line = std::format("  {}", MasterComponentList[ammo.MasterId].Abbreviation);
        text.Print(line.data(), color);
        line = MCFormatPrintf(amountFormat.c_str(), amount);
        text.Print(line.data(), color);
    }

    // The weapon sections take the range colours.
    int32_t start = 0;

    for (size_t i = 0; i < 4; i++)
    {
        text.SectionStarts[i] = start;
        start += 1 + sectionCounts[i];
        text.SectionColors[i] = RangeColors[i];
    }

    text.FirstPixel = firstPixel;
    text.ResetPortSize();
    text.PositionScrollTab();
}
