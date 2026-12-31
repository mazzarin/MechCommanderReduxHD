#include "stdafx.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "camera/MCViewWindow.h"
#include "gui/MCGuiCallback.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCommandParser.h"
#include "iface/MCTacticalInterface.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "object/MCMoverGroup.h"
#include "save/MCSaveArchive.h"
#include "save/MCSaveFieldsParts.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCMinimap.h"

// What the player has before them: the camera, the selection, the deck's pages, the minimap, the salvage listed and the
// music.

namespace
{
    constexpr std::string_view FromFile = "the mission's files give it";
    constexpr std::string_view MadeByLoad = "the mission's load makes it";
    constexpr std::string_view Match = "a match's or co-op's";
    constexpr std::string_view Hands = "the mouse's and the keys', as they are held";
    constexpr std::string_view Settings = "a setting of the player's";

    /// <summary>The units with a card, in their order. Their cards are made again from them (RemakeStyle).</summary>
    void Units(MCSaveArchive& a, std::string_view name, std::vector<std::shared_ptr<MCForceUnit>>& units)
    {
        size_t count = units.size();
        a.Count(name, count);
        units.resize(count);

        for (size_t i = 0; i < units.size(); i++)
        {
            if (units[i] == nullptr)
            {
                units[i] = std::make_shared<MCForceUnit>();
            }

            a.Within(std::format("{}.{}", name, i),
                     [&]
                     {
                         MCSaveFields::Fields(a, *units[i]);
                         a.Expect("PartId", GetMoverFromPartId(units[i]->PartId) != nullptr);
                     });
        }
    }
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCCamera& o) -> void
{
    a.Class("MCCamera");
    MC_REBUILT(ProjectionAngle, FromFile);
    MC_REBUILT(SinAngle, FromFile);
    MC_REBUILT(CosAngle, FromFile);
    MC_REBUILT(ViewWidth, "the window's size");
    MC_REBUILT(ViewHeight, "the window's size");
    MC_REBUILT(HalfWidth, "the window's size");
    MC_REBUILT(HalfHeight, "the window's size");
    MC_SAVED(ScreenUL);
    MC_SAVED(LastScreenUL);
    MC_SAVED(ScreenULFraction);
    MC_REBUILT(CameraClass, FromFile);
    MC_SAVED(HazeLevel);
    MC_SAVED(HazeInc);
    MC_SAVED(TargetObject);
    MC_SAVED(PartNumber);
    MC_SAVED(ObjectClassId);
    MC_SAVED(LastTargetFacing);
    MC_SAVED(ScrollStart);
    MC_SAVED(ScrollJumped);
    MC_REBUILT(JumpThreshold, FromFile);
    MC_REBUILT(CamSpeed, FromFile);
    MC_REBUILT(CamDistance, FromFile);
    MC_SAVED(TargetChanged);
    MC_SAVED(ForceUpdate);
    MC_REBUILT(DistanceFactor, FromFile);
    MC_REBUILT(TerrainWindow, MadeByLoad);
    MC_SAVED(Position);
    MC_REBUILT(CameraId, FromFile);
    MC_REBUILT(Ready, FromFile);
    MC_REBUILT(Active, MadeByLoad);
    MC_SAVED(Swoopy);
    MC_SAVED(SwoopDone);
    MC_SAVED(ScrollyCam);
    MC_SAVED(Scrolling);
    MC_REBUILT(SpeedFactor, FromFile);
    MC_REBUILT(DistanceThreshold, FromFile);
    MC_REBUILT(_View, MadeByLoad);
    MC_REBUILT(_TitleWindow, MadeByLoad);
    MC_REBUILT(_ViewOnWindow, MadeByLoad);
    MC_REBUILT(_WindowShown, MadeByLoad);

    if (!a.Noting() && o._View != nullptr)
    {
        a.Value("Zoom", o._View->ZoomHeight);
        a.Value("ZoomTarget", o._View->ZoomTarget);
    }
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCForceUnit& o) -> void
{
    a.Class("MCForceUnit");
    MC_SAVED(PartId);
    MC_SAVED(Mover);
    MC_SAVED_WITHIN(Lance, 0, NoLance);
    MC_EXPECT("Lance", o.Lance < static_cast<int32_t>(MCBattleModel::NumLances) || o.Lance == NoLance);
    MC_SAVED(IsPoint);
    MC_SAVED(Active);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCSalvageList& o) -> void
{
    a.Class("MCSalvageList");
    MC_SAVED(_Objects);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMinimap& o) -> void
{
    a.Class("MCMinimap");
    MC_REBUILT(Square, "the interface's style");
    MC_REBUILT(MetersPerPixel, "its zoom and the map's size");
    MC_REBUILT(MapVertexSide, FromFile);
    MC_REBUILT(MapDiagonal, FromFile);
    MC_SAVED_WITHIN(Zoom, 1, MCMinimap::MostZoom);
    MC_SAVED(ScrollX);
    MC_SAVED(ScrollY);
    MC_SAVED(ZoomOffset);
    MC_REBUILT(MapWidth, FromFile);
    MC_REBUILT(MapHeight, FromFile);
    MC_SAVED(ShowRanges);
    MC_REBUILT(MapPort, MadeByLoad);
    MC_REBUILT(MapPane, MadeByLoad);
    MC_NOT_NEEDED(_Kept, "the square as last drawn, drawn again at the first frame");

    // The objectives' blink, the same for every map.
    if (!a.Noting())
    {
        a.Value("MarkersLit", MCMinimap::MarkersLit);
        a.Value("MarkerBlinkTime", MCMinimap::MarkerBlinkTime);
    }

    if (a.Reading())
    {
        o.SetMetersPerPixel();
    }
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCBattleModel& o) -> void
{
    a.Class("MCBattleModel");
    MC_SAVED(Salvage);
    MC_REBUILT(FogPort, MadeByLoad);
    MC_SAVED(ObjectivesRevealed);
    MC_NOT_NEEDED(Mode, Hands);
    MC_NOT_NEEDED(OneShot, Hands);
    MC_SAVED_BELOW(Force);
    MC_SAVED_BELOW(Reserve);
    MC_SAVED(Page);
    MC_SAVED(DeckHidden);
    MC_SAVED(PaletteShown);
    MC_NOT_NEEDED(ChatUnread, Match);
    MC_SAVED(DataObject);
    MC_NOT_NEEDED(Speaker, "the radio is quiet after a load");
    MC_NOT_NEEDED(PausedBy, Match);
    MC_SAVED(_LanceLinked);
    MC_REBUILT(_RevealMetersPerPixel, FromFile);
    MC_NOT_NEEDED(_Supports, Hands);
    MC_SAVED_BELOW(_Minimap);
    MC_NOT_NEEDED(_Marks, Match);

    if (a.Noting())
    {
        return;
    }

    Units(a, "Force", o.Force);
    Units(a, "Reserve", o.Reserve);

    if (o._Minimap != nullptr)
    {
        a.Within("Minimap", [&] { Fields(a, *o._Minimap); });
    }
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCCommandParser& o) -> void
{
    a.Class("MCCommandParser");
    MC_SAVED(Subjects);
    MC_SAVED(GroupSubjects);
    MC_REBUILT(_Owner, MadeByLoad);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTacticalInterface& o) -> void
{
    a.Class("MCTacticalInterface");
    MC_NOT_NEEDED(MouseWorldPos, Hands);
    MC_NOT_NEEDED(RotateKey, Settings);
    MC_NOT_NEEDED(ScrollDirection, Hands);
    MC_NOT_NEEDED(TacScrollDirection, Hands);
    MC_NOT_NEEDED(ScrollKeysHeld, Hands);
    MC_NOT_NEEDED(TacScrollKeysHeld, Hands);
    MC_REBUILT(ShuffleFrames, FromFile);
    MC_NOT_NEEDED(CanCapture, Hands);
    MC_NOT_NEEDED(CaptureBlocked, Hands);
    MC_NOT_NEEDED(CursorOffset, Hands);
    MC_SAVED_BELOW(CommandParser);
    MC_REBUILT(MechBar, MadeByLoad);
    MC_REBUILT(DragDistance, FromFile);
    MC_REBUILT(ScrollSpeed, FromFile);
    MC_REBUILT(TacScrollSpeed, FromFile);
    MC_REBUILT(ScrollStart, FromFile);
    MC_SAVED(SelectedMovers);
    MC_SAVED(SelectedLances);
    MC_NOT_NEEDED(MouseDownX, Hands);
    MC_NOT_NEEDED(MouseDownY, Hands);
    MC_NOT_NEEDED(MouseDown, Hands);
    MC_NOT_NEEDED(MouseTarget, Hands);
    MC_NOT_NEEDED(MouseObject, Hands);
    MC_SAVED(SelectedEnemy);
    MC_NOT_NEEDED(Keys, Settings);
    MC_SAVED(TacMapShown);
    MC_NOT_NEEDED(RangeRingsHeld, Hands);
    MC_NOT_NEEDED(RangeRingsOn, Hands);
    MC_REBUILT(FloatingTags, MadeByLoad);
    MC_NOT_NEEDED(ForcingOrder, Hands);
    MC_NOT_NEEDED(ForcingKey, Hands);
    MC_NOT_NEEDED(ForcedOrder, Hands);
    MC_NOT_NEEDED(DragTarget, Hands);
    MC_SAVED_BELOW(_Battle);
    MC_REBUILT(_SupportAim, MadeByLoad);
    MC_NOT_NEEDED(_AimedSupport, Hands);
    MC_REBUILT(_Deck, MadeByLoad);
    MC_NOT_NEEDED(_Style, Settings);
    MC_NOT_NEEDED(_StylePicked, Settings);
    MC_REBUILT(_OrderSink, MadeByLoad);
    MC_REBUILT(_ScrollCallback, MadeByLoad);
    // (The mouse's, but the building under it is saved as highlighted, and only this lets go of it.)
    MC_SAVED(_HighlightedObject);

    if (a.Noting())
    {
        return;
    }

    Fields(a, *o._Battle);

    if (o.CommandParser != nullptr)
    {
        a.Within("Orders", [&] { Fields(a, *o.CommandParser); });
    }
}

