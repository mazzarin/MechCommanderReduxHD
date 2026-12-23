#pragma once

#include <RmlUi/Core/ObserverPtr.h>
#include <RmlUi/Core/Types.h>
#include <SDL3/SDL_events.h>

#include "gui/MCGuiRef.h"
#include "gui/MCScreenChange.h"
#include "lib/MCOptionalRef.h"

#include <map>
#include <optional>
#include <string>

namespace Rml
{
    class Context;
    class Element;
    class ElementDocument;
    class Event;
    enum class EventId : uint16_t;
}

class MCRmlLayer;

namespace MCRmlArt
{
    class MCPicturesAhead;
}

/// <summary>A key the hint line names, with what it does on the screen (SPEC-menus.md, "Titles and bars").</summary>
struct MCRmlKeyHint
{
    /// <summary>The key's name as boxed (<c>ESC</c>, <c>Q E</c>, <c>ENTER</c>; arrows each boxed: <c>↑ ↓</c>).</summary>
    std::string Key;
    /// <summary>What it does, in Fine capitals (<c>BACK</c>, <c>CHANGE TAB</c>).</summary>
    std::string Does;
};

/// <summary>When a screen's preparation (MCRmlScreen::Prepare) reads and lays out its document.</summary>
enum class MCPrepared : uint8_t
{
    /// <summary>
    /// Live from the press, a piece a frame, as the screen before fades out; its pictures waited for.
    /// </summary>
    Live,
    /// <summary>
    /// Port-only (SPEC-menus.md: no stutter): its files read on the menus' readers from the press
    /// (MCRmlFiles::ReadAhead), the document read and laid out once the screen before is dark, in frames no one sees;
    /// its pictures asked for then, and waited for by its Ready (the change's dark waits on it).
    /// </summary>
    InTheDark,
};

/// <summary>
/// Port-only (SPEC-menus.md, "How it's built" and "PR #59's rules on RmlUi"): a remade screen, made on its layer
/// (<see cref="MCRmlLayer::CreateChild"/>), which owns it and hands out an <see cref="MCGuiHandle"/>; it owns its RML
/// document, read from the app's <c>ui</c> folder. Opening it is the screen flow's (MCScreenFlow): its
/// <see cref="Prepare"/> pieces run live from the press (the document read hidden, styled and laid out, its first frame
/// recorded), then <see cref="Show"/> once the screen before is dark, polled <see cref="Ready"/> until its first frame
/// is whole; <see cref="Hide"/> when another shows. <see cref="Open"/> does it all at once (tools, tests).
/// </summary>
/// <remarks>
/// Destroy is an event on a live screen, as an MCGuiObject's: <see cref="OnDestroy"/> (an override does its part, then
/// calls its base's) while its document and models are still there, then the base closes the document. RmlUi's
/// pointers stay at its interface: the screen hands out references.
/// </remarks>
class MCRmlScreen : public std::enable_shared_from_this<MCRmlScreen>
{
public:
    MCRmlScreen();
    /// <summary>Runs <see cref="Destroy"/> if nothing did.</summary>
    virtual ~MCRmlScreen();
    MCRmlScreen(const MCRmlScreen&) = delete;
    MCRmlScreen& operator=(const MCRmlScreen&) = delete;

    /// <summary>The document the screen shows (a path under the app's <c>ui</c> folder), set before it's prepared.</summary>
    void SetDocument(std::string path) { _Path = std::move(path); }
    const std::string& DocumentPath() const { return _Path; }

    /// <summary>
    /// The work that makes the screen, a piece a frame (the screen flow's Prepare): its models made and its document
    /// read, hidden; styled and laid out; its pictures read ahead (MCRmlArt::ReadAhead: off the game's thread, waited
    /// for); its first frame recorded, which sets its letters. A piece that fails leaves <see cref="Error"/> set, and the
    /// pieces after it do nothing. <paramref name="when"/>: the document read live, or in the dark (MCPrepared).
    /// </summary>
    std::vector<MCScreenChange::MCPiece> Prepare(MCPrepared when = MCPrepared::Live);

    /// <summary>
    /// Port-only (SPEC-menus.md: no stutter): the document's files read on the menus' readers (MCRmlFiles::ReadAhead),
    /// so its read later reads none on the game's thread; nothing once it is read.
    /// </summary>
    void ReadFilesAhead() const;

