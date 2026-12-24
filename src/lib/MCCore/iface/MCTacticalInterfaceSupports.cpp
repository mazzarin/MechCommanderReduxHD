// Port-only (Redux HD): the supports' arming and targeting, which 1998 kept on the tactical map's support buttons
// (SPEC-menus.md, "The same play in both styles"): the controller takes their presses, keys and target clicks whichever
// style shows them, and CLASSIC's buttons and status line only show them.
#include "stdafx.h"
#include "iface/MCTacticalInterface.h"
#include "camera/MCCamera.h"
#include "camera/MCMainWindow.h"
#include "camera/MCViewWindow.h"
#include "gui/MCGuiEvent.h"
#include "gui/MCGuiObject.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCBattleModel.h"
#include "iface/MCMechBar.h"
#include "lib/MCFatal.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"
#include "iface/MCBattleDeck.h"

namespace
{
    /// <summary>The keys that let an armed support go as they come up: Backspace and Escape.</summary>
    constexpr uint8_t BackspaceKey = 8;
    constexpr uint8_t EscapeKey = 0x1b;
    /// <summary>The interface sample a spent support's press plays.</summary>
    constexpr int32_t SpentSample = 0x46;
    /// <summary>The cursor while a support waits for its target, and the plain one after.</summary>
    constexpr int32_t AimingCursorId = 9;
    constexpr int32_t PlainCursorId = 0;
    /// <summary>A strike called by the player lands at once (CallStrike's delay).</summary>
    constexpr float NoDelay = -1.0f;

    /// <summary>Whether <paramref name="key"/> lets an armed support go as it comes up.</summary>
    bool LetsGo(uint8_t key)
    {
        return key == BackspaceKey || key == EscapeKey;
    }

    /// <summary>
    /// Holds the mouse while a support is pressed or armed (1998's button held it), handing every event it gets to
    /// the controller's support. Hidden, so the screen window never finds it under the mouse.
    /// </summary>
    class MCSupportAim : public MCGuiObject
    {
    public:
        void HandleEvent(MCGuiEvent& event) override
        {
            // Port-only (Redux HD): a key that lets it go was pressed here too: the Escape that resumed from the Pause
            // key's box, or answered a question over the battle, comes up here alone, and the support stays armed.
            if (event.Type == MCGuiEventType::KeyDown && LetsGo(event.Key))
            {
                _Pressed = true;
            }
            else if (event.Type == MCGuiEventType::KeyUp && LetsGo(event.Key) && !std::exchange(_Pressed, false))
            {
                return;
            }

            // A press given up (gui/MCGuiInput's DropPress) arms nothing.
            if (event.Type == MCGuiEventType::LeftButtonUp && !GuiSystem().Grabs(*this))
            {
                return;
            }

            MCTacticalInterface& iface = *TacticalInterface();
            iface.SupportEvent(iface.AimedSupport(), event, *this);
        }

    private:
        /// <summary>Whether a key that lets the support go (<see cref="LetsGo"/>) was pressed while it held the mouse.</summary>
        bool _Pressed = false;
    };
}

auto MCTacticalInterface::MakeSupportAim() -> void
{
    // Made as the floating tags are, a point at the screen's corner, and hidden.
    _SupportAim = ScreenWindow()->CreateChild<MCSupportAim>(
        [](MCSupportAim& made) { Assert(made.Init(0, 0, 1, 1, {}) == 0, 0, "Error initializing the supports' aim"); });
    _SupportAim->ShowGuiWindow(false);
}

auto MCTacticalInterface::HoldsSupport(int32_t commandId) const -> bool
{
    const std::shared_ptr<MCGuiObject> aim = _SupportAim.Lock();
    return aim != nullptr && _AimedSupport == commandId && GuiSystem().Grabs(*aim);
}

auto MCTacticalInterface::AimsSupport() const -> bool
{
    return HoldsSupport(_AimedSupport) && _Battle->IsArmed(_AimedSupport);
}