auto MCSaveFields::View(MCSaveArchive& a) -> void
{
    if (const std::shared_ptr<MCCamera> camera = ActiveMainCamera(); camera != nullptr && a.Section("camera"))
    {
        Fields(a, *camera);
    }

    if (const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface(); iface != nullptr && a.Section("page"))
    {
        Fields(a, *iface);

        // (What didn't fit is in none of its pictures: the battle is left again.)
        if (a.Reading() && !a.Error())
        {
            iface->RemakeStyle();
        }
    }

    if (a.Section("frame"))
    {
        bool timersFirst =
            GuiSystem().RunsBefore(*GuiSystem().TimerManager->RunTimersCallback, *Mission()->ScenarioCallback);
        a.Value("TimersFirst", timersFirst);

        // A frame whose last timer goes off before the turn plays no turn, as the callbacks after it move up one.
        if (a.Reading() && !a.Error() && !timersFirst)
        {
            GuiSystem().RunLast(GuiSystem().TimerManager->RunTimersCallback);
        }
    }

    const std::shared_ptr<MCSoundSystem> sound = SoundSystem();

    if (sound == nullptr || !a.Section("music"))
    {
        return;
    }

    a.Value("EnemyDestroyed", EnemyDestroyed);
    a.Value("FriendlyDestroyed", FriendlyDestroyed);
    a.Value("InContact", InContact);
    a.Value("InCombat", InCombat);
    MCPlayingMusic music = sound->PlayingMusic();
    a.Value("Track", music.Track);
    a.Value("State", music.State);
    bool pending = Scenario()->MusicPending;
    a.Value("Pending", pending);

    if (a.Reading() && !a.Error() && !pending)
    {
        // Past the start-up's static, as the first turn after it leaves things.
        Scenario()->StartMusic(music);
    }
}
