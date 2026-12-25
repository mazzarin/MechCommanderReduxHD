#pragma once

#include "ui/MCRmlDrawnScroll.h"
#include "ui/MCRmlScreen.h"

namespace Rml
{
    class Context;
}

class MCRmlKit;

/// <summary>
/// Port-only (SPEC-menus.md, "Where the menus sit"): one of the menus' RmlUi contexts over the window, with the
/// screens made on it. The menus' layer lays out in the menus' unit (one 1998 pixel, the window over
/// <c>min(width / 640, height / 480)</c>); the mission's, over a running mission (its results, its pause), in the
/// mission's INTERFACE SIZE; the deck's, under the mission's, the battle's own interface in MODERN, drawn smaller to
/// fit a narrow window (MCRmlMenus::DeckUnit). Its dp ratio is its unit: a style sheet's <c>dp</c> is one unit at any
/// window size.
/// </summary>
/// <remarks>
/// The keys (SPEC-menus.md, "Without a mouse"): RmlUi moves the focus (Tab, the arrows by <c>nav</c>) and presses what
/// has it (Enter); the layer takes Escape to the top screen's <see cref="MCRmlScreen::Back"/>, Q and E to its tabs,
/// shows the focus's ring only after a key and takes it away when the mouse moves, and hands the screen the keys left
/// (<see cref="MCRmlScreen::OnKey"/>).
/// </remarks>
class MCRmlLayer
{
    struct Key
    {
        explicit Key() = default;
    };

public:
    /// <summary>Which of the three it is.</summary>
    enum class MCKind
    {
        /// <summary>The menus' own, out of a mission.</summary>
        Menus,
        /// <summary>Over a running mission, at INTERFACE SIZE.</summary>
        Mission,
        /// <summary>
        /// Port-only (Redux HD): the battle's own interface in MODERN (the deck), under the mission's; it takes only
        /// its own events (<see cref="HandleDeckEvent"/>).
        /// </summary>
        Deck,
        /// <summary>Port-only (Redux HD): words over every screen (the frame log's time); it takes no events.</summary>
        Over
    };

    /// <summary>The layer's unit in window pixels for a window of a size (its dp ratio).</summary>
    using MCUnit = std::function<float(int32_t width, int32_t height)>;

    /// <summary>A layer over context <paramref name="context"/> (its owner's, MCRmlMenus).</summary>
    MCRmlLayer(Key, Rml::Context& context, MCKind kind, MCUnit unit, MCRmlKit& kit);
    ~MCRmlLayer();
    MCRmlLayer(const MCRmlLayer&) = delete;
    MCRmlLayer& operator=(const MCRmlLayer&) = delete;

    /// <summary>Made by the menus' owner alone.</summary>
    static std::unique_ptr<MCRmlLayer> Make(Rml::Context& context, MCKind kind, MCUnit unit, MCRmlKit& kit)
    {
        return std::make_unique<MCRmlLayer>(Key{}, context, kind, std::move(unit), kit);
    }

    /// <summary>
    /// Makes a <typeparamref name="T"/> from <paramref name="args"/> on this layer, sets it up with
    /// <paramref name="setup"/> (its document, its keys, its Back), and keeps it: the layer is its only owner.
    /// </summary>
    template <typename T, typename Setup, typename... Args>
        requires std::derived_from<T, MCRmlScreen> && std::invocable<Setup&, T&>
    MCGuiHandle<T> CreateChild(Setup&& setup, Args&&... args)
    {
        MCGuiRef<T> made = MCGuiRef<T>::Make(std::forward<Args>(args)...);
        made->Attach(*this);
        setup(*made);
        MCGuiHandle<T> handle = made.Handle();
        _Screens.push_back(MCGuiRef<MCRmlScreen>(std::move(made)));
        return handle;
    }

    /// <summary>Lets go of <paramref name="screen"/>, which destroys it (MCRmlScreen::Close).</summary>
    void Remove(const MCRmlScreen& screen);

    MCKind Kind() const { return _Kind; }
    Rml::Context& Context() const { return _Context; }
    /// <summary>
    /// Port-only (CLASSIC): the lists from <paramref name="first"/> to before <paramref name="end"/> a screen draws itself
    /// let go, as they were replaced under what held them.
    /// </summary>
    void LetGoLists(int first, int end) { _DrawnScroll.LetGoLists(first, end); }
    MCRmlKit& Kit() const { return _Kit; }

    /// <summary>The layer's unit now, in window pixels (its dp ratio).</summary>
    float Unit() const;
    /// <summary>The window is <paramref name="width"/> x <paramref name="height"/> pixels: the layer laid out for it.</summary>
    void SetWindow(int32_t width, int32_t height);

    /// <summary>
    /// The screen shown on top (the last one shown, one of only words after the rest: MCRmlScreen::OnlyWords); none when
    /// none shows.
    /// </summary>
    MCOptionalRef<MCRmlScreen> Top() const;
    /// <summary>Whether any screen of the layer shows.</summary>
    bool Showing() const { return Top().has_value(); }
    /// <summary>The screens on the layer, oldest first.</summary>
    size_t Count() const { return _Screens.size(); }

    /// <summary>
    /// The window's event <paramref name="event"/> for the layer's screens; whether it was theirs (a mouse, key or text
    /// event while a screen shows: the game doesn't see it).
    /// </summary>
    bool HandleEvent(const SDL_Event& event);

