#pragma once

#include "window/MainWindow.h"

#include <deque>

// Port-only (Redux HD): a script that uses the editor's window as a map maker does, by the pointer and the keys, and looks
// at what it shows: for the tests, and for pictures of the window without anything on the screen. A line of it is a step:
//
//     menu Edit > Undo               chooses an item of the menus
//     key Cmd+Shift+S                presses a key: Cmd (Control but on the Mac), Shift and Alt with it, or none
//     type some text                 types into the field that has the keys
//     hold Shift|Cmd|none            holds a key for the clicks and keys after it, or lets it go
//     click PLACE [right|double]     clicks there
//     move PLACE                     moves the pointer there
//     drag PLACE to PLACE            presses at the first, lets go at the second
//     press PLACE                    presses there, and holds for the moves after it
//     release PLACE                  lets go there
//     choose #ID TEXT                chooses the line TEXT of a drop-down list
//     wheel PLACE NUMBER             turns the wheel there, up for more than 0
//     pinch PLACE NUMBER[,NUMBER...]  moves two fingers on a trackpad there, that many times as far apart, then as many
//                                    times that for each number more
//     answer yes|no|cancel|ok        the answer to the message that comes next: one without stops the script
//     file FILE                      the file chosen in the system's box that comes next, "none" to cancel it
//     start                          asks what the editor asks as it starts, which a script's window doesn't
//     later SECONDS                  has what the window does in its own time come that much sooner
//     copy FILE to FILE              writes a file of the game's folder as another program would
//     expect title|status|message TEXT          what the window's title, its status bar and the last message have in them
//     expect pointer system|map                 whose pointer shows: the system's, or the tool's on the map
//     expect menu on|off|checked PATH           what an item of the menus shows
//     expect text #ID TEXT                      what an element has in it
//     expect value #ID TEXT                     what a field has in it
//     expect class #ID NAME                     a style class of an element, as "on"
//     expect whole #ID                          that an element's text isn't cut
//     expect seen PLACE                         that all of an element is in view: in the window, and in its list
//     expect tile CLASS TEXT                     the names of Map Features' pictures wholly in view that have a style class,
//                                               as "marked" or "on"; no text for none
//     expect file|no-file FILE                  whether the game's folder has a file
//     menus                          writes the system's menu bar out
//     wait tactical                  goes on once the tactical map is Redux HD's of the map as it is
//     wait gone #ID                  goes on once the box in front hasn't an element, as one that ends in its own time
//     wait seen PLACE                goes on once all of an element is in view, as a list the wheel turns takes a while to
//     picture FILE.png               writes the window as it shows
//
// A PLACE is "cell COL,ROW" of the map, "piece NAME" of Map Features, "line #ID TEXT" of a list, "X,Y" in points, "#ID" of
// the window's documents or a button's words in quotes.
// What starts with # and a space, and an empty line, is skipped.

class WindowScript
{
public:
    static std::expected<std::unique_ptr<WindowScript>, std::string> read(const std::filesystem::path& file,
                                                                          std::ostream& out);
    /// <summary>A script of <paramref name="text"/>.</summary>
    WindowScript(const std::string& text, std::ostream& out);

    /// <summary>Does the next step in <paramref name="window"/>, and stops the window after the last.</summary>
    void step(MainWindow& window);
    /// <summary>The answer to a message of the window.</summary>
    int answer(const EditorMessage& message);
    /// <summary>The file chosen in the system's box to save one.</summary>
    std::optional<std::filesystem::path> chooseFile(const SaveAsked& asked);
    /// <summary>What went wrong, with the line it did in.</summary>
    const std::optional<std::string>& failure() const { return _failure; }

private:
    using Done = std::expected<void, std::string>;

    struct Step
    {
        size_t line = 0;
        std::string verb;
        std::string rest;
    };

    Done run(MainWindow& window, const Step& step);
    Done click(MainWindow& window, std::string rest);
    Done choose(MainWindow& window, std::string rest);
    Done drag(MainWindow& window, const std::string& rest);
    Done wheel(MainWindow& window, const std::string& rest);
    /// <summary>What a turn of the wheel, or a pinch, is given as: a place and how far.</summary>
    static std::expected<std::pair<SDL_FPoint, float>, std::string> placeAndTurn(MainWindow& window,
                                                                                 const std::string& rest);
    static Done pinch(MainWindow& window, const std::string& rest);
    static Done copy(const std::string& rest);
    Done expect(MainWindow& window, const std::string& rest);
    Done wait(MainWindow& window, const std::string& rest);
    void fail(size_t line, const std::string& what);
    /// <summary>The line of the step being done; 0 before the first, when the editor may ask already.</summary>
    size_t stepLine() const;

    std::ostream& _out;
    std::vector<Step> _steps;
    size_t _next = 0;
    std::deque<int> _answers;
    std::deque<std::string> _files;
    std::string _lastMessage;
    /// <summary>When a step that waits gives up, in milliseconds; none when none waits.</summary>
    std::optional<uint64_t> _waitEnds;
    std::optional<std::string> _failure;
};
