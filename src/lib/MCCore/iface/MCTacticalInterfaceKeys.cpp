#include "stdafx.h"
#include "main/MCMissionGlobals.h"
#include "iface/MCBattleModel.h"
#include "iface/MCTacticalInterface.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCCamera.h"
#include "camera/MCMainWindow.h"
#include "gui/MCGuiChatWindow.h"
#include "gui/MCUpdateDisplay.h"
#include "iface/MCBattleDeck.h"
#include "iface/MCCommandParser.h"
#include "iface/MCMechBar.h"
#include "iface/MCRangeRings.h"
#include "main/MCFrameRecording.h"
#include "main/MCPrefs.h"
#include "mission/MCCoopMission.h"
#include "mission/MCNightLights.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCForces.h"
#include "object/MCGroundVehicle.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "platform/MCInput.h"
#include "save/MCQuickSave.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCTacticalMap.h"

namespace
{
    /// <summary>
    /// Port-only (Redux HD): alt+C, the chat page in a co-op mission, as in a match, where it is the salvage page's key
    /// (MCTacticalInterface::TakePlayerKeys): co-op has both pages. A player's own use of it comes first.
    /// </summary>
    constexpr uint32_t CoopChatPageKey = 0x2e | KeyAlt;

    /// <summary>
    /// <paramref name="key"/> (a scan code) with the modifiers <paramref name="event"/> carries, in a binding's form.
    /// </summary>
    uint32_t WithModifiers(uint32_t key, const MCGuiEvent& event)
    {
        key &= ~KeyShift;

        if (event.ShiftKey != 0)
        {
            key += KeyShift;
        }

        key &= ~KeyCtrl;

        if (event.CtrlKey != 0)
        {
            key += KeyCtrl;
        }

        key &= ~KeyAlt;

        if (event.AltKey != 0)
        {
            key += KeyAlt;
        }

        return key;
    }

    /// <summary>Whether <paramref name="key"/> is a forced-order key (either ctrl, or one of the four bindings).</summary>
    bool IsForcedOrderKey(const MCTacticalInterface& iface, int16_t scanCode, uint32_t key)
    {
        return scanCode == 0x1d || scanCode == 0x11d || key == iface.Key(MCKeyCommand::ForcedOrder) ||
               key == iface.Key(MCKeyCommand::ForcedRun) || key == iface.Key(MCKeyCommand::ForcedJump) ||
               key == iface.Key(MCKeyCommand::ForcedOrderAlternate);
    }

    /// <summary>Marks whether the mech bar movers draw their order lines (while a forced order is being given).</summary>
    void DrawOrderLines(MCTacticalInterface& iface, bool selectedOnly, int32_t draw)
    {
        auto mark = [draw](const std::shared_ptr<MCForceUnit>& unit)
        {
            const std::shared_ptr<MCBaseObject> mover = unit != nullptr ? LockObject(unit->Mover) : nullptr;

            if (mover != nullptr && IsMoverClass(mover->ObjectClass))
            {
                static_cast<MCMover&>(*mover).DrawOrderLines = draw;
            }
        };

        if (selectedOnly)
        {
            for (int32_t partId : iface.SelectedMovers)
            {
                mark(iface.Battle().FindUnit(partId));
            }

            return;
        }

        for (const std::shared_ptr<MCForceUnit>& unit : iface.Battle().Force)
        {
            mark(unit);
        }
    }

    /// <summary>A forced order no longer being given: its key let go, the order lines hidden.</summary>
    void StopForcing(MCTacticalInterface& iface)
    {
        iface.ForcingOrder = false;
        iface.ForcedOrder = MCForcedOrder::None;
        iface.ForcingKey = 0;
        DrawOrderLines(iface, false, 0);
    }

    /// <summary>The lance (0-3) <paramref name="key"/> names among the four bindings from <paramref name="first"/>, or -1.</summary>
    int32_t LanceKey(const MCTacticalInterface& iface, uint32_t key, MCKeyCommand first)
    {
        for (int32_t lance = 0; lance < 4; lance++)
        {
            if (key == iface.Key(static_cast<MCKeyCommand>(static_cast<int32_t>(first) + lance)))
            {
                return lance;
            }
        }

        return -1;
    }

    /// <summary>The lances a key breaks up, each with its point before.</summary>
    using MCBrokenLances = std::vector<std::pair<std::shared_ptr<MCMoverGroup>, std::shared_ptr<MCMover>>>;

