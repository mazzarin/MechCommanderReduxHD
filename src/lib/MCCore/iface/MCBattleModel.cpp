#include "stdafx.h"
#include "iface/MCBattleModel.h"
#include "engine/MCByteFlag.h"
#include "gui/MCGuiPort.h"
#include "lib/MCFile.h"
#include "main/MCGamePaths.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCCoopIds.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCGameObject.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectSystem.h"
#include "platform/MCRenderer.h"
#include "terrain/MCMinimap.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfx.h"
#include "vfx/MCVfxFunctions.h"

auto MCSalvageList::Add(std::shared_ptr<MCGameObject> obj) -> bool
{
    if (Contains(*obj))
    {
        return false;
    }

    _Objects.push_back(obj);
    return true;
}

auto MCSalvageList::Remove(const MCGameObject& obj) -> bool
{
    const auto found = std::ranges::find_if(_Objects, [&obj](const std::weak_ptr<MCGameObject>& listed)
                                            { return listed.lock().get() == &obj; });

    if (found == _Objects.end())
    {
        return false;
    }

    _Objects.erase(found);
    return true;
}

auto MCSalvageList::RemoveIf(const std::function<bool(const std::shared_ptr<MCGameObject>&)>& drop) -> void
{
    std::erase_if(_Objects, [&drop](const std::weak_ptr<MCGameObject>& listed) { return drop(LockObject(listed)); });
}

auto MCSalvageList::operator[](size_t index) const -> std::shared_ptr<MCGameObject>
{
    return LockObject(_Objects[index]);
}

auto MCSalvageList::Pins() const -> std::vector<std::shared_ptr<MCGameObject>>
{
    std::vector<std::shared_ptr<MCGameObject>> pins;
    pins.reserve(_Objects.size());

    for (const std::weak_ptr<MCGameObject>& listed : _Objects)
    {
        pins.push_back(LockObject(listed));
    }

    return pins;
}

auto MCSalvageList::Contains(const MCGameObject& obj) const -> bool
{
    return std::ranges::any_of(_Objects, [&obj](const std::weak_ptr<MCGameObject>& listed)
                               { return listed.lock().get() == &obj; });
}

MCBattleModel::MCBattleModel() = default;

MCBattleModel::~MCBattleModel()
{
    CloseMinimap();
    CloseFog();
}

auto MCBattleModel::Clear() -> void
{
    Salvage.Clear();
    Force.clear();
    Reserve.clear();
    UnlinkLances();
    _Supports.clear();
    ChatUnread = false;
    DataObject.reset();
    Speaker.reset();
    PausedBy.reset();
    _Marks.clear();
}

auto MCBattleModel::AddMark(const MCMapMark& mark) -> void
{
    std::erase_if(_Marks, [&mark](const MCMapMark& made) { return made.PlayerNumber == mark.PlayerNumber; });
    _Marks.push_back(mark);
}

auto MCBattleModel::MarksAt(std::chrono::steady_clock::time_point now) -> const std::vector<MCMapMark>&
{
    std::erase_if(_Marks, [now](const MCMapMark& mark) { return now - mark.Made >= MarkLife; });
    return _Marks;
}

auto MCBattleModel::StrikesLeft(int32_t commandId) -> std::optional<int32_t>
{
    const std::shared_ptr<MCCommander> commander = HomeCommander();

    switch (commandId)
    {
        case SupportCommands[0]:
            return commander->NumSmallStrikes;
        case SupportCommands[1]:
            return commander->NumLargeStrikes;
        case SupportCommands[2]:
            return commander->NumSensorStrikes;
        case SupportCommands[3]:
            return commander->NumCameraDrones;
        default:
            return std::nullopt;
    }
}

auto MCBattleModel::HasSalvagePage() -> bool
{
    return MultiPlayer() == nullptr || MCCoopIds::InForce();
}

auto MCBattleModel::HasChatPage() -> bool
{
    return MultiPlayer() != nullptr;
}

auto MCBattleModel::DropWreckedSalvage() -> void
{
    // Port-only (Redux HD): co-op's host deals from this list, so an open page mustn't change it.
    if (MultiPlayer() != nullptr)
    {
        return;
    }

    Salvage.RemoveIf([](const std::shared_ptr<MCGameObject>& obj)
                     { return obj != nullptr && IsMoverClass(obj->ObjectClass) && obj->IsDestroyed() != 0; });
}

auto MCBattleModel::FindMover(MCForceUnit& unit) -> void
{
    const std::shared_ptr<MCBaseObject> object = ObjectList()->FindObjectFromPart(unit.PartId);

    if (object == nullptr)
    {
        return;
    }

    if (const MCObjectClass objectClass = object->ObjectClass;
        objectClass == MCObjectClass::BattleMech || objectClass == MCObjectClass::GroundVehicle ||
        objectClass == MCObjectClass::Elemental || objectClass == MCObjectClass::Mover)
    {
        unit.Mover = object;
    }
}

auto MCBattleModel::MakeUnit(int32_t partId) -> std::shared_ptr<MCForceUnit>
{
    return std::make_shared<MCForceUnit>(MCForceUnit{.PartId = partId});
}

