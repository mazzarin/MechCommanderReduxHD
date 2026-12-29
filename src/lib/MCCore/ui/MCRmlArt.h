#pragma once

#include "ui/MCRmlRecorder.h"

#include <array>
#include <cstdint>

class MCLogPart;
class MCRmlFiles;

namespace Rml
{
    class Element;
}

/// <summary>
/// Port-only (SPEC-menus.md, "The 1998 art"): the pictures a menu's documents name, by their name in the game's art:
/// <c>art:&lt;name&gt;</c> is the TGA <c>&lt;name&gt;.tga</c> under the game's <c>ArtPath</c> (<c>/</c> between folders,
/// as <c>art:logart/LSBBK01</c>), read as the logistics screens read theirs (MCLogPort) and coloured by its own colour
/// map; its key colour (magenta, where the screens' keyed copies draw nothing) transparent. With HD art, the pack's HD
/// copy (found by the 1998 picture's pixels, as the menus' HD art is) is drawn in its place, its key pixels left out as
/// the 1998 picture's are, while RmlUi is told the 1998 size: a style sheet names a picture's parts in 1998 pixels, and
/// the HD picture draws the same parts.
/// <para>Any other source is the new art in the app's own <c>ui</c> folder (SPEC-menus.md, "The art": the stone, the
/// paintings' sides): a PNG at the 1998 size (<c>art/stone.png</c>), and with HD art on its HD copy in the folder's
/// <c>hd</c> folder (<c>art/hd/stone.png</c>) when there is one, reported at the 1998 file's size.</para>
/// </summary>
namespace MCRmlArt
{
    /// <summary>The scheme a picture's source starts with.</summary>
    inline constexpr std::string_view Scheme = "art:";
    /// <summary>
    /// Port-only (stage 5): a campaign mission's briefing map, <c>map:&lt;scenario&gt;</c> (<c>map:mis0203</c>): the
    /// <c>.log.tga</c> its mission file's MapFile names (MCLogistics::BriefingMapFile), read and coloured as
    /// <c>art:</c>'s pictures are, with the pack's HD copy (found by its pixels, as the briefing finds it) on HD.
    /// </summary>
    inline constexpr std::string_view MapScheme = "map:";
    /// <summary>
    /// Port-only (CLASSIC's results): a picture of the game's art file (<c>art.pak</c>, the battle's cards'), by its
    /// packet, <c>packet:10</c>, in its own colours, its last palette entry clear.
    /// </summary>
    inline constexpr std::string_view PacketScheme = "packet:";

    /// <summary>
    /// Port-only (SPEC-campaigns.md, CAMPAIGNS' pages): the <c>map:</c> source of mission <paramref name="scenario"/>'s
    /// briefing map in package <paramref name="package"/>'s data (none: the release's own): <c>map:mis0101</c> for the
    /// data in play, else <c>map:mis0101@dh42</c> (<c>map:mis0101@</c> the release's), read without playing it
    /// (MCFanCampaign::MCReader). Port-only (the Astra review's a4-9): <paramref name="map"/>, given, the map its
    /// mission file names as a read of the caller's found it (the saves' look's, SOLO MISSIONS' look's): kept, so its
    /// picture reads that file no more.
    /// </summary>
    std::string MapSource(std::string_view scenario, const std::optional<std::string>& package,
                          std::string_view map = {});

    /// <summary>For the tests: the mission files read for their maps (a <c>map:</c> picture's first ask, its map not given).</summary>
    uint64_t MapReadsForTests();
    /// <summary>
    /// Port-only (SPEC-campaigns.md, CAMPAIGNS' pages): the picture the release ships for a fan campaign whose package
    /// isn't got, <c>campaign:&lt;id&gt;.&lt;slot&gt;</c> (<c>campaign:dh42.original</c>): MCFanCampaign::PicturePath's
    /// file, read from the release's own data whatever is in play (MCFanCampaign::MCReader) and drawn as <c>map:</c>'s,
    /// with the pack's HD copy (found by its pixels) on HD.
    /// </summary>
    inline constexpr std::string_view CampaignScheme = "campaign:";