    /// <summary>
    /// Port fix: a match's other games, its host's above all (which carries out a lance's orders), told who is left of
    /// each of <paramref name="lances"/>, as of a lance made (MCTacticalInterface::SetUnit): the original said nothing, so
    /// a unit taken out of a guest's lance went on with it there. One with nobody left is told as its point alone, which
    /// takes the others out on every build's game (a message names one unit at least); no order goes to it. The units
    /// out and the rest keep their orders, as here (MCLanceChange).
    /// </summary>
    void TellBrokenLances(const MCBrokenLances& lances)
    {
        if (MultiPlayer() == nullptr)
        {
            return;
        }

        for (const auto& [lance, point] : lances)
        {
            std::vector<std::shared_ptr<MCMover>> members = lance->GetMovers();
            const MCLanceChange change = members.empty() ? MCLanceChange::BrokenUp : MCLanceChange::UnitsOut;

            if (members.empty() && point != nullptr)
            {
                members.push_back(point);
            }

            if (const auto leader = std::ranges::find(members, point); leader != members.end())
            {
                MultiPlayer()->SendPlayerMoverGroup(lance->GetId(), members,
                                                    static_cast<int32_t>(leader - members.begin()), change);
            }
        }
    }

    /// <summary>The artillery button (0-3) <paramref name="key"/> arms, or -1.</summary>
    int32_t ArtilleryKey(const MCTacticalInterface& iface, uint32_t key)
    {
        constexpr std::array<MCKeyCommand, 4> buttons = {MCKeyCommand::Artillery1, MCKeyCommand::Artillery2,
                                                         MCKeyCommand::Artillery3, MCKeyCommand::Artillery4};

        for (int32_t button = 0; button < 4; button++)
        {
            if (key == iface.Key(buttons[button]))
            {
                return button;
            }
        }

        return -1;
    }

    /// <summary>
    /// The scroll key (0-3: up, down, left, right) <paramref name="key"/> names among the four bindings from
    /// <paramref name="first"/>, or -1.
    /// </summary>
    int32_t ScrollKey(const MCTacticalInterface& iface, uint32_t key, MCKeyCommand first)
    {
        for (int32_t direction = 0; direction < 4; direction++)
        {
            if (key == iface.Key(static_cast<MCKeyCommand>(static_cast<int32_t>(first) + direction)))
            {
                return direction;
            }
        }

        return -1;
    }

    /// <summary>The direction (0-7 clockwise from up; -1 = none) the held scroll keys give together.</summary>
    int32_t HeldScrollDirection(const std::array<bool, 4>& held)
    {
        static constexpr std::array<std::array<int32_t, 3>, 3> directions = {{{7, 0, 1}, {6, -1, 2}, {5, 4, 3}}};
        const int32_t y = (held[1] ? 1 : 0) - (held[0] ? 1 : 0);
        const int32_t x = (held[3] ? 1 : 0) - (held[2] ? 1 : 0);
        return directions[static_cast<size_t>(y + 1)][static_cast<size_t>(x + 1)];
    }

    /// <summary>Lets go of the scroll keys among the four bindings from <paramref name="first"/> on <paramref name="key"/>'s key.</summary>
    void ReleaseScrollKey(const MCTacticalInterface& iface, uint32_t key, MCKeyCommand first, std::array<bool, 4>& held)
    {
        constexpr uint32_t modifiers = KeyShift | KeyCtrl | KeyAlt;

        for (size_t direction = 0; direction < held.size(); direction++)
        {
            const auto command =
                static_cast<MCKeyCommand>(static_cast<int32_t>(first) + static_cast<int32_t>(direction));

            if ((iface.Key(command) & ~modifiers) == (key & ~modifiers))
            {
                held[direction] = false;
            }
        }
    }

    /// <summary>A key that picks a mode, with the mode; <c>Armed</c> modes need an armed mover selected.</summary>
    struct MCModeKey
    {
        MCKeyCommand Key = MCKeyCommand::Unused;
        MCInterfaceMode Mode = MCInterfaceMode::None;
        bool Armed = false;
    };
}