auto MCBattleModel::FindUnit(int32_t partId) const -> std::shared_ptr<MCForceUnit>
{
    const auto found = std::ranges::find_if(Force, [partId](const std::shared_ptr<MCForceUnit>& unit)
                                            { return unit->PartId == partId; });
    return found != Force.end() ? *found : nullptr;
}

auto MCBattleModel::Commands(int32_t partId) const -> bool
{
    const std::shared_ptr<MCForceUnit> unit = FindUnit(partId);
    return unit == nullptr || unit->Active;
}

auto MCBattleModel::IsHidden(const MCMoverGroup& lance) const -> bool
{
    return lance.NumMovers() > 0 &&
           std::ranges::none_of(lance.GetMovers(), [this](const std::shared_ptr<MCMover>& member)
                                { return member != nullptr && Commands(member->PartId); });
}

auto MCBattleModel::OpenFog(int32_t side, float revealMetersPerPixel) -> void
{
    ObjectivesRevealed = false;
    _RevealMetersPerPixel = revealMetersPerPixel;
    FogPort = std::make_unique<MCGuiPort>();
    FogPort->Init(side, side);
    MCRenderer::DestroyTexture(FogPort->Bitmap());
    FogPort->Bitmap().Pixels = Terrain()->HomeVisibleBits().Window().Pixels;
    // Port: the fog of war is a kept frame surface: the reveals draw it on the GPU as well as in the flags the game
    // reads, and the map page samples the GPU's copy instead of uploading the flags whenever they change.
    MCRenderer::AddFrameSurface(FogPort->SharedBitmap(), true);
}

auto MCBattleModel::StartDeck() -> void
{
    Page = MCTacmapPage::Map;
    DeckHidden = false;
    PaletteShown = false;
    DataObject.reset();
}

auto MCBattleModel::OpenMinimap() -> void
{
    _Minimap = std::make_unique<MCMinimap>();
    _Minimap->Load();
}

auto MCBattleModel::CloseMinimap() -> void
{
    _Minimap.reset();
}

auto MCBattleModel::CloseFog() -> void
{
    if (FogPort == nullptr)
    {
        return;
    }

    // The bitmap's pixels are the visible bits'; the original clears the pane's window first.
    MCRenderer::RemoveFrameSurface(FogPort->Bitmap());
    FogPort->Frame().Window.reset();
    FogPort.reset();
}

auto MCBattleModel::DrawRevealedPicture(std::string_view fileName) const -> void
{
    const std::string gifName = GamePath(TerrainPath, fileName, ".gif");

    if (!FileExists(gifName))
    {
        return;
    }

    MCFile gifFile;
    gifFile.Open(gifName);
    const uint32_t size = gifFile.FileSize();

    if (size == 0)
    {
        return;
    }

    std::vector<uint8_t> gif(size);
    gifFile.Read(gif);
    gifFile.Close();

    // The mission's picture of the revealed area: one the game can't draw leaves the map unrevealed.
    if (const std::expected<int32_t, std::string> drawn = VfxGifDraw(FogPort->Frame(), gif); !drawn.has_value())
    {
        SDL_Log("MCBattleModel: %s not drawn: %s", gifName.c_str(), drawn.error().c_str());
    }
}

auto MCBattleModel::RevealObjectives() -> void
{
    if (ObjectivesRevealed || FogPort == nullptr)
    {
        return;
    }

    // Once a pending objective with a position is found, every objective's area is revealed in the fog of war.
    const auto numObjectives = static_cast<int32_t>(HomeTeam()->NumObjectives);

    for (int32_t i = 0; i < numObjectives; i++)
    {
        const MCScenarioObjective& objective = Scenario()->Objectives[HomeTeam()->FirstObjective + i];

        if (objective.Position[0] == -99.0f || objective.Position[1] == -99.0f || objective.Position[2] == -99.0f ||
            objective.Status != 0)
        {
            continue;
        }

        for (int32_t j = 0; j < numObjectives; j++)
        {
            const MCScenarioObjective& area = Scenario()->Objectives[HomeTeam()->FirstObjective + j];

            if (area.Radius <= 0.0)
            {
                continue;
            }

            const auto column = static_cast<float>(std::floor(static_cast<double>(
                MCTerrain::OneOvermetersPerVertex * (area.Position[0] - MCTerrain::MapTopLeft3d100.X))));
            const auto row = static_cast<float>(std::floor(static_cast<double>(
                MCTerrain::OneOvermetersPerVertex * (MCTerrain::MapTopLeft3d100.Y - area.Position[1]))));
            const auto xc = static_cast<int32_t>(std::floor(static_cast<double>(column)));
            const auto yc = static_cast<int32_t>(std::floor(static_cast<double>(row)));
            const auto radius = static_cast<int32_t>(area.Radius / _RevealMetersPerPixel * WorldUnitsPerMeter);
            VfxEllipseFill(FogPort->Frame(), xc, yc, radius, radius, 0x14);
        }

        ObjectivesRevealed = true;
        return;
    }
}