    /// <summary>
    /// The <c>campaign:</c> source of package <paramref name="id"/>'s campaign in slot <paramref name="slot"/> when the
    /// release ships its picture; empty when it doesn't (a release before them) or can't name one.
    /// </summary>
    std::string CampaignPicture(std::string_view id, std::string_view slot);

    /// <summary>
    /// Port-only (CLASSIC's wide pages, the user's, 13 Dec): the piece drawn across a wide stage's extra width in a band
    /// of a page's picture (MCPainter::PicturePieced), chosen once the page's picture is read, by its pixels:
    /// <c>wide:&lt;top&gt;|&lt;width&gt;|&lt;height&gt;|&lt;retail hash&gt;|&lt;its HD copy's&gt;|&lt;the earlier one's&gt;|&lt;app piece&gt;|&lt;page&gt;</c>
    /// (<see cref="WideSource"/>).
    /// The pack's piece for the page and band (MCHdArt::PieceHash: a fan campaign's own, in the shared HD) when one has it;
    /// else, when the page is retail's, the app's piece cut from the page as it's drawn (<see cref="MCRetailPage"/>): from
    /// today's HD copy, from releases 4 to 7's pack's (its pieces in <c>art/hd7</c>), or from 1998's pixels where it's
    /// drawn without HD (the user's, 17 Dec: the slices repeated there "looks awful"); else, when another page is drawn
    /// without HD, the app's piece of that page's own pixels (<see cref="OwnPiecePath"/>); else, and where the app has no
    /// such piece, nothing (clear), so that the page's own slices drawn under it show: never 1998's grey on a fan campaign's
    /// page, nor one pack's metal beside another's (a player's screen, 16 Dec: the strips stopped short of their column's
    /// end).
    /// </summary>
    inline constexpr std::string_view WideScheme = "wide:";
    /// <summary>What stands between a <c>wide:</c> source's parts.</summary>
    inline constexpr char WideMark = '|';

    /// <summary>Port-only: a retail page's picture, as the app's pieces of it are cut from it.</summary>
    struct MCRetailPage
    {
        /// <summary>Its 1998 pixels' hash (MCHdArt::PictureHash); 0: no page's.</summary>
        uint64_t Pixels = 0;
        /// <summary>The hash of its HD copy's colours in the pack the pieces are cut from (<see cref="HdCopyHash"/>).</summary>
        uint64_t HdCopy = 0;
        /// <summary>The hash of its HD copy's colours in releases 4 to 7's pack, which the earlier pieces are cut from.</summary>
        uint64_t EarlierHdCopy = 0;

        bool operator==(const MCRetailPage&) const = default;
    };

    /// <summary>
    /// Port-only: the hash of the colours (as the pack holds them) of the HD copy the pack in use has of a picture of
    /// <paramref name="width"/> x <paramref name="height"/> <paramref name="pixels"/>; none without one. The game's
    /// thread's; read here unless read ahead.
    /// </summary>
    std::optional<uint64_t> HdCopyHash(std::span<const uint8_t> pixels, int32_t width, int32_t height);

    /// <summary>A <c>wide:</c> picture's parts (<see cref="WideScheme"/>).</summary>
    struct MCWide
    {
        /// <summary>
        /// The piece's key in the page: its band's top row in the page's picture (a negative key for a piece of no band:
        /// the bar's strip and RP, MCClassicTokens::BarStrip), and the piece's 1998 size.
        /// </summary>
        int32_t Top = 0;
        int32_t Width = 0;
        int32_t Height = 0;
        /// <summary>The retail page the app's piece is cut from.</summary>
        MCRetailPage Retail;
        /// <summary>The app's piece, as the menus' files name it (<c>art/wide_lsbbk00_14.png</c>).</summary>
        std::string AppPiece;
        /// <summary>The page's picture (<c>art:logart/lsbbk00</c>).</summary>
        std::string Page;
        /// <summary>Only over retail's page as today's pack has it: over any other page, and without HD art, clear.</summary>
        bool TodaysHdAlone = false;

        bool operator==(const MCWide&) const = default;
    };

