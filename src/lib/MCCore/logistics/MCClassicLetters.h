#pragma once

// Port-only (CLASSIC; co-op's TRADE, the workspace's SPEC-coop.md): words in place of those 1998 drew into its pictures (a
// bar's button's, a metal button's, a heading's) where it had none, a player's name among them: set in the menus' face,
// narrowed and leaning as 1998's letters did, at the window's own size (as the results' tabs are).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class MCRmlModel;

namespace MCClassicLetters
{
    /// <summary>A line as its document draws it (<c>class="lettered"</c>): its words, and its place, ink and shape.</summary>
    struct MCWords
    {
        std::string Text;
        std::string Style;

        bool operator==(const MCWords&) const = default;
    };

    /// <summary>
    /// How a kind of picture's words are lettered: the face's weight, its capitals' height in 1998 pixels, its letters'
    /// width against the face's own, and how far they lean right (a share of their height).
    /// </summary>
    struct MCFace
    {
        int Weight = 0;
        double Capitals = 0.0;
        double Width = 1.0;
        double Lean = 0.0;
    };

    enum class MCAlign : uint8_t
    {
        Left,
        Middle,
    };

    /// <summary>Where a line is on the stage: its capitals' top, and the room it has across.</summary>
    struct MCRoom
    {
        double Left = 0.0;
        double Top = 0.0;
        double Width = 0.0;
        MCAlign Align = MCAlign::Left;
    };

    /// <summary>How wide <paramref name="utf8"/> is in the menus' face <paramref name="size"/> window pixels tall.</summary>
    int WidthOf(const std::string& utf8, int size, int weight);

    /// <summary><paramref name="utf8"/> without the last letters that reach past <paramref name="width"/> window pixels.</summary>
    void CutTo(std::string& utf8, double width, int size, int weight);

    /// <summary>
    /// <paramref name="utf8"/> lettered as <paramref name="face"/> in <paramref name="room"/>, <paramref name="ink"/>
    /// ("#rrggbb"): narrowed where it's wider than its room, then cut. <paramref name="pixels"/>: the window's pixels a
    /// 1998 pixel is drawn at there.
    /// </summary>
    MCWords Letter(std::string_view utf8, const MCFace& face, const MCRoom& room, std::string_view ink, double pixels);

    /// <summary>The list <paramref name="words"/> put in <paramref name="model"/> as <paramref name="name"/>.</summary>
    void Bind(MCRmlModel& model, const std::string& name, std::vector<MCWords>& words);
}