auto MCTacticalInterface::DrawSupports(std::optional<int32_t> commandId) -> void
{
    if (const std::shared_ptr<MCTacticalMap> map = ::TacticalMap(); map != nullptr)
    {
        map->DrawSupports(commandId);
    }
}

auto MCTacticalInterface::HoldSupport(int32_t commandId) -> void
{
    _AimedSupport = commandId;
    GuiSystem().Grab(_SupportAim);
    DrawSupports(commandId);
}

auto MCTacticalInterface::ReleaseSupportLine() -> void
{
    if (const std::shared_ptr<MCTacticalMap> map = ::TacticalMap(); map != nullptr)
    {
        map->ReleaseStatusLine();
    }

    GuiSystem().CursorHidden = false;
    GuiSystem().SetCurrentCursor(static_cast<MCCursorType>(PlainCursorId));
}

auto MCTacticalInterface::SupportEvent(int32_t commandId, MCGuiEvent& event, MCGuiObject& from) -> void
{
    MCSupportArming& arming = _Battle->Support(commandId);

    // Spent (1998's button grayed): its press only sounds.
    if (const std::optional<int32_t> left = MCBattleModel::StrikesLeft(commandId); left.has_value() && *left < 1)
    {
        if (HoldsSupport(commandId))
        {
            GuiSystem().Release();
        }

        if (event.Type == MCGuiEventType::LeftButtonDown)
        {
            SoundSystem()->PlayInterfaceSample(SpentSample);
        }

        return;
    }

    if (event.Type == MCGuiEventType::LeftButtonDown)
    {
        if (!arming.Armed)
        {
            HoldSupport(commandId);
        }

        return;
    }

    if (event.Type == MCGuiEventType::LeftButtonUp)
    {
        if (!arming.Armed)
        {
            // Armed: "Calling <support>..." holds CLASSIC's status line until the target's click.
            if (const std::shared_ptr<MCTacticalMap> map = ::TacticalMap(); map != nullptr)
            {
                map->ShowCalling(commandId);
            }

            arming.Armed = true;
            GuiSystem().SetCurrentCursor(static_cast<MCCursorType>(AimingCursorId));
            GuiSystem().CursorHidden = true;
            DrawSupports(commandId);
            return;
        }

        arming.Armed = false;
        GuiSystem().Release();
        DrawSupports(commandId);
        AimSupport(commandId, event.X, event.Y);
        return;
    }

    if (event.Type == MCGuiEventType::KeyUp)
    {
        if (LetsGo(event.Key))
        {
            GuiSystem().Release();
            arming.Armed = false;
            ReleaseSupportLine();
            DrawSupports(commandId);
        }

        return;
    }

    // The port's resize broadcast has no position: passed on to what lies under (0, 0), it could come back here.
    if (event.Type == MCGuiEventType::ScreenResized)
    {
        return;
    }

    // Anything else goes to what lies under the mouse.
    if (const std::shared_ptr<MCGuiObject> under = ScreenWindow()->FindObject(event.X, event.Y);
        under != nullptr && under.get() != &from)
    {
        event.Target = under;
        under->HandleEvent(event);
    }
}

auto MCTacticalInterface::MapTarget(int32_t x, int32_t y) const -> std::optional<MCVector3D>
{
    if (const std::shared_ptr<MCTacticalMap> map = ::TacticalMap(); map != nullptr)
    {
        return map->MapTarget(x, y);
    }

    const std::shared_ptr<MCBattleDeck> deck = _Deck.Lock();
    return deck != nullptr ? deck->MapTarget(x, y) : std::nullopt;
}

auto MCTacticalInterface::ClickSupport(size_t index) -> void
{
    if (index >= MCBattleModel::SupportCommands.size())
    {
        return;
    }

    const int32_t commandId = MCBattleModel::SupportCommands[index];
    const std::shared_ptr<MCGuiObject> aim = _SupportAim.Lock();

    if (aim == nullptr)
    {
        return;
    }

    MCGuiEvent event;
    event.Clear();
    // Let go as if Escape came up: this one when armed (and nothing more), another armed first.
    event.Type = MCGuiEventType::KeyUp;
    event.Key = EscapeKey;

    for (const int32_t other : MCBattleModel::SupportCommands)
    {
        if (_Battle->IsArmed(other))
        {
            SupportEvent(other, event, *aim);

            if (other == commandId)
            {
                return;
            }
        }
    }

    // Armed as a click on 1998's button armed it: pressed, then released.
    event.Type = MCGuiEventType::LeftButtonDown;
    SupportEvent(commandId, event, *aim);
    event.Type = MCGuiEventType::LeftButtonUp;
    SupportEvent(commandId, event, *aim);
}