    /// <summary>
    /// Port-only (Redux HD; SPEC-menus.md, "The deck takes only its own"): the window's event <paramref name="event"/>
    /// for the deck's screens, whether it was theirs. RmlUi follows every move of the mouse; the deck takes the mouse
    /// only where one of its elements is under it (an element whose <c>pointer-events</c> are <c>none</c> isn't), and
    /// keys only while a text box of its has the focus. A press keeps its release and the moves between with whichever
    /// took it, the deck or the game, wherever it ends; a press the game takes takes the focus from the deck.
    /// </summary>
    bool HandleDeckEvent(const SDL_Event& event);

    /// <summary>
    /// Port-only (Redux HD): whether the mouse is over one of the layer's elements as RmlUi last saw it (or presses
    /// one): the deck's, where the battle is over nothing.
    /// </summary>
    bool MouseOver() const;

    /// <summary>A screen shows (<see cref="MCRmlScreen::Show"/>): on top from now on.</summary>
    void Shown(MCRmlScreen& screen);
    /// <summary>A screen hides.</summary>
    void Hidden(MCRmlScreen& screen);

    /// <summary>The layer's frame, before its draws are recorded: the kit's controls kept up, then RmlUi's layout.</summary>
    void Update();

    /// <summary>
    /// Port-only: whether the layer's frame has anything to do: a screen shows, or something was done since the last one
    /// (<see cref="NoteChange"/>). RmlUi walks every element of every document each update, hidden ones too, and the
    /// menus' screens are kept through a battle: CLASSIC's briefing alone is over 11,000 elements.
    /// </summary>
    bool NeedsUpdate() const { return _Changed || Showing(); }
    /// <summary>
    /// Port-only: a document was read, hidden or closed: the layer is updated once more for it with nothing shown (its
    /// models' rows made, its lists let go, a closed one freed with its pictures). What a hidden screen's model says
    /// after that is laid out as it shows.
    /// </summary>
    void NoteChange() { _Changed = true; }

    /// <summary>Port-only (SPEC-menus.md's stage 3): the game's frame for the screens shown (each's OnFrame), oldest first.</summary>
    void Tend();

    /// <summary>Hides every screen shown (an old screen came up over them).</summary>
    void HideAll();

    /// <summary>
    /// A key RmlUi left (RmlUi's KeyIdentifier): Escape to the top screen's Back, Q and E to its tabs, the rest to the
    /// screen (MCRmlScreen::OnKey); one the top screen leaves on to the screen under it while it passes keys
    /// (MCRmlScreen::PassesKeys); whether it was used.
    /// </summary>
    bool TakeKey(int key, int modifiers);

    /// <summary>
    /// Port-only: a key pressed <paramref name="key"/> to the top screen as typed (MCRmlScreen::OnTyped), and on to the
    /// screen under it while it passes keys (MCRmlScreen::PassesKeys), unless a text box has the focus; whether one
    /// took it.
    /// </summary>
    bool GiveTyped(const SDL_KeyboardEvent& key);

    /// <summary>Whether a text box has the focus (its letters are typed, not keys).</summary>
    bool Typing() const;

    /// <summary>
    /// Port-only (SPEC-menus.md's cards): whether the menus' key <paramref name="key"/> (SDL's) is down now, as the
    /// layers' key events say: DEPLOY's 1, 2 and 3 held while the right button sends (the game's own key state
    /// never sees the keys the menus take).
    /// </summary>
    static bool Held(SDL_Keycode key);

    /// <summary>The screens shown, the top first, each pinned while the caller holds them.</summary>
    std::vector<std::shared_ptr<MCRmlScreen>> ShownTopFirst() const;

private:
    /// <summary>TakeKey's for one screen.</summary>
    bool TakeKeyOn(MCRmlScreen& screen, int key, int modifiers);

    /// <summary>Port-only (Redux HD): which took the mouse's press held now (<see cref="HandleDeckEvent"/>).</summary>
    enum class MCPressHolder
    {
        /// <summary>No button is down.</summary>
        None,
        /// <summary>The deck took the press.</summary>
        Deck,
        /// <summary>The game took it.</summary>
        Game
    };

    Rml::Context& _Context;
    MCKind _Kind;
    MCUnit _Unit;
    MCRmlKit& _Kit;
    int32_t _Width = 0;
    int32_t _Height = 0;
    std::vector<MCGuiRef<MCRmlScreen>> _Screens;
    /// <summary>The screens shown, the top last.</summary>
    std::vector<MCGuiHandle<MCRmlScreen>> _ShownOrder;
    /// <summary>Port-only: something was done since the last update (<see cref="NoteChange"/>).</summary>
    bool _Changed = false;
    /// <summary>Port-only (Redux HD): the deck's press held now, and the buttons down in it (SDL's button mask).</summary>
    MCPressHolder _PressHolder = MCPressHolder::None;
    uint32_t _ButtonsDown = 0;
    /// <summary>Escape left the deck's chat line: its key up is the deck's too.</summary>
    bool _EscapeLeft = false;
    /// <summary>Port-only (CLASSIC): the wheel pressed and a finger over the lists a screen draws itself.</summary>
    MCRmlDrawnScroll _DrawnScroll{*this};
    /// <summary>Where the mouse was last, in the window's pixels.</summary>
    Rml::Vector2i _Mouse;
};