auto MCTacticalInterface::HandleKeyDown(MCGuiEvent& event) -> void
{
    // Fold right alt/ctrl onto the left ones, then add the modifiers.
    const int16_t scanCode = event.ScanCode;
    uint32_t key = static_cast<uint32_t>(static_cast<int32_t>(scanCode));

    if (scanCode == 0x138 || scanCode == 0x11d)
    {
        key = static_cast<uint32_t>(static_cast<int16_t>(scanCode - 0x100));
    }

    key = WithModifiers(key, event);
    auto is = [this, key](MCKeyCommand command) { return key == Key(command); };

    // Port-only (hotfix 0.8.1): SHOW MAP (HOLD) shows or hides the tactical map as its key is let go only when nothing
    // else was pressed while it was held (Alt+Enter's full screen, Alt+Tab, Alt+M's page leave the map as it was), and
    // only from its own first press, not a held key's repeats after another key.
    const bool heldAgain = (event.LParam & MCInput::KeyWasDown) != 0;
    const bool holdKeyAgain = is(MCKeyCommand::HoldTacticalMap) && heldAgain;

    if (!is(MCKeyCommand::HoldTacticalMap))
    {
        TacMapShown = false;
    }

    // Port-only (Redux HD): the range rings show while their key is held, or from one press to the next, not at a held
    // key's repeats (iface/MCRangeRings.h). With Ctrl held too, over a jump aimed to queue, unless that's another command's.
    if (is(MCKeyCommand::RangeRings) ||
        (key == (Key(MCKeyCommand::RangeRings) | KeyCtrl) && !std::ranges::contains(Keys, key)))
    {
        RangeRingsHeld = true;

        if (GRangeRings == RangeRingsToggle && !heldAgain)
        {
            RangeRingsOn = !RangeRingsOn;
        }
    }

    // Port-only (Redux HD): once a press, not at a held key's repeats.
    if (is(MCKeyCommand::FrameLog) && !heldAgain)
    {
        MCFrameRecording::Press();
    }

    if (Scenario() != nullptr)
    {
        if ((event.CtrlKey != 0 && (scanCode == 0x1d || scanCode == 0x11d)) || is(MCKeyCommand::ForcedOrder) ||
            is(MCKeyCommand::ForcedRun) || is(MCKeyCommand::ForcedJump) || is(MCKeyCommand::ForcedOrderAlternate))
        {
            if (ForcedOrder == MCForcedOrder::None && !ForcingOrder)
            {
                ForcedOrder = MCForcedOrder::Move;
            }

            if (!ForcingOrder)
            {
                ForcingKey = scanCode;
            }

            ForcingOrder = true;
            DrawOrderLines(*this, true, 1);
        }

        // The keys that pick a mode, in the order the original tested them (after the map, page and zoom keys).
        auto sendToSelection = [this](MCTacticalOrderCode code)
        {
            if (AnySelected() && CommandParser != nullptr)
            {
                MCTacticalOrder order;
                order.Reset();
                order.Reset(MCOrderOrigin::Player, code, 0);
                CommandParser->SendTacOrder(order, false);
            }
        };

        const std::shared_ptr<MCTacticalMap> tacMap = ::TacticalMap();
        const int32_t lanceToSelect = LanceKey(*this, key, MCKeyCommand::SelectLance1);
        const int32_t lanceToAdd = LanceKey(*this, key, MCKeyCommand::AddLance1);
        const int32_t artillery = ArtilleryKey(*this, key);
        const int32_t scrollKey = ScrollKey(*this, key, MCKeyCommand::ScrollUp);
        const int32_t tacScrollKey = ScrollKey(*this, key, MCKeyCommand::TacticalMapScrollUp);

        // Port fix (OB-174): a scroll key set the one direction, so two held keys scrolled only the
        // last one's way; the held keys now scroll together, diagonals included.
        if (scrollKey >= 0)
        {
            ScrollKeysHeld[static_cast<size_t>(scrollKey)] = true;
            ScrollDirection = HeldScrollDirection(ScrollKeysHeld);
        }
        else if (tacScrollKey >= 0)
        {
            if (tacMap != nullptr)
            {
                ShowPage(MCTacmapPage::Map);
                TacScrollKeysHeld[static_cast<size_t>(tacScrollKey)] = true;
                TacScrollDirection = HeldScrollDirection(TacScrollKeysHeld);
            }
        }
        else if (is(MCKeyCommand::HoldTacticalMap))
        {
            TacMapShown = TacMapShown || !holdKeyAgain;
        }
        else if (is(MCKeyCommand::TacticalMapZoomIn) || is(MCKeyCommand::TacticalMapZoomInAlternate))
        {
            if (tacMap != nullptr)
            {
                ShowPage(MCTacmapPage::Map);
                APostMessage(*tacMap, 0x1a);
            }
        }
        else if (is(MCKeyCommand::TacticalMapZoomOut) || is(MCKeyCommand::TacticalMapZoomOutAlternate))
        {
            if (tacMap != nullptr)
            {
                ShowPage(MCTacmapPage::Map);
                APostMessage(*tacMap, 0x1b);
            }
        }
        else if (is(MCKeyCommand::MapPage))
        {
            TacMapShown = false;

            if (BattleOpen())
            {
                ShowPage(MCTacmapPage::Map);
            }
        }
        else if (is(MCKeyCommand::SalvagePage))
        {
            TacMapShown = false;

            if (BattleOpen())
            {
                ShowPage(MCBattleModel::SalvageKeyPage());
            }
        }
        else if (MultiPlayer() != nullptr && is(MCKeyCommand::Chat))
        {
            // The chat line.
            TacMapShown = false;

            if (tacMap != nullptr && Scenario() != nullptr && EventsToMissionResultsScreen == 0 && GameAsked == 0)
            {
                ShowPage(MCTacmapPage::Chat);
                const std::shared_ptr<MCGuiObject> chatInput = tacMap->ChatWindow->ChatInput.Lock();

                if (GuiSystem().TextObject() != chatInput)
                {
                    GuiSystem().SetText(chatInput);
                    FirstReturn = true;
                }
            }

            // Port-only (Redux HD; SPEC-menus.md, MODERN): the deck's CHAT page open, its line taking the keys.
            else if (const std::shared_ptr<MCBattleDeck> deck = _Deck.Lock();
                     deck != nullptr && Scenario() != nullptr && EventsToMissionResultsScreen == 0 && GameAsked == 0)
            {
                if (_Battle->Page != MCTacmapPage::Chat)
                {
                    ShowPage(MCTacmapPage::Chat);
                }

                deck->FocusChat();
            }
        }
        else if (key == CoopChatPageKey && MCBattleModel::HasChatPage() && MCBattleModel::HasSalvagePage() &&
                 !std::ranges::contains(Keys, key))
        {
            TacMapShown = false;

            if (BattleOpen())
            {
                ShowPage(MCTacmapPage::Chat);
            }
        }
        else if (is(MCKeyCommand::Mark) && MCCoopMission::CanMark())
        {
            // Port-only (Redux HD; the workspace's SPEC-coop.md): a co-op mark where the mouse points.
            if (const std::optional<MCVector3D> spot = SpotUnder(MouseScreenX, MouseScreenY); spot.has_value())
            {
                MCCoopMission::Mark(*spot);
            }
        }
        else if (is(MCKeyCommand::QuickSave) || is(MCKeyCommand::QuickLoad))
        {
            // Port-only (Redux HD): once a press, not at a held key's repeats.
            if (!heldAgain)
            {
                is(MCKeyCommand::QuickSave) ? MCQuickSave::Save() : MCQuickSave::Load();
            }
        }
        else if (is(MCKeyCommand::MissionPage))
        {
            TacMapShown = false;

            if (BattleOpen())
            {
                ShowPage(MCTacmapPage::Mission);
            }
        }
        else if (is(MCKeyCommand::InfoPage))
        {
            TacMapShown = false;

            if (BattleOpen())
            {
                ShowPage(MCTacmapPage::Info);
            }
        }
        else if (is(MCKeyCommand::InterfaceSizeUp) || is(MCKeyCommand::InterfaceSizeUpAlternate) ||
                 is(MCKeyCommand::InterfaceSizeDown) || is(MCKeyCommand::InterfaceSizeDownAlternate))
        {
            // Port-only: a bigger or smaller interface, kept in PREFS; the alt held with the key leaves the map as
            // it is.
            TacMapShown = false;
            StepInterfaceSize(is(MCKeyCommand::InterfaceSizeUp) || is(MCKeyCommand::InterfaceSizeUpAlternate) ? 1 : -1);
        }
        else if (is(MCKeyCommand::ZoomIn) || is(MCKeyCommand::ZoomInAlternate))
        {
            ZoomIn();
        }
        else if (is(MCKeyCommand::ZoomOut) || is(MCKeyCommand::ZoomOutAlternate))
        {
            ZoomOut();
        }
        else if (is(MCKeyCommand::Stop) && GuiSystem().GrabbedObject() == nullptr)
        {
            SetMode(MCInterfaceMode::Stop);
            sendToSelection(MCTacticalOrderCode::Stop);
        }
        else if (is(MCKeyCommand::PowerUp))
        {
            SetMode(MCInterfaceMode::PowerUp);
            sendToSelection(MCTacticalOrderCode::PowerUp);
        }
        else if (is(MCKeyCommand::PowerDown))
        {
            SetMode(MCInterfaceMode::PowerDown);
            sendToSelection(MCTacticalOrderCode::PowerDown);
        }
        else if (is(MCKeyCommand::Lights))
        {
            // Port-only (Redux HD): the selection's headlights off, or on again if all are off (mission/MCNightLights.h).
            ToggleLights();
        }
        else if (is(MCKeyCommand::Eject))
        {
            SetMode(MCInterfaceMode::Eject);
        }
        else if (is(MCKeyCommand::Run) || is(MCKeyCommand::RunAlternate) || is(MCKeyCommand::ForcedRun))
        {
            SetMode(MCInterfaceMode::Run);
        }
        else if (is(MCKeyCommand::Info))
        {
            SetMode(MCInterfaceMode::Info);
        }
        else
        {
            static constexpr auto modeKeys = std::to_array<MCModeKey>({
                {MCKeyCommand::AttackOptimalRange, MCInterfaceMode::AttackOptimalRange, true},
                {MCKeyCommand::AttackLongRange, MCInterfaceMode::AttackLongRange, true},
                {MCKeyCommand::AttackMediumRange, MCInterfaceMode::AttackMediumRange, true},
                {MCKeyCommand::AttackConservingAmmo, MCInterfaceMode::AttackConservingAmmo, true},
                {MCKeyCommand::AttackShortRange, MCInterfaceMode::AttackShortRange, true},
                {MCKeyCommand::AttackFromPosition, MCInterfaceMode::AttackFromPosition, true},
                {MCKeyCommand::Jump, MCInterfaceMode::Jump, false},
                {MCKeyCommand::JumpAlternate, MCInterfaceMode::Jump, false},
                {MCKeyCommand::ForcedJump, MCInterfaceMode::Jump, false},
                {MCKeyCommand::Guard, MCInterfaceMode::Guard, false},
                {MCKeyCommand::AimHead, MCInterfaceMode::AimHead, true},
                {MCKeyCommand::AimLeftTorso, MCInterfaceMode::AimLeftTorso, true},
                {MCKeyCommand::AimRightTorso, MCInterfaceMode::AimRightTorso, true},
                {MCKeyCommand::AimCenterTorso, MCInterfaceMode::AimCenterTorso, true},
                {MCKeyCommand::AimLeftArm, MCInterfaceMode::AimLeftArm, true},
                {MCKeyCommand::AimRightArm, MCInterfaceMode::AimRightArm, true},
                {MCKeyCommand::AimLeftLeg, MCInterfaceMode::AimLeftLeg, true},
                {MCKeyCommand::AimRightLeg, MCInterfaceMode::AimRightLeg, true},
            });

            const auto modeKey = std::ranges::find_if(modeKeys, [&](const MCModeKey& entry)
                                                      { return is(entry.Key) && (!entry.Armed || AnySelected(true)); });

            if (modeKey != modeKeys.end())
            {
                SetMode(modeKey->Mode);
            }
            else if (is(MCKeyCommand::BreakLances) && AnySelected())
            {
                // Break up the selected movers' lances; a point takes its whole lance with it. (The lances broken up,
                // each with its point until then, for the host.)
                MCBrokenLances broken;

                for (int32_t partId : SelectedMovers)
                {
                    const std::shared_ptr<MCForceUnit> unit = _Battle->FindUnit(partId);

                    if (unit == nullptr)
                    {
                        continue;
                    }

                    if (unit->IsPoint)
                    {
                        for (const std::shared_ptr<MCForceUnit>& other : _Battle->Force)
                        {
                            if (other != unit && other->Lance == unit->Lance)
                            {
                                other->Lance = NoLance;
                            }
                        }
                    }

                    unit->Lance = NoLance;

                    // Port fix: the original read the group of a null mover when the button was missing.
                    if (const auto member = std::static_pointer_cast<MCMover>(LockObject(unit->Mover));
                        member != nullptr && member->Group.lock() != nullptr)
                    {
                        const std::shared_ptr<MCMoverGroup> group = member->Group.lock();

                        if (!std::ranges::contains(broken, group, &MCBrokenLances::value_type::first))
                        {
                            broken.emplace_back(group, group->GetPoint());
                        }

                        group->Remove(*member);
                    }
                }

                TellBrokenLances(broken);

                // Original behaviour (OB-157): each deselected lance leaves the list, so the walk skips every other one.
                for (size_t i = 0; i < SelectedLances.size(); i++)
                {
                    DeselectLance(SelectedLances[i].lock());
                }

                // OB-311 (fixed): the units stay picked, so the next order is theirs. The original's still went to the
                // lances they had left, and nobody moved.
                CommandParser->ClearSubjects();

                for (const int32_t partId : SelectedMovers)
                {
                    CommandParser->AddSubject(partId);
                }

                PlaceCards();
            }
            else if (lanceToSelect >= 0)
            {
                std::shared_ptr<MCMoverGroup> lance = HomeCommander()->GetGroup(lanceToSelect);

                if (lance->NumMovers() > 0 && !_Battle->IsHidden(*lance))
                {
                    ClearMechSelection();
                    SelectLance(lance);
                    CommandParser->AddSubject(lance);
                    SoundSystem()->PlayInterfaceSample(0x30);
                }
            }
            else if (lanceToAdd >= 0)
            {
                std::shared_ptr<MCMoverGroup> lance = HomeCommander()->GetGroup(lanceToAdd);

                if (lance->NumMovers() > 0 && !_Battle->IsHidden(*lance))
                {
                    SelectLance(lance);
                    CommandParser->AddSubject(lance);
                    SoundSystem()->PlayInterfaceSample(0x30);
                }
            }
            else if (is(MCKeyCommand::CameraFollow))
            {
                SetMode(MCInterfaceMode::CameraFollow);
            }
            else if (artillery >= 0)
            {
                // Port-only (Redux HD): the controller's support, with 1998's map or none.
                SupportKey(static_cast<size_t>(artillery), true);
            }
            else if (BunnyStrikesOn != 0 && is(MCKeyCommand::DebugStrike))
            {
                SetMode(MCInterfaceMode::DebugStrike);
            }
            else
            {
                if (is(MCKeyCommand::TogglePalette))
                {
                    TogglePalette();
                }

                // Laying mines: one selected mine layer with mines left.
                if ((is(MCKeyCommand::LayMines) || is(MCKeyCommand::LayMinesAlternate)) && SelectedMovers.size() == 1)
                {
                    std::shared_ptr<MCBaseObject> selected = ObjectList()->FindObjectFromPart(SelectedMovers[0]);

                    if (selected == nullptr || selected->ObjectClass != MCObjectClass::GroundVehicle ||
                        !static_cast<MCGroundVehicle&>(*selected).MineLayer ||
                        static_cast<MCGroundVehicle&>(*selected).MinesToLay < 1)
                    {
                        return;
                    }

                    SetMode(MCInterfaceMode::LayMines);
                }
            }
        }
    }

    // A key other than a lance-link key ends the hidden-cursor state of a lance link.
    if (GuiSystem().CursorHidden != 0 &&
        GuiSystem().CursorShape == static_cast<int32_t>(MCInterfaceCursor::LinkLance) && !IsLanceLink(_Battle->Mode))
    {
        GuiSystem().CursorHidden = false;
    }
}