auto MCTacticalInterface::AimSupport(int32_t commandId, int32_t x, int32_t y) -> void
{
    if (const std::optional<MCVector3D> onMap = MapTarget(x, y); onMap.has_value())
    {
        CallStrike(commandId, onMap, nullptr, true, false, NoDelay);
        ReleaseSupportLine();
        return;
    }

    // Off the map: the click must land where the battlefield shows (the active view, or CLASSIC's mech bar over it).
    if (!OverBattlefield(x, y))
    {
        _Battle->Support(commandId).Armed = false;
        GuiSystem().Release();
        ReleaseSupportLine();
        DrawSupports(commandId);
        return;
    }

    const std::optional<MCVector3D> ground = GroundUnder(x, y);

    if (!ground.has_value())
    {
        return;
    }

    CallStrike(commandId, ground, nullptr, true, false, NoDelay);
    ReleaseSupportLine();
}

auto MCTacticalInterface::OverBattlefield(int32_t x, int32_t y) const -> bool
{
    const std::shared_ptr<MCGuiObject> target = ScreenWindow()->FindObject(x, y);
    return target != nullptr && (target == MainHolder()->GetActivePane() || target == MechBar.Lock());
}

auto MCTacticalInterface::GroundUnder(int32_t x, int32_t y) -> std::optional<MCVector3D>
{
    const std::shared_ptr<MCGuiObject> active = MainHolder()->GetActivePane();
    const std::shared_ptr<MCGuiObject> pane = !active->PointInside(x, y) ? MainHolder()->GetInactivePane() : active;

    if (pane == nullptr)
    {
        return std::nullopt;
    }

    const std::shared_ptr<MCCamera> camera = pane->GetCamera();

    if (camera == nullptr)
    {
        return std::nullopt;
    }

    // Port: on the view's world surface, through the zoom.
    const MCVector2D screenPos = MCWindowPoint(*pane, x, y);
    MCVector3D ground;
    camera->InverseProject(screenPos, ground);
    return ground;
}

auto MCTacticalInterface::SpotUnder(int32_t x, int32_t y) const -> std::optional<MCVector3D>
{
    if (const std::optional<MCVector3D> onMap = MapTarget(x, y); onMap.has_value())
    {
        return onMap;
    }

    return OverBattlefield(x, y) ? GroundUnder(x, y) : std::nullopt;
}

auto MCTacticalInterface::SupportKey(size_t index, bool down) -> void
{
    if (index >= MCBattleModel::SupportCommands.size())
    {
        return;
    }

    const int32_t commandId = MCBattleModel::SupportCommands[index];
    MCSupportArming& arming = _Battle->Support(commandId);
    const std::shared_ptr<MCGuiObject> aim = _SupportAim.Lock();

    if (aim == nullptr)
    {
        return;
    }

    MCGuiEvent event;
    event.Clear();

    if (!down)
    {
        // Let go as if Escape came up.
        arming.KeyArmed = false;
        event.Type = MCGuiEventType::KeyUp;
        event.Key = EscapeKey;
        SupportEvent(commandId, event, *aim);
        return;
    }

    // Armed as a click on 1998's button armed it (pressed, then released), once while the key is held.
    if (arming.KeyArmed)
    {
        return;
    }

    arming.KeyArmed = true;
    event.Type = MCGuiEventType::LeftButtonDown;
    SupportEvent(commandId, event, *aim);
    event.Type = MCGuiEventType::LeftButtonUp;
    SupportEvent(commandId, event, *aim);
}
