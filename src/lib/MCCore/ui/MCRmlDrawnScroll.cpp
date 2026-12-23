#include "stdafx.h"
#include "ui/MCRmlDrawnScroll.h"
#include "ui/MCRmlLayer.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/SystemInterface.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
    // The pressed wheel's and a thrown list's feel are RmlUi's own (its ScrollController.cpp and Context.cpp), so CLASSIC's
    // lists go as MODERN's do.

    /// <summary>How near where it was pressed the mouse scrolls nothing, in dp, and how the speed grows past it.</summary>
    constexpr float WheelRest = 10.0f;
    constexpr float WheelSpeed = 0.09f;
    /// <summary>How fast a thrown list slows (a share of its speed a second), and the speed it stops under (pixels a second).</summary>
    constexpr float ThrownSlowing = 5.0f;
    constexpr float ThrownLeast = 30.0f;
    /// <summary>A finger still for this long before it lets go throws nothing (seconds); its speed is over as long.</summary>
    constexpr double ThrowWindow = 0.1;
    /// <summary>The longest a frame counts for (seconds): a late one doesn't jump a list on.</summary>
    constexpr double LongestFrame = 1.0 / 15.0;

    /// <summary>How far a finger moves before it's no tap, in dp, and how long it rests before it's a press (seconds).</summary>
    constexpr float TapReach = 4.0f;
    constexpr double PressAfter = 0.4;

    double Now()
    {
        return Rml::GetSystemInterface()->GetElapsedTime();
    }

    Rml::Vector2i Whole(Rml::Vector2f point)
    {
        return {static_cast<int>(point.x), static_cast<int>(point.y)};
    }
}

std::optional<MCRmlDrawnScroll::MCHeldList> MCRmlDrawnScroll::ListAt(Rml::Vector2i point, bool columnToo) const
{
    const MCOptionalRef<MCRmlScreen> top = _Layer.Top();

    if (!top.has_value())
    {
        return std::nullopt;
    }

    const std::optional<MCRmlScreen::MCDrawnList> list = top->get().DrawnListAt(point);

    if (!list.has_value() || (list->OnColumn && !columnToo))
    {
        return std::nullopt;
    }

    return MCHeldList{.Screen = top->get().shared_from_this(), .Found = *list};
}

bool MCRmlDrawnScroll::Scroll(const MCHeldList& list, float pixels) const
{
    const MCOptionalRef<MCRmlScreen> top = _Layer.Top();

    if (!top.has_value() || !list.Screen.Is(top->get()))
    {
        return false;
    }

    return top->get().ScrollDrawnList(list.Found.Which, pixels);
}

bool MCRmlDrawnScroll::ButtonDown(bool wheel, Rml::Vector2i point)
{
    const bool ended = WheelTurned();

    if (!wheel)
    {
        return false;
    }

    if (std::optional<MCHeldList> list = ended ? std::nullopt : ListAt(point, true); list.has_value())
    {
        _Wheel = MCWheelHeld{.List = std::move(*list), .From = point};
    }

    _WheelDown = ended || _Wheel.has_value();
    return _WheelDown;
}

Rml::Vector2f MCRmlDrawnScroll::WheelAway(Rml::Vector2i mouse)
{
    const Rml::Vector2f away = Rml::Vector2f(mouse - _Wheel->From) / _Layer.Unit();
    // Moved sideways, it's held too (RmlUi's), though a list goes only up and down.
    _Wheel->Moved = _Wheel->Moved || std::max(std::abs(away.x), std::abs(away.y)) >= WheelRest;
    return away;
}

float MCRmlDrawnScroll::PressedWheelSpeed(float away)
{
    return std::abs(away) < WheelRest ? 0.0f : WheelSpeed * away * std::abs(away);
}

bool MCRmlDrawnScroll::ButtonUp(bool wheel, Rml::Vector2i point)
{
    if (wheel && _Wheel.has_value())
    {
        // Moved and let go within a frame, it was held all the same.
        WheelAway(point);
    }

    if (wheel && _Wheel.has_value() && _Wheel->Moved)
    {
        _Wheel.reset();
    }

    return wheel && std::exchange(_WheelDown, false);
}

void MCRmlDrawnScroll::DropFinger()
{
    if (_Finger.has_value())
    {
        _Others.push_back(_Finger->From.identifier);
        _Finger.reset();
    }
}

bool MCRmlDrawnScroll::WheelTurned()
{
    // The row a finger waits on may be another once the mouse acts: it presses none.
    DropFinger();
    _Thrown.reset();
    return std::exchange(_Wheel, std::nullopt).has_value();
}

void MCRmlDrawnScroll::LetGo()
{
    DropFinger();
    _Wheel.reset();
    _Thrown.reset();
}

void MCRmlDrawnScroll::LetGoLists(int first, int end)
{
    const auto among = [first, end](const auto& held)
    { return held.has_value() && held->List.Found.Which >= first && held->List.Found.Which < end; };

    if (among(_Finger))
    {
        DropFinger();
    }

    if (among(_Wheel))
    {
        _Wheel.reset();
    }

    if (among(_Thrown))
    {
        _Thrown.reset();
    }
}

void MCRmlDrawnScroll::Forget(MCFingerHeld& finger, double now)
{
    std::erase_if(finger.Places, [now](const MCPlace& place) { return now - place.At > ThrowWindow; });
}