    /// <summary>Runs <see cref="Prepare"/>'s pieces now and shows the screen; why not when its document can't be read.</summary>
    std::expected<void, std::string> Open();

    /// <summary>
    /// Port-only (SPEC-first-use.md): the letters its text is drawn in made now, as its first frame would make them
    /// (MCRmlRecorder's LettersUse): the face's letters at each size its elements are styled in, shown or not, in each
    /// weight they use (a class may set another), and the letters its text has past those a size starts with. For a
    /// screen over the battlefield, made in the load: its first frames are play's, as a page's first show is.
    /// </summary>
    void MakeLetters() const;

    /// <summary>
    /// Port-only (SPEC-menus.md's INTERFACE STYLE): the document of the style the menus are in, for a screen drawn in
    /// both (a path as <see cref="SetDocument"/>'s); empty for one drawn in one.
    /// </summary>
    virtual std::string StyleDocument() const { return {}; }
    /// <summary>
    /// Port-only: whether the menus' style can switch while this screen shows: it has both, and holds nothing half done (a
    /// drag, a deal).
    /// </summary>
    virtual bool SwitchesStyle() const { return !StyleDocument().empty(); }
    /// <summary>
    /// Port-only: whether it doesn't switch (<see cref="SwitchesStyle"/>) only until what comes by itself does (a host's
    /// answer): the player's press is kept till then.
    /// </summary>
    virtual bool SwitchesSoon() const { return false; }
    /// <summary>
    /// Port-only: the screen drawn in the menus' style now (<see cref="StyleDocument"/>), where it stands: its document
    /// and models made again in the other one, what it holds kept (<see cref="OnStyleLeft"/>,
    /// <see cref="OnStyleTaken"/>), its scrolled lists where they were when that style last showed. Never hidden on the
    /// way, so nothing it watches stops. Nothing when it's in that style already.
    /// </summary>
    void Restyle();