auto MCTacticalInterface::HandleKeyUp(MCGuiEvent& event) -> void
{
    // Only the right alt is folded onto the left one here.
    const int16_t scanCode = event.ScanCode;
    uint32_t key = static_cast<uint32_t>(static_cast<int32_t>(scanCode));

    if (scanCode == 0x138)
    {
        key = 0x38;
    }

    key = WithModifiers(key, event);

    // Port fix (Redux HD): or the key that began it, let go with other modifiers held than it went down with: LAPTOP's R
    // with Shift pressed after it left every click an order forced, until Ctrl's next release.
    if (IsForcedOrderKey(*this, scanCode, key) || (ForcingOrder && scanCode == ForcingKey))
    {
        StopForcing(*this);
    }

    // Port-only (Redux HD): the range rings go as their key comes up, whatever modifiers are held by then.
    const bool ringsLetGo =
        RangeRingsHeld && static_cast<int16_t>(key) == static_cast<int16_t>(Key(MCKeyCommand::RangeRings));

    if (ringsLetGo)
    {
        RangeRingsHeld = false;
    }

    // Port fix (OB-174): any key-up stopped the arrow scrolling (unless it went to a main window
    // pane); now a released scroll key drops out and the ones still held go on.
    ReleaseScrollKey(*this, key, MCKeyCommand::ScrollUp, ScrollKeysHeld);
    ReleaseScrollKey(*this, key, MCKeyCommand::TacticalMapScrollUp, TacScrollKeysHeld);
    ScrollDirection = HeldScrollDirection(ScrollKeysHeld);
    TacScrollDirection = HeldScrollDirection(TacScrollKeysHeld);

    if (const std::shared_ptr<MCGuiObject> target = event.TargetObject();
        target != nullptr && target->ParentObject().get() == MainHolder().get())
    {
        return;
    }

    // Port-only (Redux HD): but not an order's mode as RANGE RINGS is let go (the original has no such key): a jump is
    // aimed with the rings looked at, then clicked.
    if (!IsLanceLink(_Battle->Mode) && !ringsLetGo)
    {
        SetMode(MCInterfaceMode::None);
    }

    if (scanCode == RotateKey && Eye() != nullptr)
    {
        ScrollWait = 0;
    }

    if (const std::shared_ptr<MCTacticalMap> tacMap = ::TacticalMap(); tacMap != nullptr)
    {
        if (static_cast<int16_t>(key) == static_cast<int16_t>(Key(MCKeyCommand::HoldTacticalMap)) && TacMapShown)
        {
            tacMap->HideMe(tacMap->IsHidden() == 0);
            // Port-only (hotfix 0.8.1): once a press.
            TacMapShown = false;
        }
    }

    if (const int32_t artillery = ArtilleryKey(*this, key); artillery >= 0)
    {
        SupportKey(static_cast<size_t>(artillery), false);
    }

    // The lance-link keys (ctrl+F1-F4) wait for a click on the lance's point.
    if (const int32_t lance = LanceKey(*this, key, MCKeyCommand::LinkLance1); lance >= 0 && AnySelected())
    {
        SetMode(static_cast<MCInterfaceMode>(static_cast<int32_t>(MCInterfaceMode::LinkLance1) + lance));
        GuiSystem().SetCurrentCursor(static_cast<MCCursorType>(MCInterfaceCursor::LinkLance));
        GuiSystem().CursorHidden = true;
    }

    if (key == Key(MCKeyCommand::SelectVisible) && Scenario() != nullptr)
    {
        SelectVisibleMechs();
    }
}

