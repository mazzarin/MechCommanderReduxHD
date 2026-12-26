#pragma once

#include "window/MainWindow.h"

#include <deque>

// Port-only (Redux HD): a script that uses the editor's window as a map maker does, by the pointer and the keys, and looks
// at what it shows: for the tests, and for pictures of the window without anything on the screen. A line of it is a step:
//
//     menu Edit > Undo               chooses an item of the menus
//     key Cmd+Shift+S                presses a key: Cmd (Control but on the Mac), Shift and Alt with it, or none
//     type some text                 types into the field that has the keys
//     click PLACE [right|double]     clicks there
//     move PLACE                     moves the pointer there
//     drag PLACE to PLACE            presses at the first, lets go at the second
//     choose #ID TEXT                chooses the line TEXT of a drop-down list
//     wheel PLACE NUMBER             turns the wheel there, up for more than 0
//     answer yes|no|cancel|ok        the answer to the message that comes next: one without stops the script
//     expect title|status|message TEXT          what the window's title, its status bar and the last message have in them
//     expect menu on|off|checked PATH           what an item of the menus shows
//     expect text #ID TEXT                      what an element has in it
//     expect value #ID TEXT                     what a field has in it
//     expect class #ID NAME                     a style class of an element, as "on"
//     menus                          writes the system's menu bar out
//     picture FILE.png               writes the window as it shows
//
// A PLACE is "cell COL,ROW" of the map, "piece NAME" of Map Features, "X,Y" in points, "#ID" of the window's documents or a
// button's words in quotes.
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
    Done expect(MainWindow& window, const std::string& rest);
    void fail(size_t line, const std::string& what);

    std::ostream& _out;
    std::vector<Step> _steps;
    size_t _next = 0;
    std::deque<int> _answers;
    std::string _lastMessage;
    std::optional<std::string> _failure;
};