    /// <summary>Shows the prepared screen, over the layer's others, its focus where the player most likely wants it.</summary>
    void Show();
    /// <summary>Hides the screen, kept as it is (shown again by <see cref="Show"/>).</summary>
    void Hide();
    bool Shown() const { return _Shown; }
    /// <summary>Whether the screen's first frame is whole: prepared, its pictures read.</summary>
    bool Ready() const;
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): the pictures its document draws now read ahead (MCRmlArt::ReadAhead),
    /// those drawn or being read left out: <see cref="Prepare"/>'s, and a screen's set up after it (the campaign's, in
    /// the dark) again once set up.
    /// </summary>
    void ReadPictures();
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): the pictures its model puts in later (<see cref="LaterPictures"/>) read
    /// ahead again, not waited for, as what it shows changes (PURCHASING's tab shown, its store as it is now).
    /// </summary>
    void ReadLaterPictures();
    /// <summary>
    /// Port-only (SPEC-first-use.md): every picture read ahead, shown and hidden, made now on the calling thread where
    /// the readers haven't yet: a screen made in a mission's load, whose first frame is play's (the battle's deck).
    /// </summary>
    void FinishPictures();
    /// <summary>Whether the pictures read ahead are made (none read ahead: so).</summary>
    bool PicturesIn() const;
    /// <summary>Whether those it hid as it was prepared (its other tabs'), read ahead too, are made (tests).</summary>
    bool HiddenPicturesIn() const;
    /// <summary>What leaving the screen does before the one under it shows (the screen flow's Leave); nothing here.</summary>
    virtual void Leave() {}

    /// <summary>
    /// Port-only (SPEC-menus.md's stage 3): the screen's work for a frame while it shows (a list kept up, a job moved
    /// along), on the game's frame (ui/MCRmlFlow's Tend); nothing here.
    /// </summary>
    virtual void OnFrame() {}

    /// <summary>
    /// What Escape and the screen's way-back button do (the screen flow's Back, set by whoever opens the screen); with
    /// none set, the screen hides.
    /// </summary>
    std::function<void()> Back;

    /// <summary>The keys the hint line names at its right (SPEC-menus.md, "Without a mouse").</summary>
    std::vector<MCRmlKeyHint> Keys;
    /// <summary>The hint line's keys put again from <see cref="Keys"/> (they changed while the screen shows).</summary>
    void ShowKeys();

    /// <summary>Port-only (CLASSIC): a list a screen draws itself, as <see cref="DrawnListAt"/> finds it.</summary>
    struct MCDrawnList
    {
        /// <summary>Which of the screen's it is, by a number of the screen's own.</summary>
        int Which = 0;
        /// <summary>The point is on its scroll column, which a press holds.</summary>
        bool OnColumn = false;
        /// <summary>How far it's scrolled and how much it holds: with either changed, another row may be at the point.</summary>
        int Offset = 0;
        int Length = 0;

        bool operator==(const MCDrawnList&) const = default;
    };

    /// <summary>
    /// Port-only (CLASSIC): the list under the window's pixel <paramref name="point"/> that the screen draws itself, no
    /// box of RmlUi's (which scrolls its own by a pressed wheel and a finger; ui/MCRmlDrawnScroll does these), while it
    /// has more than it shows; none.
    /// </summary>
    virtual std::optional<MCDrawnList> DrawnListAt(Rml::Vector2i /*point*/) { return std::nullopt; }
    /// <summary>
    /// Port-only (CLASSIC): list <paramref name="which"/> scrolled <paramref name="pixels"/> of the window's down (up
    /// negative), a part of one kept; whether it still shows, with more than its pane holds.
    /// </summary>
    virtual bool ScrollDrawnList(int /*which*/, float /*pixels*/) { return false; }

    /// <summary>A window over a screen (shown modal: the screens under it take no input while it shows).</summary>
    bool Modal = false;

    /// <summary>
    /// Port-only: a window docked beside the screen under it (the operation's video at BRIEFING's orders): the keys it
    /// leaves go on to that screen (MCRmlLayer::TakeKey), as its mouse does where the window has nothing.
    /// </summary>
    bool PassesKeys = false;

    /// <summary>Why the document couldn't be read or made; empty when it was.</summary>
    const std::string& Error() const { return _Error; }

    /// <summary>The screen's document (none before it is read, or once the screen is destroyed).</summary>
    MCOptionalRef<Rml::ElementDocument> Document() const;
    /// <summary>The element <paramref name="id"/> of the screen's document; none without one.</summary>
    MCOptionalRef<Rml::Element> ElementById(const std::string& id) const;

    /// <summary>The layer the screen is on.</summary>
    MCRmlLayer& Layer() const;

    /// <summary>
    /// Destroys the screen, once: its own cleanup (<see cref="OnDestroy"/>), then its document closed and taken off its
    /// layer. Run when its layer lets go of it, or when called.
    /// </summary>
    void Destroy();
    /// <summary>The class's own cleanup, run first by <see cref="Destroy"/>; nothing in the base.</summary>
    virtual void OnDestroy() {}
    bool WasDestroyed() const { return _Destroyed; }
    /// <summary>Takes the screen off its layer, which destroys it.</summary>
    void Close();

    /// <summary>
    /// A key the kit and RmlUi left to the screen (<see cref="MCRmlLayer"/>: Delete on a save, Space on a video);
    /// whether the screen used it.
    /// </summary>
    virtual bool OnKey(int key, int modifiers);

    /// <summary>
    /// Whether the screen takes the keys first, as SDL sends them (<see cref="OnRawKey"/>), before RmlUi and the kit:
    /// CONTROLS waiting for a key, where every key is the binding, Escape and the arrows too.
    /// </summary>
    virtual bool TakesKeys() const { return false; }
    /// <summary>Whether it only says something (MCBattlePlate): it takes no events, so it is never on top of one that does.</summary>
    virtual bool OnlyWords() const { return false; }
    /// <summary>A key pressed or let go while the screen <see cref="TakesKeys"/>; whether it used it (else RmlUi has it).</summary>
    virtual bool OnRawKey(const SDL_KeyboardEvent& /*key*/) { return false; }
    /// <summary>
    /// Port-only: a key pressed (or repeated) on the screen while no text box has the focus, before RmlUi and the kit;
    /// whether the screen took it as typed, so that it presses nothing: the campaign screen's 1998 cheat codes, whose
    /// letters are its keys too (E's tab). None here.
    /// </summary>
    virtual bool OnTyped(const SDL_KeyboardEvent& /*key*/) { return false; }

