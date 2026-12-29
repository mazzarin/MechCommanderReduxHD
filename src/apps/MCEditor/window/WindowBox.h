#pragma once

#include "MapPickTool.h"
#include "window/WindowUi.h"

// Port-only (Redux HD): the editor's dialog boxes on the systems without MFC. A box is a document over the window, which
// takes nothing else until it's done: MainWindow::run waits for it as DoModal does, so what asks something in a box is
// written as it is with MFC.

class WindowBox;

/// <summary>What a box asks of the window it's in.</summary>
class WindowBoxHost
{
public:
    virtual ~WindowBoxHost() = default;
    /// <summary>Shows <paramref name="box"/> over those open, and waits until it's done.</summary>
    /// <returns>Whether it was accepted.</returns>
    virtual bool runBox(WindowBox& box) = 0;
    /// <summary>
    /// Has the map maker pick on the map what <paramref name="mode"/> says (<see cref="MapPickTool"/>), and waits until
    /// it's done. The boxes open aren't shown meanwhile.
    /// </summary>
    /// <returns>What was picked; none for a pick given up.</returns>
    virtual std::optional<MapPick> pickOnMap(int32_t mode) = 0;
};

class WindowBox
{
public:
    virtual ~WindowBox() = default;
    /// <summary>Its document.</summary>
    virtual const char* file() const = 0;
    /// <summary>Its document is made: the box fills it in.</summary>
    virtual void opened(Rml::ElementDocument& document) = 0;
    /// <summary>Takes an event of an element with an <c>act</c>.</summary>
    virtual void act(const UiAct& act) = 0;
    /// <summary>Takes a key no field or button takes, as a list's arrows.</summary>
    /// <returns>Whether it's one of the box's.</returns>
    virtual bool key([[maybe_unused]] SDL_Keycode key) { return false; }
    /// <summary>Its first button: checks what's in the box, and ends it when that's all right.</summary>
    virtual void accept() { end(true); }
    /// <summary>Its Cancel button, or Escape.</summary>
    virtual void cancel() { end(false); }
    /// <summary>Enter, but on a button or in a field of several lines.</summary>
    virtual void enter() { accept(); }
    /// <summary>Shows what changed, before each drawing.</summary>
    virtual void update() {}
    /// <summary>
    /// Whether something in it would be lost if the window closed: it's answered first then, as each is over an open map.
    /// </summary>
    virtual bool keepsWindow() const { return false; }
    /// <summary>A picture its document shows by <paramref name="name"/>.</summary>
    virtual std::optional<WindowUi::Picture> picture([[maybe_unused]] std::string_view name) const
    {
        return std::nullopt;
    }

    bool isDone() const { return _isDone; }
    bool isAccepted() const { return _isAccepted; }

protected:
    void end(bool isAccepted)
    {
        _isDone = true;
        _isAccepted = isAccepted;
    }

private:
    bool _isDone = false;
    bool _isAccepted = false;
};

/// <summary>A list's pick by the Up and Down keys: the line before or after <paramref name="picked"/>.</summary>
std::optional<size_t> pickedByKey(SDL_Keycode key, const std::optional<size_t>& picked, size_t count);
/// <summary><paramref name="thumbnail"/>'s picture as the documents show one.</summary>
class Thumbnail;
WindowUi::Picture pictureOfThumbnail(const Thumbnail& thumbnail);