    /// <summary>The <c>wide:</c> source of <paramref name="wide"/>.</summary>
    std::string WideSource(const MCWide& wide);
    /// <summary>The parts of <c>wide:</c> source <paramref name="source"/>; none when it isn't one.</summary>
    std::optional<MCWide> WideOf(std::string_view source);
    /// <summary>A zone of a 1998 picture, in its pixels.</summary>
    struct MCZone
    {
        int Left = 0;
        int Top = 0;
        int Width = 0;
        int Height = 0;
    };

    /// <summary>
    /// Port-only (CLASSIC's switch to MODERN, the user's, 13 Dec): the colour of the lettering in <paramref name="zone"/>
    /// of 1998 picture <paramref name="source"/> (<c>art:logart/lsbbk00</c>, as a campaign has it): the commonest colour
    /// of its pixels well darker than the zone's middle brightness, when it isn't grey (a fan campaign's RP); none for
    /// grey lettering (retail's) or a picture that can't be read. The game's thread.
    /// </summary>
    std::optional<SDL_Color> LetteringColour(std::string_view source, MCZone zone);
    /// <summary>
    /// Port-only (CLASSIC's results' tabs): the mean colour of <paramref name="zone"/> of 1998 picture
    /// <paramref name="source"/>, as a campaign has it; none for a picture that can't be read. The game's thread.
    /// </summary>
    std::optional<SDL_Color> MeanColour(std::string_view source, MCZone zone);
    /// <summary>
    /// Port-only (stage 8): a unit's outline as 1998's READY AREA tile draws it, each location coloured for its damage:
    /// <c>unit:mech/&lt;name index&gt;/&lt;states&gt;</c> or <c>unit:vehicle/...</c>, a state a location (0 to 3 its damage's
    /// fade, <c>-</c> unhurt, <c>x</c> none), from the logistics' icon shapes in the logistics' colours
    /// (<see cref="UnitSource"/> makes it).
    /// </summary>
    inline constexpr std::string_view UnitScheme = "unit:";
    /// <summary>The locations a <c>unit:</c> outline gives a state: a mech's eight, a vehicle's five.</summary>
    inline constexpr int32_t MechOutlineLocations = 8;
    inline constexpr int32_t VehicleOutlineLocations = 5;

    /// <summary>
    /// Port-only (Redux HD; SPEC-menus.md, MODERN's DATA): a unit's part diagram as 1998's DATA page draws it over its
    /// ground, <c>diagram:&lt;file&gt;/&lt;silhouette&gt;/&lt;scale&gt;</c> (<c>diagram:mechrep03/20/150</c>): every frame of
    /// the art's <c>&lt;file&gt;.shp</c>, made once off the game's thread for the screen's pixels (<c>&lt;scale&gt;</c> of
    /// them to a hundred MFD pixels), its outlines redrawn as the strokes 1998's page draws on a sharp screen
    /// (MCSharpLines), its silhouette (frame <c>&lt;silhouette&gt;</c>) filled, each white in its coverage, packed in one
    /// picture (<see cref="DiagramParts"/> says where). The page tints each part its colour as it draws it, so a hit
    /// draws nothing anew.
    /// </summary>
    inline constexpr std::string_view DiagramScheme = "diagram:";
    /// <summary>
    /// A part of a <c>diagram:</c> picture: its frame; its box in the picture, in pixels; its place in the diagram, in
    /// the screen's pixels from the ground's top left; the value its pixels have in the shapes (which 1998's page draws
    /// through the location's colour table).
    /// </summary>
    struct MCDiagramPart
    {
        int32_t Frame = 0;
        int32_t X = 0;
        int32_t Y = 0;
        int32_t Width = 0;
        int32_t Height = 0;
        int32_t Left = 0;
        int32_t Top = 0;
        uint8_t Ink = 0;

        bool operator==(const MCDiagramPart&) const = default;
    };