bool MCRmlDrawnScroll::PressAfterAll(int modifiers)
{
    const std::optional<MCHeldList> there = ListAt(Whole(_Finger->From.position), false);

    if (!Scroll(_Finger->List, 0.0f) || !there.has_value() || there->Found != _Finger->List.Found)
    {
        DropFinger();
        return false;
    }

    const MCFingerHeld finger = *std::exchange(_Finger, std::nullopt);

    Rml::Touch now = finger.From;
    now.position = finger.Last;
    _Layer.Context().ProcessTouchStart(Rml::TouchList{finger.From}, modifiers);
    _Layer.Context().ProcessTouchMove(Rml::TouchList{now}, modifiers);
    return true;
}

bool MCRmlDrawnScroll::Finger(uint32_t type, const Rml::Touch& touch, int modifiers, double at)
{
    if (const auto other = std::ranges::find(_Others, touch.identifier); other != _Others.end())
    {
        if (type != SDL_EVENT_FINGER_MOTION)
        {
            _Others.erase(other);
        }

        // Down again, its going was never told: it's a new one.
        if (type != SDL_EVENT_FINGER_DOWN)
        {
            return true;
        }
    }

    if (type == SDL_EVENT_FINGER_DOWN && !_Finger.has_value())
    {
        _Thrown.reset();
        _Wheel.reset();
        std::optional<MCHeldList> list = ListAt(Whole(touch.position), false);

        if (!list.has_value())
        {
            return false;
        }

        // What's under it shows as under the mouse (a unit's details) while the finger says what it is.
        const Rml::Vector2i point = Whole(touch.position);
        _Layer.Context().ProcessMouseMove(point.x, point.y, modifiers);
        _Finger = MCFingerHeld{.List = std::move(*list),
                               .From = touch,
                               .Last = touch.position,
                               .Since = Now(),
                               .Places = {MCPlace{.At = at, .Y = touch.position.y}}};
        return true;
    }

    if (!_Finger.has_value())
    {
        return false;
    }

    if (touch.identifier != _Finger->From.identifier)
    {
        // A second finger does nothing while the first is on a list; one down before it is RmlUi's still.
        if (type == SDL_EVENT_FINGER_DOWN)
        {
            _Others.push_back(touch.identifier);
        }

        return type == SDL_EVENT_FINGER_DOWN;
    }

    MCFingerHeld& finger = *_Finger;

    if (type == SDL_EVENT_FINGER_MOTION)
    {
        const float step = touch.position.y - finger.Last.y;
        const Rml::Vector2f moved = touch.position - finger.From.position;
        finger.Last = touch.position;
        Forget(finger, at);

        // Turned back, only the way it goes now counts, from where it turned.
        if (step * finger.Step < 0.0f && !finger.Places.empty())
        {
            finger.Places.erase(finger.Places.begin(), finger.Places.end() - 1);
        }

        finger.Step = step != 0.0f ? step : finger.Step;
        finger.Places.push_back({.At = at, .Y = touch.position.y});

        if (finger.Scrolling)
        {
            static_cast<void>(Scroll(finger.List, -step));
        }
        else if (const float reach = TapReach * _Layer.Unit(); moved.SquaredMagnitude() > reach * reach)
        {
            if (std::abs(moved.y) < std::abs(moved.x))
            {
                static_cast<void>(PressAfterAll(modifiers));
                return true;
            }

            finger.Scrolling = true;
            static_cast<void>(Scroll(finger.List, -moved.y));
        }

        return true;
    }

    if (type == SDL_EVENT_FINGER_UP && !finger.Scrolling)
    {
        if (PressAfterAll(modifiers))
        {
            _Layer.Context().ProcessTouchEnd(Rml::TouchList{touch}, modifiers);
        }

        std::erase(_Others, touch.identifier);
        return true;
    }

    if (type == SDL_EVENT_FINGER_UP)
    {
        // Thrown as fast as it went over its last moments, its last place among them.
        Forget(finger, at);

        if (!finger.Places.empty() && at > finger.Places.front().At)
        {
            const auto over = static_cast<float>(at - finger.Places.front().At);
            _Thrown = MCThrown{.List = finger.List, .Speed = (finger.Places.front().Y - touch.position.y) / over};
            _LastFrame = Now();
        }
    }

    _Finger.reset();
    return true;
}

void MCRmlDrawnScroll::Update(Rml::Vector2i mouse)
{
    const double now = Now();
    const auto seconds = static_cast<float>(std::clamp(now - std::exchange(_LastFrame, now), 0.0, LongestFrame));

    if (_Wheel.has_value())
    {
        if (!Scroll(_Wheel->List, PressedWheelSpeed(WheelAway(mouse).y) * seconds))
        {
            _Wheel.reset();
        }
    }

    if (_Thrown.has_value())
    {
        const bool shown = Scroll(_Thrown->List, _Thrown->Speed * seconds);
        _Thrown->Speed *= 1.0f - ThrownSlowing * seconds;

        if (!shown || std::abs(_Thrown->Speed) < ThrownLeast)
        {
            _Thrown.reset();
        }
    }

    if (_Finger.has_value() && !Scroll(_Finger->List, 0.0f))
    {
        // Its list left the screen (F7, another screen over it): it does nothing to the next one, nor to it come back.
        DropFinger();
    }

    if (_Finger.has_value() && !_Finger->Scrolling && now - _Finger->Since >= PressAfter)
    {
        static_cast<void>(PressAfterAll(0));
    }
}
