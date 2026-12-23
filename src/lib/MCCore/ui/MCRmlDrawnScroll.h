#pragma once

#include "gui/MCGuiRef.h"
#include "ui/MCRmlScreen.h"

#include <RmlUi/Core/Types.h>

#include <deque>
#include <optional>
#include <vector>

class MCRmlLayer;

/// <summary>
/// Port-only (CLASSIC; a player's report, 17 Dec: the wheel pressed and a finger scrolled nothing in BRIEFING, PURCHASING
/// and the 'MECH BAY): the lists a screen draws itself (<see cref="MCRmlScreen::DrawnListAt"/>) scrolled as RmlUi scrolls its own
/// boxes, which MODERN's lists are: by the wheel pressed and the mouse moved away from where it was, and by a finger on a
/// touch screen.
/// </summary>
/// <remarks>
/// A press on such a list does something of its own (it picks a unit up, steps an option), so a finger's waits until it
/// shows what it is: let go where it touched, it is a tap; moved up or down, it scrolls, and presses nothing; moved
/// sideways, or held still a moment, it is a press where it touched, and what it picked up goes with it.
/// </remarks>
class MCRmlDrawnScroll
{
public:
    explicit MCRmlDrawnScroll(MCRmlLayer& layer) : _Layer(layer) {}

    /// <summary>
    /// A mouse button down at the window's pixel <paramref name="point"/>: any ends the scrolling the pressed wheel does,
    /// and the wheel's (<paramref name="wheel"/>) starts it over a drawn list; whether this press was the scrolling's, not
    /// the screen's.
    /// </summary>
    bool ButtonDown(bool wheel, Rml::Vector2i point);
    /// <summary>
    /// A mouse button up at the window's pixel <paramref name="point"/>: the wheel's ends the scrolling it did while held;
    /// let go without a move, it goes on until the next press. Whether it was the scrolling's.
    /// </summary>
    bool ButtonUp(bool wheel, Rml::Vector2i point);
    /// <summary>The wheel turned: it ends the scrolling the pressed wheel does, and does nothing else then; whether it did.</summary>
    bool WheelTurned();
    /// <summary>What's held let go where it is (the window lost the player's keys and mouse).</summary>
    void LetGo();
    /// <summary>What's held let go if it's a list from <paramref name="first"/> to before <paramref name="end"/>.</summary>
    void LetGoLists(int first, int end);
    /// <summary>Whether a finger is on a list, the menus' mouse where it is.</summary>
    bool HasFinger() const { return _Finger.has_value(); }

    /// <summary>
    /// A finger down, moved, up or gone (<paramref name="type"/>, SDL's) at <paramref name="touch"/>, with
    /// <paramref name="modifiers"/> held, <paramref name="at"/> seconds on SDL's clock (several of a slow frame's come at
    /// once): whether it was a drawn list's, not RmlUi's to have.
    /// </summary>
    bool Finger(uint32_t type, const Rml::Touch& touch, int modifiers, double at);

    /// <summary>The layer's frame: the list moved on, the mouse at the window's pixel <paramref name="mouse"/>.</summary>
    void Update(Rml::Vector2i mouse);

    /// <summary>
    /// How fast the pressed wheel scrolls (pixels a second, down positive), the mouse <paramref name="away"/> below where
    /// it was pressed: the battle's CHAT's too (gui/MCGuiChatWindow.h), which no layer shows.
    /// </summary>
    static float PressedWheelSpeed(float away);

private:
    /// <summary>A list being scrolled: its screen, and the list as it was found.</summary>
    struct MCHeldList
    {
        MCGuiHandle<MCRmlScreen> Screen;
        MCRmlScreen::MCDrawnList Found;
    };

    /// <summary>The wheel pressed over a list: where, and whether it has scrolled yet.</summary>
    struct MCWheelHeld
    {
        MCHeldList List;
        Rml::Vector2i From;
        bool Moved = false;
    };

    /// <summary>A finger's place at a time (SDL's clock, in seconds).</summary>
    struct MCPlace
    {
        double At = 0.0;
        float Y = 0.0f;
    };

    /// <summary>A finger on a list, not yet a press: waiting to show what it is, or scrolling.</summary>
    struct MCFingerHeld
    {
        MCHeldList List;
        Rml::Touch From;
        Rml::Vector2f Last;
        double Since = 0.0;
        bool Scrolling = false;
        /// <summary>Its last places one way, which say how fast it left, and its last step.</summary>
        std::deque<MCPlace> Places;
        float Step = 0.0f;
    };

    /// <summary>A list still moving after the finger that threw it let go.</summary>
    struct MCThrown
    {
        MCHeldList List;
        /// <summary>Window pixels a second, down positive.</summary>
        float Speed = 0.0f;
    };

    /// <summary>The drawn list under a point of the layer's top screen.</summary>
    std::optional<MCHeldList> ListAt(Rml::Vector2i point, bool columnToo) const;
    /// <summary>The list scrolled; whether it still shows, on the layer's top screen.</summary>
    bool Scroll(const MCHeldList& list, float pixels) const;
    /// <summary>The finger's places too old to say how fast it goes at <paramref name="now"/> dropped.</summary>
    static void Forget(MCFingerHeld& finger, double now);
    /// <summary>
    /// How far the mouse at the window's pixel <paramref name="mouse"/> is from where the wheel was pressed, in the layer's
    /// units; past the wheel's rest, it's noted as moved.
    /// </summary>
    Rml::Vector2f WheelAway(Rml::Vector2i mouse);
    /// <summary>The finger on a list does nothing more until it goes.</summary>
    void DropFinger();
    /// <summary>
    /// The finger's press given to RmlUi after all, where it touched, then moved to where it is; none with the list
    /// changed since, whose row there may be another. Whether it was given.
    /// </summary>
    bool PressAfterAll(int modifiers);

    MCRmlLayer& _Layer;
    std::optional<MCWheelHeld> _Wheel;
    /// <summary>The wheel's press was the scrolling's, not the screen's: its letting go is too.</summary>
    bool _WheelDown = false;
    std::optional<MCFingerHeld> _Finger;
    /// <summary>The fingers put down while one was on a list, which do nothing until they go.</summary>
    std::vector<Rml::TouchId> _Others;
    std::optional<MCThrown> _Thrown;
    double _LastFrame = 0.0;
};
