#pragma once

#include "ui/MCRmlScreen.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class MCGuiFont;

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md, CLASSIC's first step): CLASSIC's words in the menus' letters, always on in CLASSIC
/// (you, 7 Dec: "always on"; upstream's CLASSIC too). 1998's interface draws its pictures as it did; each word it would
/// write in its bitmap letters (a callsign, a support's count, the status line, the map's timer, an objective's number,
/// a page's lines, the chat's lines and its typed line) is handed here instead (<see cref="Take"/>) with its place on the screen, and this screen
/// sets it there in Saira at the floor (Data, 9 units; a callsign Fine, unspaced), in 1998's colour, on 1998's ground.
/// Nothing moves. It lives on the battle's own layer (MCRmlMenus::Deck) at the mission's unit, a game pixel, and takes
/// no events: the battle's are the game's. Its elements are its own, a clip and its word for each word, made as more are
/// needed and set only where a word changed (the words change every frame a marker blinks: a bound list would build its
/// rows again).
/// </summary>
class MCClassicWords : public MCRmlScreen
{
public:
    /// <summary>How a word is set: its size and its nudge onto 1998's line.</summary>
    enum class MCLook : uint8_t
    {
        /// <summary>Data, 9 units: a label, a page's line, the status line, the chat.</summary>
        Data,
        /// <summary>A card's callsign or vehicle's name: Fine over the battle, unspaced, so FIRESTORM fits whole.</summary>
        Callsign,
        /// <summary>A support's count, centred in 1998's box beside its glyph.</summary>
        Count,
        /// <summary>An objective's number on the map, a heading's size, centred over its dot as 1998's was.</summary>
        Number,
    };

    /// <summary>A word as the screen sets it, in game pixels: its clip's box on the screen, and its own in that box.</summary>
    struct MCWord
    {
        std::string Cls;
        /// <summary>Its letters as RML: the text, and a run 1998 wrote on in another colour a span of its own.</summary>
        std::string Text;
        /// <summary>A palette colour (<c>#rrggbb</c>), or none: its class's.</summary>
        std::string Colour;
        /// <summary>1998's letters' family (<c>mc-white10</c>, MCRmlGameFonts), or none: Saira.</summary>
        std::string Family;
        int X = 0;
        int Y = 0;
        int W = 0;
        int ClipX = 0;
        int ClipY = 0;
        int ClipW = 0;
        int ClipH = 0;

        bool operator==(const MCWord&) const = default;
    };

    /// <summary>
    /// While one lives, the words taken show only inside screen box (<paramref name="x"/>, <paramref name="y"/>),
    /// <paramref name="width"/> by <paramref name="height"/>: a scrolled page's lines, cut at its edges as 1998's were.
    /// </summary>
    class MCClip
    {
    public:
        MCClip(int32_t x, int32_t y, int32_t width, int32_t height);
        ~MCClip();
        MCClip(const MCClip&) = delete;
        MCClip& operator=(const MCClip&) = delete;
    };

    /// <summary>
    /// Port-only (Redux HD; the user's, 9 Dec): while one lives, the words taken are drawn in 1998's letters
    /// (MCRmlGameFonts' families, sharp with HD art on) at 1998's places, not Saira's: the battle's chat, as the
    /// briefing's.
    /// </summary>
    class MCOldLetters
    {
    public:
        MCOldLetters();
        ~MCOldLetters();
        MCOldLetters(const MCOldLetters&) = delete;
        MCOldLetters& operator=(const MCOldLetters&) = delete;
    };

    MCClassicWords();
    ~MCClassicWords() override;

    /// <summary>Whether 1998's words are handed here now: the screen is up (CLASSIC's battle, the menus running).</summary>
    static bool Catching();
    /// <summary>
    /// <paramref name="text"/>, which 1998 writes in <paramref name="font"/>, the top left of its letters at screen point
    /// (<paramref name="x"/>, <paramref name="y"/>), set here; whether it was taken (the caller then writes nothing).
    /// </summary>
    static bool Take(const MCGuiFont& font, std::string_view text, int32_t x, int32_t y, MCLook look = MCLook::Data);
    /// <summary>The same for letters 1998 draws in the palette's colour <paramref name="color"/>.</summary>
    static bool Take(uint8_t color, std::string_view text, int32_t x, int32_t y, MCLook look = MCLook::Data);
    /// <summary>
    /// A scrolled page's line <paramref name="text"/>, which 1998 writes in <paramref name="font"/> from screen point
    /// (<paramref name="x"/>, <paramref name="y"/>), set here: the range icons a small font draws for its <c>{</c>,
    /// <c>|</c>, <c>}</c> and 0x1d to 0x1f (the PAYLOAD list's inner sphere and clan weapons) as 1998's shapes in their
    /// own colours, and its words in the palette colour of the font's letters, each where 1998's letters put it (a
    /// line's indent is 1998's); whether it was taken.
    /// </summary>
    static bool TakeLine(const MCGuiFont& font, std::string_view text, int32_t x, int32_t y);
    /// <summary>
    /// <paramref name="text"/> centred across the screen's columns <paramref name="left"/> to <paramref name="left"/> +
    /// <paramref name="width"/> (1998 centred it by its bitmap letters' width), its top at <paramref name="y"/>.
    /// </summary>
    static bool TakeCentred(const MCGuiFont& font, std::string_view text, int32_t left, int32_t width, int32_t y);
    /// <summary>The same for letters 1998 draws in the palette's colour <paramref name="color"/>.</summary>
    static bool TakeCentred(uint8_t color, std::string_view text, int32_t left, int32_t width, int32_t y);
    /// <summary>
    /// <paramref name="text"/>, which 1998 writes in <paramref name="font"/> right after the word taken last (a chat
    /// line's text after its sender's name), set running on from it, as Saira's letters end rather than 1998's; whether
    /// it was taken (none taken yet: not).
    /// </summary>
    static bool TakeAfter(const MCGuiFont& font, std::string_view text);
    /// <summary>
    /// The typed line's caret, which 1998 draws as a line: <paramref name="height"/> high from screen point
    /// (<paramref name="x"/>, <paramref name="y"/>), placed there whether or not anything is typed; whether it was
    /// taken.
    /// </summary>
    static bool TakeCaret(int32_t x, int32_t y, int32_t height);

    /// <summary>
    /// The palette's colour <paramref name="color"/> as the display shows it now (its brightness's steps in), as
    /// <c>#rrggbb</c>: a word or a part 1998 draws in it, drawn by the menus.
    /// </summary>
    static std::string PaletteColour(uint8_t color);

    /// <summary>
    /// Tests only: 1998's bitmap letters while set (the screen isn't made), so the screens recorded before this step
    /// keep their hashes, the 8-bit screen holding its words.
    /// </summary>
    static void SetBitmapLetters(bool bitmap);
    static bool BitmapLetters();

    void OnDestroy() override;

protected:
    void OnShow() override;
    void OnHide() override;
    /// <summary>The words the game's draw handed here this frame, set before the layer lays out.</summary>
    void BeforeLayout() override;

private:
    /// <summary>The words set now, the document's clips' in order (those after them hidden).</summary>
    std::vector<MCWord> _Words;
    /// <summary>The layer's unit the words were set at (none yet: 0).</summary>
    float _Unit = 0.0f;
};