    /// <summary>
    /// The <c>diagram:</c> source of the part diagram file <paramref name="file"/> (MCTacticalMap::PartDiagramFile's),
    /// its silhouette frame <paramref name="silhouette"/>, for <paramref name="scale"/> screen pixels to a hundred MFD
    /// pixels.
    /// </summary>
    std::string DiagramSource(std::string_view file, int32_t silhouette, int32_t scale);
    /// <summary>The parts of <c>diagram:</c> picture <paramref name="source"/>, once it's made (none before).</summary>
    std::optional<std::vector<MCDiagramPart>> DiagramParts(std::string_view source);
    /// <summary>For the tests: how many <c>diagram:</c> pictures have been made.</summary>
    size_t DiagramsMade();

    /// <summary>The <c>unit:</c> source of <paramref name="part"/>'s outline as it stands.</summary>
    std::string UnitSource(const MCLogPart& part);
    /// <summary>The <c>unit:</c> source of a whole unit's outline (the store's): a mech's or a vehicle's, by name index.</summary>
    std::string WholeUnitSource(bool mech, int32_t nameIndex);
    /// <summary>
    /// Port-only (F149, F159): whether <paramref name="source"/> is a picture of one mission's planning, which the next
    /// one's hardly draws again: its map (<c>map:</c>, <c>terrain:</c>), or a unit in one state of its damage
    /// (<c>classic-diagram:</c>, <c>classic-shapes:</c>, a damaged <c>unit:</c>: a repair knob dragged makes one for each
    /// state it passes, about 2 MB each in HD).
    /// </summary>
    bool IsOneMissions(std::string_view source);
    /// <summary>
    /// The <c>unit:</c> source of a unit's outline by name index with each location's damage state as given (-1 unhurt,
    /// 0 to 3 its fade, none for a location the unit hasn't): the results' outline of a unit as its battle ended.
    /// </summary>
    std::string UnitSource(bool mech, int32_t nameIndex, std::span<const std::optional<int32_t>> states);
    /// <summary>
    /// Port-only (Redux HD; SPEC-menus.md, MODERN): whether a <c>unit:</c> source can be drawn now: the logistics run, or
    /// the mission they started keeps their art (a mission started straight, as a test's or the benchmark's, has none).
    /// </summary>
    bool DrawsUnits();
    /// <summary>
    /// Port-only (SPEC-menus.md's stage 4): a map's briefing picture by its map file, <c>terrain:&lt;map&gt;</c> (the
    /// room's and CHOOSE MAP's), its <c>&lt;map&gt;.log.tga</c> under the game's TerrainPath, read and drawn as
    /// <c>map:</c>'s.
    /// </summary>
    inline constexpr std::string_view TerrainScheme = "terrain:";

    /// <summary>
    /// The decorator that draws map file <paramref name="map"/>'s briefing picture (<c>terrain:</c>'s) at its own shape in
    /// its box, at the box's top left, as the briefing and LOAD GAME draw theirs (CHOOSE MAP's box is wider than the
    /// square pictures); <c>none</c> for no map.
    /// </summary>
    std::string TerrainPicture(std::string_view map);

    /// <summary>
    /// Port-only (CLASSIC's room, ui/MCRmlClassic.h): the two tabs at the room's chat with the bottom one's word MATCH
    /// OPTIONS, as release 12 lettered them from the briefing's tabs' letters (lsbdw00 to lsbdw03):
    /// <c>classic-tabs:front</c> (MATCH OPTIONS in front, MULTIPLAYER CHAT behind, the whole picture) or
    /// <c>classic-tabs:behind</c> (MATCH OPTIONS behind: its tab's rows, the background having the one in front). With
    /// HD art, the pack's copy found by their pixels, as any picture's.
    /// </summary>
    inline constexpr std::string_view ClassicTabsScheme = "classic-tabs:";