protected:
    /// <summary>The screen's models, made in its layer's context before its document is read (RmlUi binds them then).</summary>
    virtual void MakeModels(Rml::Context& /*context*/) {}
    /// <summary>The document read, before its first layout: the screen finds its elements and listens to them.</summary>
    virtual void OnLoaded(Rml::ElementDocument& /*document*/) {}
    /// <summary>
    /// Port-only: the text box with the keys (its id; empty with none), its words and what's selected in them, which a
    /// screen changing style carries to the other's box.
    /// </summary>
    struct MCTyping
    {
        std::string Id;
        std::string Words;
        int From = 0;
        int To = 0;
    };

    MCTyping Typing() const;
    /// <summary>
    /// Port-only: the box to type on in: <paramref name="typing"/>'s, or, the keys in none (the small button's click takes
    /// them), chat box <paramref name="say"/> when it has <paramref name="words"/> not sent, at their end.
    /// </summary>
    static MCTyping TypingOr(MCTyping typing, const std::string& say, const std::string& words);
    /// <summary>Port-only: box <paramref name="id"/>, if it shows, given the keys with the selection (or the caret at the end) of <paramref name="typing"/>.</summary>
    void TakeTyping(const std::string& id, const MCTyping& typing) const;
    /// <summary>
    /// Port-only (Redux HD): what gives box <paramref name="id"/> the keys back, the caret at its words' end, while the
    /// screen is there: the answer of a dialog about what was typed in it.
    /// </summary>
    std::function<void()> TypeAgainIn(std::string id) const;
    /// <summary>
    /// Port-only: the screen about to change style (<see cref="Restyle"/>), its document still there: what only the
    /// document or its skin holds kept (a line typed), and its models let go, as <see cref="OnDestroy"/> does.
    /// </summary>
    virtual void OnStyleLeft() {}
    /// <summary>
    /// Port-only: the other style's document read, not shown yet: its models filled, what was kept put back. Again with
    /// <paramref name="shown"/> once it shows (the keys' focus).
    /// </summary>
    virtual void OnStyleTaken(bool /*shown*/) {}
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): the pictures the screen's model puts in later, not in its document yet
    /// (a list's rows for another of its choices: PURCHASING's other kinds), read ahead with those it hides
    /// (<see cref="ReadPictures"/>); none here.
    /// </summary>
    virtual std::vector<std::string> LaterPictures() const { return {}; }
    /// <summary>The screen about to show (its models brought up to date first); nothing here.</summary>
    virtual void OnShow() {}
    /// <summary>The screen just hidden (what it listens to while shown let go); nothing here.</summary>
    virtual void OnHide() {}
    /// <summary>
    /// The element the focus goes to as the screen shows: the one marked <c>data-first</c> (the look's convention);
    /// none: the document's own.
    /// </summary>
    virtual MCOptionalRef<Rml::Element> FirstFocus(Rml::ElementDocument& document);
    /// <summary>
    /// Port-only (6 Dec): the list the control <paramref name="id"/> chooses made again: the keys' focus kept on the
    /// control when it has it (its arrows, Left and Right on it); else (Q and E, keys on the list, whose rows are made
    /// again) on <see cref="FirstFocus"/>, the new list's picked row.
    /// </summary>
    void FocusListAfter(const std::string& id);

    /// <summary>
    /// Calls <paramref name="act"/> when the element <paramref name="id"/> is clicked (or pressed by Enter); false
    /// without one. Taken off the element before the document closes.
    /// </summary>
    bool OnClick(const std::string& id, std::function<void()> act);
    /// <summary>Calls <paramref name="act"/> with the element <paramref name="id"/>'s change event's value.</summary>
    bool OnChange(const std::string& id, std::function<void(int value)> act);
    /// <summary>
    /// Port-only (stage 8): the document's keys go to <see cref="OnKey"/> before RmlUi's own presses (Enter and Space
    /// click what has the focus), a key it takes going no further (DEPLOY's cards, the video's Space); call it from
    /// <see cref="OnLoaded"/>.
    /// </summary>
    void TakeKeysFirst();
    /// <summary>
    /// Port-only (SPEC-menus.md's stage 4): calls <paramref name="act"/> with the text box <paramref name="id"/>'s text
    /// at each change, and whether ENTER made it (a chat line sent).
    /// </summary>
    bool OnText(const std::string& id, std::function<void(const std::string& text, bool enter)> act);
    /// <summary>
    /// Port-only (the WIP 14 review): a chat's box <paramref name="id"/> (one marked <c>data-line</c>): its line said by
    /// <paramref name="say"/> when Enter sends it, the box emptied after (the room's chat, MCO's room's), unless it says
    /// the line stays (false: it can't be said yet).
    /// </summary>
    bool OnChatLine(const std::string& id, std::function<bool(const std::string& line)> say);
    /// <summary>
    /// Port-only (the WIP 15 review): a chat's box <paramref name="box"/> emptied of a line typed and not sent (its room
    /// left); an empty one left as it is (a change of its value starts its caret's blink again).
    /// </summary>
    static void EmptyChatBox(Rml::Element& box);
    /// <summary>
    /// Port-only (SPEC-menus.md's stage 4): a change of any control inside element <paramref name="id"/> (rows put in
    /// it again as the screen goes): <paramref name="act"/> with the control and its new choice.
    /// </summary>
    bool OnChangeIn(const std::string& id, std::function<void(const Rml::Element& control, int value)> act);
    /// <summary>
    /// Calls <paramref name="act"/> with each <paramref name="event"/> on the element <paramref name="id"/> or under it
    /// (a list's clicks, a box's right-click); false without one. Taken off the element before the document closes.
    /// </summary>
    bool Listen(const std::string& id, Rml::EventId event, std::function<void(Rml::Event&)> act);

