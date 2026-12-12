#pragma once

#include "lib/MCOptionalRef.h"

#include <optional>

class MCGuiFont;
class MCGuiPort;

/// <summary>
/// The logistics text formatter: lays out a string with embedded <c>%</c> codes into a port, wrapping words at the
/// port's width. Codes: <c>%%</c> a percent sign, <c>%n</c> new line, <c>%c</c> centre the rest of the line,
/// <c>%tNN</c> move right NN pixels, <c>%fcN</c> font colour N, <c>%fs</c>/<c>%fm</c>/<c>%fl</c> small/medium/large
/// font (from the <c>Fonts</c> table).
/// </summary>
/// <remarks>
/// Original source: <c>logistics\smuti.cpp</c> (<c>SMUTI</c>). The GUI system keeps one
/// (<c>MCGuiSystem::TextFormatter</c>), which the inventory blocks and the chat windows use. With no port,
/// <see cref="Process"/> only measures.
/// </remarks>
class MCSmuti
{
public:
    /// <summary>
    /// Port-only (CLASSIC's words; SPEC-menus.md's INTERFACE STYLE): a piece of text as <see cref="Process"/> wrote it,
    /// at (<see cref="X"/>, <see cref="Y"/>) in the port, its glyph cells' top left, in <see cref="Font"/>.
    /// </summary>
    struct MCRun
    {
        int32_t X = 0;
        int32_t Y = 0;
        std::shared_ptr<MCGuiFont> Font;
        std::string Text;
    };

    /// <summary>
    /// The characters a <c>%c</c> line takes at most; the one after them is drawn behind the line (a game rule: the
    /// layout the texts were written for).
    /// </summary>
    static constexpr int32_t MaxCenteredLength = 80;

    /// <summary>Reads the text file <paramref name="fileName"/> and formats it into <paramref name="port"/>.</summary>
    /// <returns>The height used, as <see cref="Process"/>.</returns>
    int32_t ProcessFile(std::string_view fileName, MCOptionalRef<MCGuiPort> port, int32_t width);

    /// <summary>The text of the file <paramref name="fileName"/> as <see cref="ProcessFile"/> formats it.</summary>
    static std::string ReadFile(std::string_view fileName);

    /// <summary>
    /// Formats <paramref name="text"/> (up to a NUL) into <paramref name="port"/> starting at line
    /// <paramref name="startY"/>; <paramref name="width"/> is the wrap width (0 with a port: the port's width).
    /// </summary>
    /// <returns>The y just below the last line written.</returns>
    int32_t Process(std::string_view text, MCOptionalRef<MCGuiPort> port, int32_t width, int32_t startY);

    /// <summary>
    /// Before <paramref name="nextChar"/> is added: when it would pass the wrap width, writes the line buffer up to
    /// its last space and carries the rest to the next line.
    /// </summary>
    void CheckWrap(uint8_t nextChar);

    /// <summary>The current font.</summary>
    std::shared_ptr<MCGuiFont> Font;
    /// <summary>The port written into during <see cref="Process"/>; absent while only measuring.</summary>
    MCOptionalRef<MCGuiPort> Port;
    /// <summary>
    /// Port-only (CLASSIC's words): where <see cref="Process"/> puts what it writes, as it would into a port (laid out as
    /// with one: a colour change writes the line out), for RmlUi to draw; absent for none. Set it and the width before
    /// a Process with no port, and take it away after.
    /// </summary>
    MCOptionalRef<std::vector<MCRun>> Runs;
    /// <summary>
    /// Port-only (CLASSIC's BRIEFING on a window wider than 1998's): whether an item's lines, which the texts break by
    /// hand at 1998's width (<c>%n%t9</c> under a "*", "- ", "1-" or "1.)"), join into one that wraps at
    /// <see cref="Width"/>, its further lines as far in as the tab put them. Every other line stays as written. The
    /// caller sets it around its calls.
    /// </summary>
    bool JoinsItems = false;
    /// <summary>The wrap width in pixels.</summary>
    int32_t Width = 0;
    /// <summary>The pixel width of the pending line buffer.</summary>
    int32_t CurX = 0;
    /// <summary>The y of the current line.</summary>
    int32_t CurY = 0;
    /// <summary>The x where the pending line buffer will be written.</summary>
    int32_t LineStartX = 0;
    /// <summary>The font size: 0 small, 1 medium, 2 large (the column of <c>Fonts</c>).</summary>
    int32_t FontSize = 0;
    /// <summary>The font colour (the row of <c>Fonts</c>); starts at 3.</summary>
    int32_t FontColor = 0;
    /// <summary>
    /// The text of the current line not yet written, as the original's character buffer held it: the line ends at the
    /// first NUL, and what lies behind it is left from earlier lines (a colour change writes the line out but leaves
    /// it in the buffer until the next character). It grows as needed (the original's held 256).
    /// </summary>
    std::string LineBuffer;
    /// <summary>The number of characters of <see cref="LineBuffer"/> in the current line.</summary>
    int32_t LineLength = 0;
    /// <summary>Set while a <c>%c</c> centred line was written directly (the buffer must not be flushed).</summary>
    bool Centered = false;

    /// <summary>A point on the screen.</summary>
    struct MCScreenPoint
    {
        int32_t X = 0;
        int32_t Y = 0;
    };

    /// <summary>
    /// Port-only (Redux HD): where the port's top left shows on the screen while CLASSIC's battle sets 1998's words in
    /// the menus' letters (MCClassicWords, the chat's lines): <see cref="Process"/> hands its letters there and writes
    /// none into the port. None: it writes them. The caller sets it around its calls.
    /// </summary>
    std::optional<MCScreenPoint> TakeAt;

private:
    /// <summary>
    /// How far into <paramref name="rest"/>, the text behind a line's end, the item's next words are where they join
    /// the line before (<see cref="JoinsItems"/>), their tab kept as <see cref="Hang"/>; none: a line of its own.
    /// </summary>
    std::optional<size_t> JoinedAt(std::string_view rest);
    /// <summary>How far in the lines an item's text wraps onto start (<see cref="JoinsItems"/>); 0 for other text.</summary>
    int32_t Hang = 0;
    /// <summary>
    /// Whether <paramref name="text"/>, at (<paramref name="x"/>, <see cref="CurY"/>) in the port, was handed to
    /// CLASSIC's words (<see cref="TakeAt"/>); a piece further along the line handed last runs on from it.
    /// </summary>
    bool Taken(int32_t x, std::string_view text);
    /// <summary>The line a piece was last handed on in this <see cref="Process"/>; none yet.</summary>
    std::optional<int32_t> TakenY;
    /// <summary>The buffer's character <paramref name="index"/> (0 past its end).</summary>
    char At(int32_t index) const;
    /// <summary>Sets the buffer's character <paramref name="index"/>, growing it as needed.</summary>
    void Put(int32_t index, char c);
    /// <summary>The line in the buffer: its characters up to the first NUL.</summary>
    std::string_view Line() const;
    /// <summary>Writes <see cref="Line"/> at (<paramref name="xPos"/>, <see cref="CurY"/>) when there is a port.</summary>
    void WriteLine(int32_t xPos);
    /// <summary>Whether what is laid out is written: into a port, or as <see cref="Runs"/>.</summary>
    bool Writes() const;
    /// <summary>Writes <paramref name="text"/> at (<paramref name="x"/>, <paramref name="y"/>) in the font, into the port (unless the battle's words take it: <see cref="Taken"/>) and the runs, where there are.</summary>
    void Write(int32_t x, int32_t y, std::string_view text);
};