    /// <summary>
    /// Port-only (CLASSIC's campaign pages, ui/MCRmlClassic.h): a 'Mech's damage diagram as release 12's 'MECH BAY and
    /// briefing box drew it, <c>classic-diagram:&lt;name index&gt;/&lt;shades&gt;</c>: its repair shapes
    /// (<c>mechrep##.shp</c>), 75x100, each location's internal structure then its armour in its shade (0 to 4, release
    /// 12's RepairShade: eight digits for the structure, eight for the armour) as its shade tables drew them; with HD art
    /// on (a view drawn sharp), as smooth strokes (platform/MCSharpLines), as release 12 redrew its line art.
    /// </summary>
    inline constexpr std::string_view ClassicDiagramScheme = "classic-diagram:";
    /// <summary>The locations a <c>classic-diagram:</c> source gives a shade, for its structure and for its armour.</summary>
    inline constexpr size_t ClassicDiagramLocations = 8;
    /// <summary>
    /// Release 12's armour shade tables (its ArmorShadeTable): the repair shapes' armour colour, drawn in each shade's
    /// colour (0 destroyed, then 1 whole to 4 nearly gone); a 'Mech's diagram and a vehicle's.
    /// </summary>
    inline constexpr uint8_t ClassicArmourDrawn = 0xe8;
    inline constexpr std::array<uint8_t, 5> ClassicArmourShades = {0x13, 0xe8, 0xf2, 0xeb, 0xef};
    /// <summary>
    /// Port-only (CLASSIC's PURCHASING and 'MECH BAY): frames of a 'Mech's or a vehicle's repair shapes as release 12's
    /// store and repair rows drew them, <c>classic-shapes:&lt;file&gt;/&lt;frames&gt;/&lt;drawn&gt;</c>
    /// (<c>classic-shapes:vr103/0,1,2,3,4/e8</c>): the frames of <c>&lt;file&gt;.shp</c> (<c>mechrep##</c> or
    /// <c>vr1##</c>) in order, their hot spot at the 75x100 picture's top left, every pixel of each (<c>all</c>,
    /// AGShapeDraw's) or only one palette entry's (two hex digits: the shade table that drew one colour), at 1998's
    /// pixels, or with HD art on (a view drawn sharp) as smooth strokes (platform/MCSharpLines), as release 12 redrew
    /// every repair shape's frames. A frame written <c>&lt;frame&gt;:&lt;hex&gt;</c> (<c>2:f2</c>) shows its pixels in
    /// that palette entry instead (a vehicle's damage diagram: its armour shade's table).
    /// </summary>
    inline constexpr std::string_view ClassicShapesScheme = "classic-shapes:";
    /// <summary>
    /// Port-only (CLASSIC): what ends a <c>unit:</c> source drawn where release 12's tile drew it, not centred in its
    /// block (MCRmlArt.cpp's CentringShift came after it).
    /// </summary>
    inline constexpr std::string_view AsReleased = "/r12";
    /// <summary>
    /// Port-only (CLASSIC): what ends a <c>unit:</c> source drawn as <see cref="AsReleased"/>'s, in 1998's pixels: what
    /// release 12 drew in a picture of its own first (a dialog's, a carried icon's), which its HD outlines never reached.
    /// </summary>
    inline constexpr std::string_view AsReleasedPixels = "/r12px";
    /// <summary>
    /// Port-only (CLASSIC's results): what ends a <c>unit:</c> source drawn as release 12's battle drew it on a unit's
    /// card: as <see cref="AsReleased"/>'s, a location gone in the card's greys.
    /// </summary>
    inline constexpr std::string_view AsBattleCard = "/r12card";
    /// <summary>The AlphaPal.ini colour release 12's logistics darkening is (its LogisticFadetable: AlphaTable's row).</summary>
    inline constexpr int32_t LogisticsFadeColor = 0x100;

    /// <summary>
    /// Port-only (CLASSIC): release 12's logistics darkening (LogisticFadetable) for the logistics palette: what each
    /// palette entry becomes (255, the reserved black, for the reserved entries). Made once; the game's thread's first.
    /// </summary>
    const std::array<uint8_t, 256>& LogisticsFade();
    /// <summary>
    /// Whether palette entry <paramref name="index"/> is one the system reserves (0..9, 246..255), which the 1998 screen
    /// showed black.
    /// </summary>
    bool Reserved(uint8_t index);