auto MCTacticalInterface::ReleaseHeldKeys() -> void
{
    // Port-only (Redux HD 0.9.1, the Astra review of fixes-091): a forced order's key too (Ctrl, LAPTOP's Ctrl+L), whose
    // release a menu over the battle takes: the next click gave a forced order.
    if (ForcingOrder || ForcedOrder != MCForcedOrder::None)
    {
        StopForcing(*this);
    }

    // Port fix: an order's mode held by its key (EJECT's, RUN's...), ended as the key's release ends it: the next click
    // gave the order (a 'Mech's card clicked ejected its pilot). The palette's one-shot mode, chosen by a click, and a
    // lance link's wait for its point stay.
    if (!_Battle->OneShot && !IsLanceLink(_Battle->Mode) && _Battle->Mode != MCInterfaceMode::None)
    {
        SetMode(MCInterfaceMode::None);
    }

    // Port-only (Redux HD): a support armed by its key held, let go as the key's release lets it go: the next click would
    // have called it. One armed by a click waits on for its target.
    for (size_t index = 0; index < MCBattleModel::SupportCommands.size(); index++)
    {
        if (_Battle->Support(MCBattleModel::SupportCommands[index]).KeyArmed)
        {
            SupportKey(index, false);
        }
    }

    RangeRingsHeld = false;
    ScrollKeysHeld = {};
    TacScrollKeysHeld = {};
    ScrollDirection = -1;
    TacScrollDirection = -1;
}