private:
    friend class MCRmlLayer;

    /// <summary>Set by the layer as it makes the screen.</summary>
    void Attach(MCRmlLayer& layer) { _Layer = layer; }
    /// <summary>Hidden with the keys' focus still in it: the focus given to the screen now on top.</summary>
    void FocusBelow();
    /// <summary>The screen's steps (<see cref="Prepare"/>).</summary>
    void ReadStyle();
    void Read();
    void LayOut();
    void Record();
    /// <summary>The document can't be read (the log says why).</summary>
    void Unreadable();
    /// <summary>The document closed, its listeners taken off first.</summary>
    void CloseDocument();
    /// <summary>The document put on the context, modal or not, over those shown.</summary>
    void ShowDocument();

    std::string _Path;
    /// <summary>The document's text, read with its style sheets for its read (empty once read).</summary>
    std::string _Text;
    std::string _Error;
    /// <summary>The layer, which outlives its screens (it destroys them first).</summary>
    MCOptionalRef<MCRmlLayer> _Layer;
    /// <summary>
    /// The document, RmlUi's (its context owns it; the screen closes it), watched: one RmlUi freed first (its
    /// shutdown) is none.
    /// </summary>
    Rml::ObserverPtr<Rml::Element> _Document;
    /// <summary>
    /// The screen's listeners on its elements (an Rml::EventListener each), and what they listen to, watched (an
    /// element RmlUi replaces takes its listeners with it); shared, so an action running when the screen is destroyed
    /// lives until it returns.
    /// </summary>
    class MCAction;
    struct MCListening
    {
        Rml::ObserverPtr<Rml::Element> Element;
        int Event = 0;
        std::shared_ptr<MCAction> Action;
    };

    std::vector<MCListening> _Listening;
    /// <summary>
    /// Port-only (SPEC-menus.md: a screen fades in once its first frame is whole, every picture in): the pictures its
    /// document draws, read ahead as it's prepared, until it hides (its first frame took them).
    /// </summary>
    std::vector<std::shared_ptr<MCRmlArt::MCPicturesAhead>> _Pictures;
    /// <summary>Port-only: those it hides as it's prepared (its other tabs), read ahead too, until it hides.</summary>
    std::vector<std::shared_ptr<MCRmlArt::MCPicturesAhead>> _Hidden;
    /// <summary>Port-only: how far each style's lists were scrolled as it was left: by its document, each by its id.</summary>
    std::map<std::string, std::map<std::string, float>> _Scrolled;
    bool _Recorded = false;
    bool _Shown = false;
    bool _Destroyed = false;
};