    /// <summary>
    /// Which pictures are read with their HD copies: every one with HD ART on, or none. Port-only (CLASSIC;
    /// SPEC-menus.md's INTERFACE STYLE): where release 12 didn't draw its 640x480 screen sharp, 1998's pictures
    /// (<c>art:</c>'s, and CLASSIC's made from them) without: it drew a map's HD copy at every size (VfxMapPolygon's HD
    /// map), the rest's only on a sharp screen. The remade screens' own pictures follow HD ART alone.
    /// </summary>
    struct MCHd
    {
        /// <summary>HD ART on: the HD copies of the maps and of the remade screens' own pictures.</summary>
        bool On = false;
        /// <summary>1998's pictures' HD copies too.</summary>
        bool Pictures = false;

        MCHd() = default;
        /// <summary>Every picture's HD copy (<paramref name="hd"/>), or none.</summary>
        MCHd(bool hd) : On(hd), Pictures(hd) {}
        MCHd(bool on, bool pictures) : On(on), Pictures(on && pictures) {}

        /// <summary>Whether <paramref name="source"/> is read with its HD copy.</summary>
        bool For(std::string_view source) const;
        bool operator==(const MCHd&) const = default;
    };

    /// <summary>
    /// The picture <paramref name="source"/> names, with its HD copy when <paramref name="look"/> says and the pack has one;
    /// why not, for a source that isn't a picture's or one the game can't read.
    /// </summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> Load(std::string_view source, MCHd look,
                                                             const MCRmlFiles& files);

    /// <summary>The HD copy's path for the app's picture <paramref name="path"/> (<c>art/stone.png</c>: <c>art/hd/stone.png</c>).</summary>
    std::string HdPath(std::string_view path);
    /// <summary>The path of the piece cut from releases 4 to 7's pack for the app's wide piece <paramref name="path"/>.</summary>
    std::string EarlierHdPath(std::string_view path);
    /// <summary>
    /// The path of the app's wide piece <paramref name="key"/> (<see cref="MCWide::Top"/>) of a fan campaign's own page, its
    /// pixels hashed to <paramref name="pageHash"/>, drawn without HD (<c>art/own</c>, by MCHdArt::PieceHash).
    /// </summary>
    std::string OwnPiecePath(uint64_t pageHash, int32_t key);

    /// <summary>The colours of the art picture <paramref name="name"/>'s colour map (as <c>art:</c> names it).</summary>
    std::expected<std::array<SDL_Color, 256>, std::string> Colors(std::string_view name);

    /// <summary>
    /// Port-only (SPEC-menus.md: a screen fades in once its first frame is whole, every picture in, no late read):
    /// pictures read and made ahead of their first draw (<see cref="ReadAhead"/>), their files read and decoded on the
    /// menus' readers (threads of their own), the HD copies of the game's pictures asked of HD art's readers; their
    /// first draw (<see cref="Load"/>, RmlUi's) takes them made. Let go of, what isn't taken yet is dropped.
    /// </summary>
    class MCPicturesAhead
    {
    public:
        /// <summary>A picture's read (MCRmlArt.cpp's).</summary>
        struct MCPart;

        explicit MCPicturesAhead(std::vector<std::shared_ptr<MCPart>> parts);
        ~MCPicturesAhead();
        MCPicturesAhead(const MCPicturesAhead&) = delete;
        MCPicturesAhead& operator=(const MCPicturesAhead&) = delete;

        /// <summary>
        /// Moves the reads along (the game's thread's steps: an HD copy asked for, found once read), once a frame;
        /// whether every picture is made.
        /// </summary>
        bool Advance();
        /// <summary>
        /// Makes every picture now, on the calling thread (the game's) where the readers haven't yet.
        /// </summary>
        void Finish();
        /// <summary>The pictures it reads.</summary>
        size_t Count() const { return _Parts.size(); }

    private:
        std::vector<std::shared_ptr<MCPart>> _Parts;
        bool _Made = false;
    };

    /// <summary>
    /// Reads <paramref name="sources"/> ahead (with their HD copies as <paramref name="look"/> says), as <see cref="Load"/>
    /// would make them: those not drawn yet (since RmlUi last let go of its pictures) nor being read; an outline
    /// (<c>unit:</c>, drawn at its first draw) has its colours read. The game's thread's.
    /// </summary>
    std::shared_ptr<MCPicturesAhead> ReadAhead(std::span<const std::string> sources, MCHd look,
                                               const MCRmlFiles& files);

    /// <summary>
    /// Port-only (the WIP 14 review): whether <paramref name="sources"/> draw without a read on the game's thread: each
    /// drawn already (RmlUi has it), or read ahead and made (its read moved on a step first); an outline once its
    /// colours are in. One neither drawn nor being read isn't (<see cref="ReadAhead"/> starts it). The game's thread's.
    /// </summary>
    bool Drawable(std::span<const std::string> sources, MCHd look);

    /// <summary>
    /// The pictures <paramref name="root"/> and the elements in it draw, as RmlUi names them to <see cref="Load"/>: an
    /// <c>img</c>'s and each decorator's image, joined to the path of the document or style sheet naming them; none of
    /// an element not displayed, nor of what's in it.
    /// </summary>
    std::vector<std::string> SourcesOf(Rml::Element& root);
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): the pictures the elements in <paramref name="root"/> not displayed now
    /// draw once shown (another tab's, a panel's yet to open), as <see cref="SourcesOf"/> names a shown one's; a list's
    /// template (<c>data-for</c>'s, which draws nothing) left out.
    /// </summary>
    std::vector<std::string> HiddenSourcesOf(Rml::Element& root);

    /// <summary>
    /// Port-only: the pictures being read ahead taken on a step on the game's thread (an HD copy asked of HD art's
    /// readers, found once read, handed to a reader to make), whoever waits on them or none: a hidden tab's, the next
    /// briefing's map. Once a frame (MCRmlMenus::Frame).
    /// </summary>
    void AdvanceAhead();

    /// <summary>
    /// Port-only (the tests: a run's frames the same each time, as MCRmlSystem::SetClock makes them): whether pictures
    /// read ahead are made at once, on the calling thread, as <see cref="ReadAhead"/> asks for them (a screen's fade
    /// then waits on nothing); off by default, as the app makes them.
    /// </summary>
    void SetReadsAtOnce(bool atOnce);
    bool ReadsAtOnce();

    /// <summary>RmlUi let go of every picture (MCRmlMenus::SetHd): each is read again at its next draw.</summary>
    void TexturesReleased();
    /// <summary>
    /// Port-only (the WIP 14 review): RmlUi let go of the picture <paramref name="source"/> alone (Rml::ReleaseTexture:
    /// CHOOSE MAP's previews): read again at its next draw, so read ahead again when asked (<see cref="ReadAhead"/>).
    /// </summary>
    void TextureReleased(std::string_view source);

    /// <summary>The menus' readers: how many threads read and decode the pictures read ahead.</summary>
    constexpr size_t MenusReaders = 3;

    /// <summary>
    /// Port-only (SPEC-menus.md: no stutter): <paramref name="work"/> run on one of the menus' readers, in turn with
    /// the pictures they read (the menus' documents read ahead, MCRmlFiles::ReadAhead).
    /// </summary>
    void OnReader(std::function<void()> work);

    /// <summary>
    /// Port-only (SPEC-campaigns.md): waits until the menus' readers have nothing to do, so nothing reads the game's files
    /// (the game's data about to change in place: MCFanCampaign::Change). The game's thread's.
    /// </summary>
    void SettleReaders();

    /// <summary>
    /// Port-only (SPEC-campaigns.md): the game's data changed in place (a fan campaign's, or back): its pictures
    /// (<c>art:</c>, <c>map:</c>, <c>terrain:</c>, the outlines) read again from the new data as they're next read ahead
    /// or drawn, the briefing maps' file names and the outlines' colours forgotten; RmlUi keeps those it has drawn for the
    /// screen fading out until <see cref="ReleaseChangedArt"/>. The readers settled first (<see cref="SettleReaders"/>).
    /// </summary>
    void GameDataChanged();

    /// <summary>
    /// The screen dark after a change of the game's data: RmlUi lets go of the game's pictures it drew before it, so
    /// their next draw takes the new data's (read ahead meanwhile).
    /// </summary>
    void ReleaseChangedArt();

    /// <summary>The menus stopped: what was drawn, read ahead or kept (the outlines' colours) forgotten.</summary>
    void Forget();
}
