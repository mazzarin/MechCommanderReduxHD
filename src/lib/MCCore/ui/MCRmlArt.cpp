#include "stdafx.h"
#include "ui/MCRmlArt.h"
#include "color/MCPalette.h"
#include "lib/MCFile.h"
#include "lib/MCFilesAhead.h"
#include "lib/MCFirstUse.h"
#include "lib/MCKeptReads.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "lib/MCPacketFile.h"
#include "logistics/MCLogPort.h"
#include "main/MCLogMech.h"
#include "main/MCLogVehicle.h"
#include "lib/MCFitIniFile.h"
#include "main/MCFanCampaign.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "mission/MCMission.h"
#include "platform/MCFileSystem.h"
#include "platform/MCSdlHandle.h"
#include "platform/MCSharpLines.h"
#include "platform/MCSharpPictures.h"
#include "sprite/MCBc7.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCShapeFile.h"
#include "sprite/MCSpriteMath.h"
#include "terrain/MCTacticalMapLayout.h"
#include "ui/MCRmlSystem.h"
#include "vfx/MCAgShape.h"
#include "vfx/MCVfxClip.h"
#include "vfx/MCVfxFunctions.h"
#include "shaders/channels.hlsli"
#include "smol-atlas.h"
// xxHash, header-only: its functions inline in this file alone (an HD copy's hash).
#define XXH_INLINE_ALL
#include "xxhash.h"

#include <nlohmann/json.hpp>

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/PropertyDictionary.h>
#include <RmlUi/Core/Spritesheet.h>
#include <RmlUi/Core/StringUtilities.h>
#include <RmlUi/Core/StyleSheet.h>
#include <RmlUi/Core/StyleSheetTypes.h>
#include <RmlUi/Core/SystemInterface.h>
#include <RmlUi/Core/URL.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <numeric>
#include <condition_variable>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

namespace
{
    /// <summary>A TGA's colour map: at +0x12, 256 colours of blue, green and red (MCGuiPort::Init reads it so).</summary>
    constexpr size_t ColorMapAt = 0x12;
    constexpr size_t ColorBytes = 3;
    constexpr size_t ColorCount = 256;

    /// <summary>The key colour (the palette's 63,0,63): its red and blue at least this, without green.</summary>
    constexpr uint8_t KeyLeast = 0xf8;

    constexpr size_t PixelBytes = 4;
    constexpr uint8_t Opaque = 255;

    /// <summary>A decorator that draws nothing (a box with no picture).</summary>
    constexpr std::string_view NoPicture = "none";
    /// <summary>A map's briefing picture in its box: at its own shape (fit, not fill), at the box's top left.</summary>
    constexpr std::string_view TerrainPictureFormat = "image({}{} contain left top)";

    /// <summary>A TGA as the logistics screens read it, with its colour map.</summary>
    struct MCArtPicture
    {
        int32_t Width = 0;
        int32_t Height = 0;
        std::vector<uint8_t> Pixels;
        std::array<SDL_Color, ColorCount> Colors{};
    };

    /// <summary>
    /// Port-only (MCRmlArt::LetteringColour): brightness's weights in thousandths, how far below a zone's middle
    /// brightness its lettering lies, and how far apart a colour's components are when it isn't grey.
    /// </summary>
    constexpr std::array<int, 3> LetteringLuma = {299, 587, 114};
    constexpr int LetteringBelow = 40;
    constexpr int LetteringSpread = 24;

    bool IsKey(const SDL_Color& color)
    {
        return color.r >= KeyLeast && color.b >= KeyLeast && color.g == 0;
    }

    /// <summary>
    /// The art file a picture's name stands for (under ArtPath, its folders apart by backslashes): a TGA, or the file of
    /// <paramref name="extension"/>.
    /// </summary>
    std::expected<std::string, std::string> ArtFile(std::string_view name, std::string_view extension = ".tga")
    {
        if (name.empty() || name.contains("..") || name.contains(':') || name.front() == '/' || name.front() == '\\')
        {
            return std::unexpected(std::format("'{}' isn't the name of a picture in the game's art", name));
        }

        std::string file = std::format("{}{}{}", std::string_view(ArtPath), name, extension);
        std::ranges::replace(file, '/', '\\');
        return file;
    }

    /// <summary>
    /// The missions' briefing maps' files found (MapFile's), until the menus stop (MCRmlArt::Forget).
    /// </summary>
    std::map<std::string, std::string, std::less<>>& MapFiles()
    {
        static std::map<std::string, std::string, std::less<>> files;
        return files;
    }

    /// <summary>For the tests: the mission files MapFile read for their maps (MCRmlArt::MapReadsForTests).</summary>
    std::atomic<uint64_t> MapReads = 0;

    /// <summary>
    /// Port-only (SPEC-campaigns.md): between a <c>map:</c> source's mission and the package whose data it's read from
    /// (MCRmlArt::MapSource), and between that package and a game path read from its data.
    /// </summary>
    constexpr char CampaignMark = '@';
    /// <summary>The longest map name a mission file gives (GetCurrentMission's, MCLogistics::BriefingMapFile's).</summary>
    constexpr size_t MapFileChars = 0xff;

    /// <summary>
    /// The readers of the campaigns' data not in play the pictures are read from, by package ("" the release's own),
    /// while a picture reads through one (the game's thread's).
    /// </summary>
    std::map<std::string, std::weak_ptr<MCFanCampaign::MCReader>, std::less<>>& CampaignReaders()
    {
        static std::map<std::string, std::weak_ptr<MCFanCampaign::MCReader>, std::less<>> readers;
        return readers;
    }

    /// <summary>The reader of package <paramref name="package"/>'s data ("" the release's own), made if none reads now.</summary>
    std::shared_ptr<MCFanCampaign::MCReader> CampaignReader(std::string_view package)
    {
        std::weak_ptr<MCFanCampaign::MCReader>& kept = CampaignReaders()[std::string(package)];

        if (std::shared_ptr<MCFanCampaign::MCReader> reader = kept.lock(); reader != nullptr)
        {
            return reader;
        }

        auto reader = std::make_shared<MCFanCampaign::MCReader>(package.empty() ? std::nullopt
                                                                                : std::optional(std::string(package)));
        kept = reader;
        return reader;
    }

    /// <summary>
    /// A game path read from a campaign's data not in play (MapFile's): its package ("" the release's own) and the
    /// path; none for one of the data in play.
    /// </summary>
    std::optional<std::pair<std::string_view, std::string_view>> InCampaign(std::string_view path)
    {
        const size_t mark = path.find(CampaignMark);
        return mark != std::string_view::npos ? std::optional(std::pair{path.substr(0, mark), path.substr(mark + 1)})
                                              : std::nullopt;
    }

    /// <summary>The map a mission file names (its Campaign block's MapFile), read through <paramref name="reader"/>.</summary>
    std::optional<std::string> MapNameIn(MCFanCampaign::MCReader& reader, std::string_view scenario)
    {
        const std::string path = GamePath(MissionPath, scenario, ".fit");
        std::optional<std::vector<uint8_t>> bytes = reader.Read(path);
        MCFitIniFile file;
        std::string map;

        if (!bytes.has_value() || file.OpenImage(path, std::move(*bytes)) != 0 || file.SeekBlock("Campaign") != 0 ||
            !ReadText(file, "MapFile", MapFileChars, map))
        {
            return std::nullopt;
        }

        return map;
    }

    /// <summary>
    /// The briefing map a mission's name stands for (its mission file's MapFile's <c>.log.tga</c>); port-only, a
    /// campaign's not in play (<c>mis0101@dh42</c>, MCRmlArt::MapSource's) read through its reader, its path marked so.
    /// </summary>
    std::expected<std::string, std::string> MapFile(std::string_view scenario)
    {
        const size_t mark = scenario.find(CampaignMark);
        const std::string_view mission = scenario.substr(0, mark);
        const std::optional<std::string_view> package =
            mark != std::string_view::npos ? std::optional(scenario.substr(mark + 1)) : std::nullopt;

        if (mission.empty() || mission.find_first_of(":/\\.") != std::string_view::npos ||
            (package.has_value() && !package->empty() && !MCFanCampaign::IsId(*package)))
        {
            return std::unexpected(std::format("'{}' isn't the name of a mission", scenario));
        }

        // Port-only: each mission's map kept, its mission file read once (the game's thread's, as its read).
        if (const auto kept = MapFiles().find(scenario); kept != MapFiles().end())
        {
            return kept->second;
        }

        std::optional<std::string> path;
        MapReads.fetch_add(1, std::memory_order_relaxed);

        if (!package.has_value())
        {
            path = MCLogistics::BriefingMapFile(mission);
        }
        else if (const std::optional<std::string> map = MapNameIn(*CampaignReader(*package), mission); map.has_value())
        {
            path = std::format("{}{}{}", *package, CampaignMark, GamePath(TerrainPath, *map, ".log.tga"));
        }

        if (path.has_value())
        {
            MapFiles().emplace(std::string(scenario), *path);
            return std::move(*path);
        }

        return std::unexpected(std::format("the mission {} names no map", scenario));
    }

    /// <summary>
    /// The briefing map a map file's name stands for (<c>terrain:</c>): its <c>.log.tga</c> under TerrainPath, as the
    /// room's 1998 screen read it.
    /// </summary>
    std::expected<std::string, std::string> TerrainFile(std::string_view map)
    {
        if (map.empty() || map.contains("..") || map.find_first_of(":/\\") != std::string_view::npos)
        {
            return std::unexpected(std::format("'{}' isn't the name of a map", map));
        }

        return GamePath(TerrainPath, map, ".log.tga");
    }

    /// <summary>
    /// Port-only (SPEC-campaigns.md): the picture the release ships for a campaign whose package isn't got
    /// (<c>campaign:</c>'s <c>&lt;id&gt;.&lt;slot&gt;</c>), its path marked as one of the release's own data, read through
    /// its reader whatever is in play.
    /// </summary>
    std::expected<std::string, std::string> CampaignPictureFile(std::string_view campaign)
    {
        const size_t dot = campaign.rfind('.');
        const std::optional<std::string> path =
            dot != std::string_view::npos
                ? MCFanCampaign::PicturePath(campaign.substr(0, dot), campaign.substr(dot + 1))
                : std::nullopt;

        if (!path.has_value())
        {
            return std::unexpected(std::format("'{}' isn't the name of a campaign's picture", campaign));
        }

        return std::format("{}{}", CampaignMark, *path);
    }

    /// <summary>The picture a source names: <c>art:</c>'s, <c>map:</c>'s, <c>terrain:</c>'s or <c>campaign:</c>'s file.</summary>
    std::expected<std::string, std::string> GameFile(std::string_view source)
    {
        if (source.starts_with(MCRmlArt::WideScheme))
        {
            const std::optional<MCRmlArt::MCWide> wide = MCRmlArt::WideOf(source);
            return wide.has_value() ? GameFile(wide->Page)
                                    : std::unexpected(std::format("'{}' isn't a wide page's piece", source));
        }

        if (source.starts_with(MCRmlArt::MapScheme))
        {
            return MapFile(source.substr(MCRmlArt::MapScheme.size()));
        }

        if (source.starts_with(MCRmlArt::CampaignScheme))
        {
            return CampaignPictureFile(source.substr(MCRmlArt::CampaignScheme.size()));
        }

        if (source.starts_with(MCRmlArt::TerrainScheme))
        {
            return TerrainFile(source.substr(MCRmlArt::TerrainScheme.size()));
        }

        return ArtFile(source.substr(MCRmlArt::Scheme.size()));
    }

    /// <summary>Why a game file the menus name can't be read.</summary>
    std::string NotInGameFiles(std::string_view path)
    {
        return std::format("{} isn't in the game's files", path);
    }

    /// <summary>
    /// The game's file <paramref name="path"/>, read as the logistics screens read their art (the game's thread).
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> ReadGameBytes(const std::string& path)
    {
        // Port-only (SPEC-campaigns.md): a campaign's not in play, through its reader.
        if (const auto campaign = InCampaign(path); campaign.has_value())
        {
            std::optional<std::vector<uint8_t>> bytes = CampaignReader(campaign->first)->Read(campaign->second);
            return bytes.has_value() ? std::expected<std::vector<uint8_t>, std::string>(std::move(*bytes))
                                     : std::unexpected(NotInGameFiles(path));
        }

        MCShapeFile file;

        if (file.Open(path) != 0)
        {
            return std::unexpected(NotInGameFiles(path));
        }

        std::vector<uint8_t> data(file.FileSize());
        file.Read(data);
        file.Close();
        return data;
    }

    /// <summary>
    /// The TGA <paramref name="data"/> (the file <paramref name="path"/>'s) as a picture with its colours; any thread.
    /// </summary>
    std::expected<MCArtPicture, std::string> ParseArt(std::span<const uint8_t> data, std::string_view path)
    {
        const MCLogTga tga = ReadLogTga(data);

        if (tga.Width <= 0 || tga.Height <= 0 || tga.Pixels.empty() ||
            data.size() < ColorMapAt + ColorCount * ColorBytes)
        {
            return std::unexpected(std::format("{} is too short for its picture", path));
        }

        MCArtPicture picture{.Width = tga.Width, .Height = tga.Height};
        picture.Pixels.assign(tga.Pixels.begin(), tga.Pixels.end());

        for (size_t entry = 0; entry < ColorCount; ++entry)
        {
            const uint8_t* color = data.data() + ColorMapAt + entry * ColorBytes;
            picture.Colors[entry] = SDL_Color{color[2], color[1], color[0], Opaque};
        }

        return picture;
    }

    /// <summary>Port-only (CLASSIC's results): whether <paramref name="source"/> is one of the art file's pictures.</summary>
    bool IsPacket(std::string_view source)
    {
        return source.starts_with(MCRmlArt::PacketScheme);
    }

    /// <summary>
    /// Port-only (CLASSIC's results): the art file's picture <paramref name="source"/> names, as the battle's cards read
    /// it (MCGuiPort::Init), from the packets the interface holds: no file read. The game's thread.
    /// </summary>
    std::expected<MCArtPicture, std::string> ReadPacketArt(std::string_view source)
    {
        /// <summary>The entry its pictures leave clear, and the key colour it is given.</summary>
        constexpr size_t ClearEntry = ColorCount - 1;
        constexpr SDL_Color ClearColor{255, 0, 255, Opaque};
        /// <summary>A GIF's size's halves (VfxGifResolution), and its colours' six bits made eight.</summary>
        constexpr uint32_t WidthShift = 16;
        constexpr uint32_t HeightMask = 0xffff;
        constexpr uint32_t SixToEight = 2;

        const std::string_view number = source.substr(MCRmlArt::PacketScheme.size());
        int32_t packet = -1;

        if (const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), packet);
            error != std::errc() || end != number.data() + number.size() || packet < 0)
        {
            return std::unexpected(std::format("'{}' isn't the number of a picture in the art file", number));
        }

        if (!HasGuiSystem() || GuiSystem().ArtFile == nullptr || GuiSystem().ArtFile->SeekPacket(packet) != 0)
        {
            return std::unexpected(std::format("the art file has no packet {}", packet));
        }

        MCPacketFile& file = *GuiSystem().ArtFile;
        std::vector<uint8_t> gif(static_cast<size_t>(std::max(file.GetPacketSize(), 0)));

        if (gif.empty() || MCShapeFile::ReadPacket(file, packet, gif) != static_cast<int32_t>(gif.size()))
        {
            return std::unexpected(std::format("the art file's packet {} can't be read", packet));
        }

        std::array<MCVfxRgb, ColorCount> palette{};

        if (const std::expected<void, std::string> read = VfxGifPalette(gif, palette); !read)
        {
            return std::unexpected(std::format("the art file's packet {}: {}", packet, read.error()));
        }

        const std::expected<int32_t, std::string> size = VfxGifResolution(gif);

        if (!size)
        {
            return std::unexpected(std::format("the art file's packet {}: {}", packet, size.error()));
        }

        MCArtPicture picture{.Width = static_cast<int32_t>(static_cast<uint32_t>(*size) >> WidthShift),
                             .Height = static_cast<int32_t>(static_cast<uint32_t>(*size) & HeightMask)};
        const std::shared_ptr<MCWindow> window = MCWindow::Make(picture.Width, picture.Height);

        if (const std::expected<int32_t, std::string> drawn = VfxGifDraw(MCPane::Over(window), gif); !drawn)
        {
            return std::unexpected(std::format("the art file's packet {}: {}", packet, drawn.error()));
        }

        picture.Pixels.assign(window->Bytes().begin(), window->Bytes().end());

        for (size_t entry = 0; entry < ColorCount; ++entry)
        {
            const MCVfxRgb& color = palette[entry];
            picture.Colors[entry] = entry == ClearEntry
                                        ? ClearColor
                                        : SDL_Color{static_cast<uint8_t>(color.R << SixToEight),
                                                    static_cast<uint8_t>(color.G << SixToEight),
                                                    static_cast<uint8_t>(color.B << SixToEight), Opaque};
        }

        return picture;
    }

    /// <summary>Whether <paramref name="source"/> is one of a map's pictures (<c>map:</c>'s, <c>terrain:</c>'s).</summary>
    bool IsMapPicture(std::string_view source)
    {
        return source.starts_with(MCRmlArt::MapScheme) || source.starts_with(MCRmlArt::TerrainScheme);
    }

    /// <summary>
    /// Port-only (CLASSIC): whether <paramref name="source"/> is one of 1998's pictures or CLASSIC's made from them (its
    /// tabs, diagrams and shapes, and its wide pages' pieces), which CLASSIC draws as release 12 did
    /// (MCRmlArt::MCHd::Pictures).
    /// </summary>
    bool Is1998Picture(std::string_view source)
    {
        return source.starts_with(MCRmlArt::Scheme) || IsPacket(source) ||
               source.starts_with(MCRmlArt::ClassicTabsScheme) || source.starts_with(MCRmlArt::ClassicDiagramScheme) ||
               source.starts_with(MCRmlArt::ClassicShapesScheme) || source.starts_with(MCRmlArt::WideScheme);
    }

    /// <summary>
    /// Port-only (CLASSIC): whether the app's picture <paramref name="source"/> is one 1998 had none of, made from 1998's
    /// and beside them (the room's ALL and CAMPAIGN; the results' DONE, REMATCH, RETRY SAME FORCE and CHANGE FORCE, and
    /// their players' tabs; TRADE's lamps): drawn as they are, from their pixels or HD.
    /// </summary>
    bool IsMadeFrom1998(std::string_view source)
    {
        constexpr std::array<std::string_view, 3> Made = {"art/room_", "art/results_", "art/trade_"};
        return std::ranges::any_of(Made, [source](std::string_view start) { return source.starts_with(start); });
    }

    /// <summary>
    /// Port-only: a map's picture just read, noted for the map's own HD copy (which the pack's lack of one leaves to
    /// show), which is read from now off the game's thread. The game's thread.
    /// </summary>
    void NoteIfMapPicture(std::string_view source, const std::string& path, const MCArtPicture& picture)
    {
        if (IsMapPicture(source))
        {
            MCHdArt::NoteMapPicture(path, picture.Pixels, picture.Width, picture.Height);
        }
    }

    /// <summary>
    /// The game's picture <paramref name="source"/> names (<c>art:</c>'s, <c>map:</c>'s or <c>terrain:</c>'s), with its
    /// colours.
    /// </summary>
    std::expected<MCArtPicture, std::string> ReadArt(std::string_view source)
    {
        if (IsPacket(source))
        {
            return ReadPacketArt(source);
        }

        const std::expected<std::string, std::string> path = GameFile(source);

        if (!path)
        {
            return std::unexpected(path.error());
        }

        const std::expected<std::vector<uint8_t>, std::string> data = ReadGameBytes(*path);

        if (!data)
        {
            return std::unexpected(data.error());
        }

        std::expected<MCArtPicture, std::string> picture = ParseArt(*data, *path);

        if (picture)
        {
            NoteIfMapPicture(source, *path, *picture);
        }

        return picture;
    }

    /// <summary>
    /// The pixels in <paramref name="zone"/> (kept within it) of 1998 picture <paramref name="source"/>, as a campaign
    /// has it; none for a picture that can't be read (logged).
    /// </summary>
    std::vector<SDL_Color> ZoneColours(std::string_view source, MCRmlArt::MCZone zone)
    {
        const std::expected<MCArtPicture, std::string> picture = ReadArt(source);
        std::vector<SDL_Color> colours;

        if (!picture.has_value())
        {
            SDL_Log("Menus: %s's colours can't be read (%s)", std::string(source).c_str(), picture.error().c_str());
            return colours;
        }

        const int right = std::min(zone.Left + zone.Width, picture->Width);
        const int bottom = std::min(zone.Top + zone.Height, picture->Height);

        for (int y = std::max(zone.Top, 0); y < bottom; ++y)
        {
            for (int x = std::max(zone.Left, 0); x < right; ++x)
            {
                colours.push_back(picture->Colors[picture->Pixels[static_cast<size_t>(y) * picture->Width + x]]);
            }
        }

        return colours;
    }

    /// <summary>
    /// Port-only (CLASSIC's room, MCRmlArt::ClassicTabsScheme): release 12's lettered tabs (its MCMatchOptionsTab). The
    /// briefing's tab pictures, 13 x 231, two tabs a picture, the top one's word read down it: lsbdw00 OPERATION
    /// BRIEFING in front of MISSION BRIEFING, lsbdw01 behind it; lsbdw02 MULTIPLAYER CHAT in front of MISSION
    /// BRIEFING, lsbdw03 behind it.
    /// </summary>
    namespace MCLetteredTabs
    {
        constexpr std::string_view OperationInFront = "art:logart/lsbdw00";
        constexpr std::string_view OperationBehind = "art:logart/lsbdw01";
        constexpr std::string_view ChatInFront = "art:logart/lsbdw02";
        constexpr std::string_view ChatBehind = "art:logart/lsbdw03";
        constexpr int32_t Width = 13;
        constexpr int32_t Height = 231;
        /// <summary>The first row the tab behind MULTIPLAYER CHAT shows of (the rows above are the front tab's).</summary>
        constexpr int32_t BehindTop = 122;
        /// <summary>
        /// A tab's face, the columns its word is written on (inclusive): in front, or behind. The rows of the bottom
        /// tab's word (MISSION BRIEFING), and rows of its face with no word above and below it.
        /// </summary>
        constexpr std::pair<int32_t, int32_t> FrontFace = {0, 10};
        constexpr std::pair<int32_t, int32_t> BehindFace = {2, 11};
        constexpr int32_t OldWordTop = 133;
        constexpr int32_t OldWordBottom = 216;
        constexpr std::array<std::pair<int32_t, int32_t>, 2> BlankFaceRows = {{{123, 132}, {217, 225}}};
        constexpr std::string_view FrontWord = "front";

        /// <summary>A tab's word in the pictures: MULTIPLAYER CHAT, OPERATION BRIEFING, MISSION BRIEFING.</summary>
        enum class MCWord : uint8_t
        {
            Chat,
            Operation,
            Mission,
        };

        /// <summary>A run of MATCH OPTIONS' letters as a word has them: the word and its rows; none, rows of blank face.</summary>
        struct MCLetters
        {
            std::optional<MCWord> Word;
            int32_t Top = 0;
            int32_t Rows = 0;
        };

        /// <summary>MATCH OPTIONS: M, AT and CH from MULTIPLAYER CHAT, OP and TION from OPERATION, S from MISSION.</summary>
        constexpr std::array Letters = {
            MCLetters{MCWord::Chat, 18, 8}, MCLetters{MCWord::Chat, 94, 11},      MCLetters{MCWord::Chat, 82, 12},
            MCLetters{std::nullopt, 0, 3},  MCLetters{MCWord::Operation, 13, 12}, MCLetters{MCWord::Operation, 43, 20},
            MCLetters{std::nullopt, 0, 1},  MCLetters{MCWord::Mission, 145, 5},
        };

        /// <summary>The picture with <paramref name="word"/> on the tab in front (<paramref name="front"/>) or behind.</summary>
        std::string_view PictureOf(MCWord word, bool front)
        {
            switch (word)
            {
                case MCWord::Chat:
                    return front ? ChatInFront : ChatBehind;
                case MCWord::Operation:
                    return front ? OperationInFront : OperationBehind;
                case MCWord::Mission:
                default:
                    // MISSION BRIEFING is the bottom tab: in front where the top one is behind.
                    return front ? OperationBehind : OperationInFront;
            }
        }

        /// <summary>A row of a tab's face put into the lettered tabs: row <c>From</c> of a picture as row <c>To</c>.</summary>
        struct MCFaceRow
        {
            std::string_view Picture;
            int32_t From = 0;
            int32_t To = 0;
        };

        /// <summary>
        /// The face rows that letter MATCH OPTIONS on the base picture (MATCH OPTIONS in front: lsbdw03, behind: lsbdw02):
        /// MISSION BRIEFING wiped with blank rows of the face, then the letters, centred where the old word was.
        /// </summary>
        std::vector<MCFaceRow> LetteredRows(bool front, std::string_view base)
        {
            std::vector<int32_t> blankRows;

            for (const auto& [first, last] : BlankFaceRows)
            {
                for (int32_t row = first; row <= last; ++row)
                {
                    blankRows.push_back(row);
                }
            }

            std::vector<MCFaceRow> rows;

            for (int32_t row = OldWordTop; row <= OldWordBottom; ++row)
            {
                rows.push_back({base, blankRows[static_cast<size_t>(row - OldWordTop) % blankRows.size()], row});
            }

            int32_t letterRows = 0;

            for (const MCLetters& letters : Letters)
            {
                letterRows += letters.Rows;
            }

            int32_t row = (OldWordTop + OldWordBottom + 1 - letterRows) / 2;

            for (const MCLetters& letters : Letters)
            {
                if (letters.Word.has_value())
                {
                    for (int32_t offset = 0; offset < letters.Rows; ++offset)
                    {
                        rows.push_back({PictureOf(*letters.Word, front), letters.Top + offset, row + offset});
                    }
                }

                row += letters.Rows;
            }

            return rows;
        }
    }

    /// <summary>The lettered tabs <c>classic-tabs:</c><paramref name="which"/> names, or why they can't be made.</summary>
    std::expected<MCArtPicture, std::string> LetteredTabs(std::string_view which)
    {
        using namespace MCLetteredTabs;
        const bool front = which == FrontWord;
        const std::string_view base = front ? ChatBehind : ChatInFront;
        const std::vector<MCFaceRow> rows = LetteredRows(front, base);
        std::map<std::string_view, MCArtPicture> art;
        art.emplace(base, MCArtPicture{});

        for (const MCFaceRow& row : rows)
        {
            art.emplace(row.Picture, MCArtPicture{});
        }

        for (auto& [name, picture] : art)
        {
            std::expected<MCArtPicture, std::string> read = ReadArt(name);

            if (!read)
            {
                return std::unexpected(std::format("the lettered tabs' {}: {}", name, read.error()));
            }

            if (read->Width != Width || read->Height != Height)
            {
                return std::unexpected(std::format("the lettered tabs' {} is {}x{}, not {}x{}", name, read->Width,
                                                   read->Height, Width, Height));
            }

            picture = std::move(*read);
        }

        const std::pair<int32_t, int32_t> face = front ? FrontFace : BehindFace;
        MCArtPicture lettered = art.at(base);

        for (const MCFaceRow& row : rows)
        {
            const MCArtPicture& from = art.at(row.Picture);
            std::copy(from.Pixels.begin() + row.From * Width + face.first,
                      from.Pixels.begin() + row.From * Width + face.second + 1,
                      lettered.Pixels.begin() + row.To * Width + face.first);
        }

        // Behind MULTIPLAYER CHAT only the bottom tab is drawn: the background has the one in front.
        const int32_t top = front ? 0 : BehindTop;
        lettered.Pixels.erase(lettered.Pixels.begin(), lettered.Pixels.begin() + top * Width);
        lettered.Height = Height - top;
        return lettered;
    }

    /// <summary>The 1998 picture in its colours, premultiplied (its key transparent).</summary>
    std::vector<uint8_t> Coloured(const MCArtPicture& picture)
    {
        std::vector<uint8_t> rgba(picture.Pixels.size() * PixelBytes);

        for (size_t i = 0; i < picture.Pixels.size(); ++i)
        {
            const SDL_Color& color = picture.Colors[picture.Pixels[i]];

            if (!IsKey(color))
            {
                rgba[i * PixelBytes] = color.r;
                rgba[i * PixelBytes + 1] = color.g;
                rgba[i * PixelBytes + 2] = color.b;
                rgba[i * PixelBytes + 3] = Opaque;
            }
        }

        return rgba;
    }

    /// <summary>The 1998 picture in its colours as a texture (drawn by its pixels).</summary>
    MCRmlRecorder::MCLoaded ColouredTexture(const MCArtPicture& picture)
    {
        return MCRmlRecorder::MCLoaded{
            .Texture = MCRmlRecorder::MakeTexture(picture.Width, picture.Height, Coloured(picture), false),
            .Width = picture.Width,
            .Height = picture.Height,
        };
    }

    /// <summary>An HD copy's colours' shape: their size, HD pixels per 1998 pixel, and format.</summary>
    struct MCHdShape
    {
        int32_t Width = 0;
        int32_t Height = 0;
        int32_t Scale = 1;
        MCHdArt::ColorFormat Format = MCHdArt::ColorFormat::Rgba8;
    };

    /// <summary>
    /// The pack's HD copy of <paramref name="picture"/>: its shape and its colours as the cache holds them (valid until
    /// the cache next changes); none without one. The game's thread's.
    /// </summary>
    std::optional<std::pair<MCHdShape, std::span<const uint8_t>>> FindHd(const MCArtPicture& picture)
    {
        const std::shared_ptr<const MCHdArt::Frame> frame =
            MCHdArt::FindPicture(picture.Pixels, picture.Width, picture.Height);

        if (frame == nullptr || frame->OriginalWidth() != picture.Width || frame->OriginalHeight() != picture.Height)
        {
            return std::nullopt;
        }

        return std::pair(MCHdShape{frame->Width, frame->Height, std::max(frame->Scale, 1), frame->Format},
                         MCHdArt::ColorsOf(*frame));
    }

    /// <summary>
    /// An HD frame's <paramref name="colors"/> (premultiplied, as <paramref name="shape"/> says) in RGBA8; empty when they
    /// don't make its size. Any thread.
    /// </summary>
    std::vector<uint8_t> DecodedColors(const MCHdShape& shape, std::span<const uint8_t> colors)
    {
        const size_t bytes = static_cast<size_t>(shape.Width) * static_cast<size_t>(shape.Height) * PixelBytes;
        std::vector<uint8_t> rgba;

        if (shape.Format == MCHdArt::ColorFormat::Rgba8 && colors.size() >= bytes)
        {
            rgba.assign(colors.begin(), colors.begin() + static_cast<ptrdiff_t>(bytes));
        }
        else if (shape.Format == MCHdArt::ColorFormat::Bc7 && !colors.empty())
        {
            rgba = MCBc7::Decode(colors, shape.Width, shape.Height);
        }

        if (rgba.size() != bytes)
        {
            rgba.clear();
        }

        return rgba;
    }

    /// <summary>
    /// Port-only: which of <paramref name="picture"/>'s pixels are its key (none when its pixels don't make its size).
    /// </summary>
    std::vector<bool> KeyPixels(const MCArtPicture& picture)
    {
        const size_t count = static_cast<size_t>(picture.Width) * static_cast<size_t>(picture.Height);
        std::vector<bool> key(count);

        if (picture.Pixels.size() < count)
        {
            return key;
        }

        for (size_t at = 0; at < count; ++at)
        {
            key[at] = IsKey(picture.Colors[picture.Pixels[at]]);
        }

        return key;
    }

    /// <summary>
    /// Port-only: which of <paramref name="key"/>'s pixels (a picture's key) are a hole inside the picture, no run of key
    /// pixels joining them to its edge: where another picture is laid (a store row's name plate's).
    /// </summary>
    std::vector<bool> KeyHoles(std::vector<bool> key, int32_t width, int32_t height)
    {
        const auto across = static_cast<size_t>(width);
        const auto down = static_cast<size_t>(height);
        // The key reached from the edge, a pixel left, right, up or down at a time, taken out.
        std::vector<size_t> reached;
        const auto reach = [&key, &reached](size_t at)
        {
            if (key[at])
            {
                key[at] = false;
                reached.push_back(at);
            }
        };

        for (size_t x = 0; x < across && down > 0; ++x)
        {
            reach(x);
            reach((down - 1) * across + x);
        }

        for (size_t y = 0; y < down && across > 0; ++y)
        {
            reach(y * across);
            reach(y * across + across - 1);
        }

        while (!reached.empty())
        {
            const size_t at = reached.back();
            reached.pop_back();
            const size_t x = at % across;
            const size_t y = at / across;

            if (x > 0)
            {
                reach(at - 1);
            }

            if (x + 1 < across)
            {
                reach(at + 1);
            }

            if (y > 0)
            {
                reach(at - across);
            }

            if (y + 1 < down)
            {
                reach(at + across);
            }
        }

        return key;
    }

    /// <summary>
    /// The HD copy of <paramref name="picture"/> shaped <paramref name="shape"/> from its <paramref name="colors"/>, in
    /// RGBA8, its key pixels left out; none when they don't make one. Any thread.
    /// </summary>
    /// <remarks>
    /// Port-only (the seams past 16:9, 8 Dec): a hole inside the picture another picture is laid in (a store row's name
    /// plate) has its HD pixels beside the picture's own given their colours, as release 12's renderer drew such a
    /// hole filled (hd-seam). Drawn smoothly between window pixels, the picture's pixels at the hole's edge would
    /// otherwise take in the hole's clear ones, and where a window pixel's middle falls just past the laid picture's
    /// edge, a dark line shows (45% at 2560x1080's scaled pane, under every store row's name). The laid picture covers
    /// what's given.
    /// </remarks>
    std::optional<MCRmlRecorder::MCLoaded> MakeHdCopy(const MCArtPicture& picture, const MCHdShape& shape,
                                                      std::span<const uint8_t> colors)
    {
        std::vector<uint8_t> rgba = DecodedColors(shape, colors);

        if (rgba.empty())
        {
            return std::nullopt;
        }

        const std::vector<bool> key = KeyPixels(picture);
        const std::vector<bool> holes = KeyHoles(key, picture.Width, picture.Height);
        // The 1998 pixel an HD one is part of.
        const auto original = [&picture, &shape](int32_t x, int32_t y)
        {
            return static_cast<size_t>(y / shape.Scale) * static_cast<size_t>(picture.Width) +
                   static_cast<size_t>(x / shape.Scale);
        };

        const auto at = [&shape](int32_t x, int32_t y)
        { return (static_cast<size_t>(y) * static_cast<size_t>(shape.Width) + static_cast<size_t>(x)) * PixelBytes; };

        for (int32_t y = 0; y < shape.Height; ++y)
        {
            for (int32_t x = 0; x < shape.Width; ++x)
            {
                if (key[original(x, y)])
                {
                    std::fill_n(rgba.begin() + static_cast<ptrdiff_t>(at(x, y)), PixelBytes, uint8_t{0});
                }
            }
        }

        // A smooth draw's reach: the HD pixels beside a place (across, down and corner to corner).
        constexpr int32_t SmoothReach = 1;

        for (int32_t y = 0; y < shape.Height; ++y)
        {
            for (int32_t x = 0; x < shape.Width; ++x)
            {
                if (!holes[original(x, y)])
                {
                    continue;
                }

                std::array<uint32_t, PixelBytes> sum{};
                uint32_t beside = 0;

                for (int32_t nearY = std::max(y - SmoothReach, 0); nearY <= std::min(y + SmoothReach, shape.Height - 1);
                     ++nearY)
                {
                    for (int32_t nearX = std::max(x - SmoothReach, 0);
                         nearX <= std::min(x + SmoothReach, shape.Width - 1); ++nearX)
                    {
                        if (key[original(nearX, nearY)])
                        {
                            continue;
                        }

                        for (size_t channel = 0; channel < PixelBytes; ++channel)
                        {
                            sum[channel] += rgba[at(nearX, nearY) + channel];
                        }

                        ++beside;
                    }
                }

                for (size_t channel = 0; beside > 0 && channel < PixelBytes; ++channel)
                {
                    rgba[at(x, y) + channel] = static_cast<uint8_t>((sum[channel] + beside / 2) / beside);
                }
            }
        }

        return MCRmlRecorder::MCLoaded{
            .Texture = MCRmlRecorder::MakeTexture(shape.Width, shape.Height, std::move(rgba), true),
            .Width = picture.Width,
            .Height = picture.Height,
        };
    }

    /// <summary>
    /// Port-only (MCRmlArt::WideScheme): the pack's piece for <paramref name="wide"/>'s band of the page picture whose
    /// pixels hash to <paramref name="pageHash"/>: its shape and colours as the cache holds them (valid until the cache
    /// next changes); none without one. The game's thread's.
    /// </summary>
    std::optional<std::pair<MCHdShape, std::span<const uint8_t>>> FindPiece(const MCRmlArt::MCWide& wide,
                                                                            uint64_t pageHash)
    {
        if (wide.TodaysHdAlone)
        {
            return std::nullopt;
        }

        const std::shared_ptr<const MCHdArt::Frame> frame =
            MCHdArt::FindNamedPicture(MCHdArt::PieceHash(pageHash, wide.Top), wide.Width, wide.Height);

        if (frame == nullptr || frame->OriginalWidth() != wide.Width || frame->OriginalHeight() != wide.Height)
        {
            return std::nullopt;
        }

        return std::pair(MCHdShape{frame->Width, frame->Height, std::max(frame->Scale, 1), frame->Format},
                         MCHdArt::ColorsOf(*frame));
    }

    /// <summary>Port-only (MCRmlArt::WideScheme): what a wide page's app's piece is cut from; none fits the page.</summary>
    enum class MCPieceSet : uint8_t
    {
        None,
        Pixels,
        OwnPixels,
        EarlierHd,
        Hd,
    };

    /// <summary>
    /// Port-only: which of the app's pieces <paramref name="wide"/> names goes over the page <paramref name="page"/> (its
    /// pixels hashed to <paramref name="pageHash"/>) as it's drawn, with HD art when <paramref name="hd"/> (the game's
    /// thread's then).
    /// </summary>
    MCPieceSet PieceSetOf(const MCRmlArt::MCWide& wide, const MCArtPicture& page, uint64_t pageHash, bool hd)
    {
        if (wide.AppPiece.empty())
        {
            return MCPieceSet::None;
        }

        const std::optional<uint64_t> copy =
            hd && MCHdArt::Active() ? MCRmlArt::HdCopyHash(page.Pixels, page.Width, page.Height) : std::nullopt;

        if (pageHash != wide.Retail.Pixels)
        {
            return copy.has_value() || wide.TodaysHdAlone ? MCPieceSet::None : MCPieceSet::OwnPixels;
        }

        if (!copy.has_value())
        {
            return wide.TodaysHdAlone ? MCPieceSet::None : MCPieceSet::Pixels;
        }

        if (*copy == wide.Retail.HdCopy)
        {
            return MCPieceSet::Hd;
        }

        return *copy == wide.Retail.EarlierHdCopy && !wide.TodaysHdAlone ? MCPieceSet::EarlierHd : MCPieceSet::None;
    }

    /// <summary>A clear picture reported at <paramref name="wide"/>'s piece's size: what's under it shows.</summary>
    MCRmlRecorder::MCLoaded ClearPiece(const MCRmlArt::MCWide& wide)
    {
        return MCRmlRecorder::MCLoaded{
            .Texture = MCRmlRecorder::MakeTexture(1, 1, std::vector<uint8_t>(PixelBytes, 0), false),
            .Width = wide.Width,
            .Height = wide.Height,
        };
    }
}

namespace
{
    /// <summary>A PNG's width and height, from its header (its IHDR chunk, first after the signature).</summary>
    constexpr size_t PngWidthAt = 16;
    constexpr size_t PngHeaderBytes = 24;
    constexpr std::array<uint8_t, 8> PngSignature = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    /// <summary>The folder beside an app picture its HD copy is in.</summary>
    constexpr std::string_view HdFolder = "hd";
    /// <summary>The folder beside the app's wide pieces of those cut from releases 4 to 7's pack.</summary>
    constexpr std::string_view EarlierHdFolder = "hd7";
    /// <summary>The app's wide pieces of the fan campaigns' own pages' pixels.</summary>
    constexpr std::string_view OwnPieceFormat = "art/own/{}.png";

    /// <summary><paramref name="path"/> in the folder <paramref name="folder"/> beside it.</summary>
    std::string InFolder(std::string_view path, std::string_view folder)
    {
        const std::filesystem::path file(path);
        return (file.parent_path() / folder / file.filename()).generic_string();
    }

    uint32_t BigEndian(const std::vector<char>& bytes, size_t at)
    {
        uint32_t value = 0;

        for (size_t i = 0; i < sizeof(uint32_t); ++i)
        {
            value = (value << CHAR_BIT) | static_cast<uint8_t>(bytes[at + i]);
        }

        return value;
    }

    std::expected<SDL_Point, std::string> PngSize(const std::vector<char>& bytes, std::string_view path)
    {
        if (bytes.size() < PngHeaderBytes ||
            !std::equal(PngSignature.begin(), PngSignature.end(), bytes.begin(),
                        [](uint8_t want, char have) { return static_cast<uint8_t>(have) == want; }))
        {
            return std::unexpected(std::format("the menus' picture {} isn't a PNG", path));
        }

        return SDL_Point{static_cast<int>(BigEndian(bytes, PngWidthAt)),
                         static_cast<int>(BigEndian(bytes, PngWidthAt + sizeof(uint32_t)))};
    }

    /// <summary>A picture's pixels in RGBA8, premultiplied.</summary>
    struct MCPixels
    {
        int32_t Width = 0;
        int32_t Height = 0;
        std::vector<uint8_t> Rgba;
    };

    /// <summary>A PNG's pixels.</summary>
    std::expected<MCPixels, std::string> DecodePngPixels(const std::vector<char>& bytes, std::string_view path)
    {
        // The stream is the load's to close (SDL's closeio).
        SDL_IOStream* stream = SDL_IOFromConstMem(bytes.data(), bytes.size());
        MCSdlHandle<SDL_Surface> loaded(stream != nullptr ? SDL_LoadPNG_IO(stream, true) : nullptr);
        MCSdlHandle<SDL_Surface> rgba(loaded != nullptr ? SDL_ConvertSurface(loaded.get(), SDL_PIXELFORMAT_RGBA32)
                                                        : nullptr);
        loaded.reset();

        if (rgba == nullptr)
        {
            return std::unexpected(std::format("the menus' picture {} can't be read: {}", path, SDL_GetError()));
        }

        std::vector<uint8_t> pixels(static_cast<size_t>(rgba->w) * static_cast<size_t>(rgba->h) * PixelBytes);

        for (int y = 0; y < rgba->h; ++y)
        {
            const auto* row = static_cast<const uint8_t*>(rgba->pixels) + static_cast<ptrdiff_t>(y) * rgba->pitch;

            for (int x = 0; x < rgba->w; ++x)
            {
                const uint8_t* from = row + static_cast<size_t>(x) * PixelBytes;
                uint8_t* to = pixels.data() + (static_cast<size_t>(y) * static_cast<size_t>(rgba->w) + x) * PixelBytes;
                const uint32_t alpha = from[3];

                for (size_t c = 0; c < 3; ++c)
                {
                    to[c] = static_cast<uint8_t>((from[c] * alpha + Opaque / 2) / Opaque);
                }

                to[3] = from[3];
            }
        }

        return MCPixels{.Width = rgba->w, .Height = rgba->h, .Rgba = std::move(pixels)};
    }

    /// <summary>A PNG's picture, filtered when drawn at another size if <paramref name="smooth"/>.</summary>
    std::expected<std::shared_ptr<const MCUiTexture>, std::string> DecodePng(const std::vector<char>& bytes,
                                                                             std::string_view path, bool smooth = true)
    {
        std::expected<MCPixels, std::string> read = DecodePngPixels(bytes, path);

        if (!read)
        {
            return std::unexpected(read.error());
        }

        return MCRmlRecorder::MakeTexture(read->Width, read->Height, std::move(read->Rgba), smooth);
    }

    // Port-only: the labels painted into 1998's pictures and the fan campaigns' own (MCRmlRecorder::MCLabels), made by
    // tools/upscale's painted_labels.py: which picture, by its pixels' hash and its HD copy's colours' (a pack with
    // another copy keeps its labels as painted), and where each label and its two parts lie.
    constexpr std::string_view LabelsList = "art/labels/labels.json";
    constexpr std::string_view LabelsGround = "art/labels/ground.png";
    constexpr std::string_view LabelsLetters = "art/labels/letters.png";
    /// <summary>A label's numbers in the list: its box, what's laid under it, their places in the two pictures, its side.</summary>
    constexpr size_t LabelNumbers = 13;
    constexpr int HexBase = 16;

    struct MCLabelBook
    {
        struct MCEntry
        {
            uint64_t HdHash = 0;
            std::shared_ptr<const MCRmlRecorder::MCLabels> Labels;
        };

        std::unordered_map<uint64_t, MCEntry> Pictures;
    };

    std::optional<uint64_t> HexNumber(std::string_view text)
    {
        uint64_t number = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number, HexBase);
        return !text.empty() && error == std::errc() && end == text.data() + text.size() ? std::optional(number)
                                                                                         : std::nullopt;
    }

    /// <summary>Whether <paramref name="part"/> scaled lies in <paramref name="texture"/>.</summary>
    bool LiesIn(SDL_Point at, const SDL_Rect& part, int32_t scale, const MCUiTexture& texture)
    {
        const auto end = [scale](int start, int length)
        { return static_cast<int64_t>(start) + static_cast<int64_t>(length) * scale; };
        return part.w > 0 && part.h > 0 && at.x >= 0 && at.y >= 0 && end(at.x, part.w) <= texture.Width &&
               end(at.y, part.h) <= texture.Height;
    }

    /// <summary>The labels' list and pictures read, or why not; any thread.</summary>
    std::expected<MCLabelBook, std::string> ReadLabelBook(const MCRmlFiles& files)
    {
        const std::expected<std::vector<char>, std::string> list = files.ReadFile(LabelsList);
        const std::expected<std::vector<char>, std::string> groundBytes = files.ReadFile(LabelsGround);
        const std::expected<std::vector<char>, std::string> lettersBytes = files.ReadFile(LabelsLetters);

        for (const auto* bytes : {&list, &groundBytes, &lettersBytes})
        {
            if (!bytes->has_value())
            {
                return std::unexpected(bytes->error());
            }
        }

        const auto ground = DecodePng(*groundBytes, LabelsGround);
        const auto letters = DecodePng(*lettersBytes, LabelsLetters, false);

        if (!ground || !letters)
        {
            return std::unexpected(!ground ? ground.error() : letters.error());
        }

        const nlohmann::json read = nlohmann::json::parse(list->begin(), list->end(), nullptr, false);

        if (!read.is_object() || !read.contains("pictures") || !read["pictures"].is_object())
        {
            return std::unexpected(std::format("{} isn't the labels' list", LabelsList));
        }

        MCLabelBook book;

        for (const auto& [name, picture] : read["pictures"].items())
        {
            const auto wrong = [&name] { return std::unexpected(std::format("{}: {} is wrong", LabelsList, name)); };
            const std::optional<uint64_t> hash = HexNumber(name);

            if (!hash.has_value() || !picture.is_object() || !picture.contains("hd") || !picture["hd"].is_string() ||
                !picture.contains("scale") || !picture["scale"].is_number_integer() || !picture.contains("labels") ||
                !picture["labels"].is_array())
            {
                return wrong();
            }

            const std::optional<uint64_t> hd = HexNumber(picture["hd"].get<std::string>());
            MCRmlRecorder::MCLabels labels{
                .Ground = *ground, .Scale = picture["scale"].get<int32_t>(), .Letters = *letters, .Labels = {}};

            if (!hd.has_value() || labels.Scale <= 0)
            {
                return wrong();
            }

            for (const nlohmann::json& numbers : picture["labels"])
            {
                if (!numbers.is_array() || numbers.size() != LabelNumbers ||
                    !std::ranges::all_of(numbers, [](const nlohmann::json& at) { return at.is_number_integer(); }))
                {
                    return wrong();
                }

                std::array<int32_t, LabelNumbers> at{};
                std::ranges::transform(numbers, at.begin(), [](const nlohmann::json& n) { return n.get<int32_t>(); });
                const auto [x, y, width, height, underX, underY, underWidth, underHeight, groundX, groundY, lettersX,
                            lettersY, right] = at;
                const MCRmlRecorder::MCLabels::MCLabel label{.Box = {x, y, width, height},
                                                             .Under = {underX, underY, underWidth, underHeight},
                                                             .GroundAt = {groundX, groundY},
                                                             .LettersAt = {lettersX, lettersY},
                                                             .Right = right != 0};

                // What's drawn under a label covers all of the painted one.
                SDL_Rect both{};

                if (!LiesIn(label.GroundAt, label.Under, labels.Scale, **ground) ||
                    !LiesIn(label.LettersAt, label.Box, 1, **letters) ||
                    !SDL_GetRectUnion(&label.Under, &label.Box, &both) || !SDL_RectsEqual(&both, &label.Under))
                {
                    return wrong();
                }

                labels.Labels.push_back(label);
            }

            book.Pictures.emplace(
                *hash, MCLabelBook::MCEntry{*hd, std::make_shared<const MCRmlRecorder::MCLabels>(std::move(labels))});
        }

        return book;
    }

    /// <summary>
    /// The labels' book of <paramref name="files"/>, read the first time one is asked for; empty when it can't be (said
    /// once). Any thread: another asking meanwhile waits for it.
    /// </summary>
    std::shared_ptr<const MCLabelBook> LabelBook(const MCRmlFiles& files)
    {
        struct MCBooks
        {
            std::mutex Reading;
            std::map<std::filesystem::path, std::shared_ptr<const MCLabelBook>> Books;
        };

        // Never destroyed: a reader's thread may still be in it as the game ends.
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
        static auto* const books = new MCBooks();
        const std::scoped_lock lock(books->Reading);
        std::shared_ptr<const MCLabelBook>& book = books->Books[files.Folder()];

        if (book == nullptr)
        {
            std::expected<MCLabelBook, std::string> read = ReadLabelBook(files);

            if (!read)
            {
                SDL_Log("Menus: the pictures' labels stay as painted: %s", read.error().c_str());
            }

            book = std::make_shared<const MCLabelBook>(read ? std::move(*read) : MCLabelBook{});
        }

        return book;
    }

    /// <summary>
    /// The labels of the picture whose pixels hash to <paramref name="pictureHash"/>, when its HD copy
    /// (<paramref name="colors"/>, as the cache holds them) is the one they were made for; none otherwise. Any thread.
    /// </summary>
    std::shared_ptr<const MCRmlRecorder::MCLabels> LabelsFor(uint64_t pictureHash, std::span<const uint8_t> colors,
                                                             const MCRmlFiles& files)
    {
        const std::shared_ptr<const MCLabelBook> book = LabelBook(files);
        const auto found = book->Pictures.find(pictureHash);
        return found != book->Pictures.end() && XXH3_64bits(colors.data(), colors.size()) == found->second.HdHash
                   ? found->second.Labels
                   : nullptr;
    }

    /// <summary>
    /// The app's picture <paramref name="path"/>, its HD copy in its place when asked and there (the 1998 file's header
    /// alone read then, for its size); any thread.
    /// </summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> LoadAppArt(std::string_view path, bool hd,
                                                                   const MCRmlFiles& files)
    {
        const std::string hdPath = MCRmlArt::HdPath(path);
        const bool hdCopy = hd && files.Has(hdPath);
        std::expected<std::vector<char>, std::string> bytes =
            hdCopy ? files.ReadStart(path, PngHeaderBytes) : files.ReadFile(path);

        if (!bytes)
        {
            return std::unexpected(bytes.error());
        }

        const std::expected<SDL_Point, std::string> size = PngSize(*bytes, path);

        if (!size)
        {
            return std::unexpected(size.error());
        }

        if (hdCopy)
        {
            const std::expected<std::vector<char>, std::string> hdBytes = files.ReadFile(hdPath);
            std::expected<std::shared_ptr<const MCUiTexture>, std::string> texture =
                hdBytes ? DecodePng(*hdBytes, hdPath) : std::unexpected(hdBytes.error());

            if (texture)
            {
                return MCRmlRecorder::MCLoaded{.Texture = std::move(*texture), .Width = size->x, .Height = size->y};
            }

            SDL_Log("Menus: %s; the 1998 picture drawn instead", texture.error().c_str());
            // The 1998 picture drawn: read whole now.
            bytes = files.ReadFile(path);

            if (!bytes)
            {
                return std::unexpected(bytes.error());
            }
        }

        auto texture = DecodePng(*bytes, path, !IsMadeFrom1998(path));

        if (!texture)
        {
            return std::unexpected(texture.error());
        }

        return MCRmlRecorder::MCLoaded{.Texture = std::move(*texture), .Width = size->x, .Height = size->y};
    }

    /// <summary>
    /// Port-only: an HD piece's picture of <paramref name="piece"/>, a band's (its top past 0) with its first and last rows
    /// clear: the page under it shows there, whose own picture goes on past the band's edge and so is drawn between its two
    /// rows at a window's pixel lying on the edge, where a piece has but its own.
    /// </summary>
    std::shared_ptr<const MCUiTexture> PieceTexture(MCPixels piece, const MCRmlArt::MCWide& wide)
    {
        const size_t row = static_cast<size_t>(piece.Width) * PixelBytes;

        if (wide.Top > 0 && piece.Height > wide.Height && piece.Rgba.size() >= row * 2)
        {
            std::fill_n(piece.Rgba.begin(), row, uint8_t{0});
            std::fill_n(piece.Rgba.rbegin(), row, uint8_t{0});
        }

        return MCRmlRecorder::MakeTexture(piece.Width, piece.Height, std::move(piece.Rgba), true);
    }

    /// <summary>
    /// Port-only: the app's piece <paramref name="wide"/> names, of <paramref name="set"/> (a fan campaign's own page's,
    /// its pixels hashed to <paramref name="pageHash"/>, by its name among them); clear when the app has none. Pixels are
    /// drawn at another size as 1998's pictures are. Any thread.
    /// </summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> LoadAppPiece(const MCRmlArt::MCWide& wide, uint64_t pageHash,
                                                                     MCPieceSet set, const MCRmlFiles& files)
    {
        std::string path;

        switch (set)
        {
            case MCPieceSet::None:
                break;
            case MCPieceSet::Pixels:
                path = wide.AppPiece;
                break;
            case MCPieceSet::OwnPixels:
                path = MCRmlArt::OwnPiecePath(pageHash, wide.Top);
                break;
            case MCPieceSet::EarlierHd:
                path = MCRmlArt::EarlierHdPath(wide.AppPiece);
                break;
            case MCPieceSet::Hd:
                path = MCRmlArt::HdPath(wide.AppPiece);
                break;
        }

        // A band's end piece, and the bar's where today's strip lies over it, are of some sets alone.
        if (path.empty() || !files.Has(path))
        {
            return ClearPiece(wide);
        }

        const std::expected<std::vector<char>, std::string> bytes = files.ReadFile(path);

        if (!bytes)
        {
            return std::unexpected(bytes.error());
        }

        std::expected<MCPixels, std::string> piece = DecodePngPixels(*bytes, path);

        if (!piece)
        {
            return std::unexpected(piece.error());
        }

        const bool hd = set == MCPieceSet::EarlierHd || set == MCPieceSet::Hd;
        return MCRmlRecorder::MCLoaded{
            .Texture = hd ? PieceTexture(std::move(*piece), wide)
                          : MCRmlRecorder::MakeTexture(piece->Width, piece->Height, std::move(piece->Rgba), false),
            .Width = wide.Width,
            .Height = wide.Height};
    }

    /// <summary>
    /// Port-only (MCRmlArt::WideScheme): <paramref name="wide"/>'s piece for the page picture whose pixels hash to
    /// <paramref name="pageHash"/>: the pack's (<paramref name="found"/>: its <paramref name="shape"/> and
    /// <paramref name="colors"/>), else the app's of <paramref name="set"/> (PieceSetOf), else clear. Any thread.
    /// </summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> MakeWide(const MCRmlArt::MCWide& wide, uint64_t pageHash,
                                                                 bool found, const MCHdShape& shape,
                                                                 std::span<const uint8_t> colors, MCPieceSet set,
                                                                 const MCRmlFiles& files)
    {
        if (found)
        {
            if (std::vector<uint8_t> rgba = DecodedColors(shape, colors); !rgba.empty())
            {
                return MCRmlRecorder::MCLoaded{
                    .Texture =
                        PieceTexture({.Width = shape.Width, .Height = shape.Height, .Rgba = std::move(rgba)}, wide),
                    .Width = wide.Width,
                    .Height = wide.Height,
                };
            }

            SDL_Log("Menus: the pack's piece for %s's band at %d (page %s) doesn't make its size; the page's own drawn",
                    wide.Page.c_str(), wide.Top, MCHdArt::PictureName(pageHash).c_str());
        }

        return LoadAppPiece(wide, pageHash, set, files);
    }
}

namespace
{
    /// <summary>
    /// 1998's tile's outline: its size (a diagram's own block, a mech's or a vehicle's), a mech's locations and a
    /// vehicle's. 1998's tile drew a vehicle's block 11 pixels further right than a mech's, in a tile wider than the
    /// block; the outline is the block alone, so both are drawn at its left (at 11 a vehicle lost its right 11 columns).
    /// </summary>
    constexpr int32_t OutlineWidth = 0x19;
    constexpr int32_t OutlineHeight = 0x1e;
    constexpr int32_t MechLocations = MCRmlArt::MechOutlineLocations;
    constexpr int32_t VehicleLocations = MCRmlArt::VehicleOutlineLocations;
    /// <summary>The outline's ground (left transparent), and the colours the logistics screens show it in.</summary>
    constexpr uint8_t OutlineGround = 0xff;
    constexpr std::string_view LogisticsColors = "logart/lsrupm05";
    constexpr std::string_view MechKind = "mech";
    constexpr std::string_view VehicleKind = "vehicle";
    constexpr char Unhurt = '-';
    constexpr char NoLocation = 'x';
    constexpr char FirstFade = '0';

    /// <summary>
    /// Port-only: the logistics' colours the outlines are drawn in, kept once read (read ahead with a screen's
    /// pictures, MCRmlArt::ReadAhead), until the menus stop (MCRmlArt::Forget); any thread.
    /// </summary>
    struct MCOutlineColors
    {
        std::mutex Lock;
        std::optional<std::array<SDL_Color, ColorCount>> Colors;
    };

    MCOutlineColors& OutlineColors()
    {
        static MCOutlineColors colors;
        return colors;
    }

    void KeepOutlineColors(const std::array<SDL_Color, ColorCount>& colors)
    {
        MCOutlineColors& kept = OutlineColors();
        const std::scoped_lock lock(kept.Lock);
        kept.Colors = colors;
    }

    bool HasOutlineColors()
    {
        MCOutlineColors& kept = OutlineColors();
        const std::scoped_lock lock(kept.Lock);
        return kept.Colors.has_value();
    }

    /// <summary>The outlines' colours: kept, or read now (the game's thread's) and kept.</summary>
    std::expected<std::array<SDL_Color, ColorCount>, std::string> LogisticsOutlineColors()
    {
        {
            MCOutlineColors& kept = OutlineColors();
            const std::scoped_lock lock(kept.Lock);

            if (kept.Colors.has_value())
            {
                return *kept.Colors;
            }
        }

        std::expected<std::array<SDL_Color, ColorCount>, std::string> colors = MCRmlArt::Colors(LogisticsColors);

        if (colors)
        {
            KeepOutlineColors(*colors);
        }

        return colors;
    }

    char StateMark(std::optional<int32_t> state)
    {
        if (!state.has_value())
        {
            return NoLocation;
        }

        return *state < 0 ? Unhurt : static_cast<char>(FirstFade + *state);
    }

    /// <summary>A location's damage state (-1 unhurt) from its mark in a <c>unit:</c> source (StateMark's).</summary>
    int32_t MarkState(char mark)
    {
        return mark == Unhurt ? -1 : mark - FirstFade;
    }

    /// <summary>
    /// The icon shapes the outlines are drawn from: logistics', or in a mission the art it kept from logistics
    /// (MCMission::KeptLogisticsArt: the results' salvage and best pilot); none without either.
    /// </summary>
    std::shared_ptr<const MCLogisticsArtFiles> IconShapes()
    {
        if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr)
        {
            return {logistics, logistics.get()};
        }

        if (const std::shared_ptr<MCMission> mission = Mission();
            mission != nullptr && mission->KeptLogisticsArt != nullptr)
        {
            return {mission->KeptLogisticsArt, &mission->KeptLogisticsArt->Files};
        }

        return nullptr;
    }

    /// <summary>The share each channel gives a colour's brightness, as the draw shader's Corrected weighs them.</summary>
    using MCGpuChannels::Luma;
    constexpr float ByteMax = 255.0f;
    /// <summary>An HD frame's index picture: two bytes a 1998 pixel, its index and whether it has one.</summary>
    constexpr size_t IndexBytes = 2;
    constexpr uint8_t HasIndex = 255;

    /// <summary>The brightness of <paramref name="rgb"/>'s first three bytes, 0 to 1.</summary>
    float LumaOf(const uint8_t* rgb)
    {
        return (Luma[0] * rgb[0] + Luma[1] * rgb[1] + Luma[2] * rgb[2]) / ByteMax;
    }

    /// <summary>The least brightness a shade is divided by (one step of a byte).</summary>
    constexpr float LeastLuma = 1.0f / ByteMax;

    /// <summary>A damage state's shade: a 1998 shade's brightness (0 to 1) and the colour the state shows it in.</summary>
    struct MCRampStop
    {
        float Luma = 0.0f;
        std::array<float, 3> Rgb{};
    };

    /// <summary>
    /// The shades <paramref name="state"/> recolours a location to: one for each index of its frame's 1998 pixels
    /// (<paramref name="indices"/>, two bytes a pixel) that MCLogistics::DiagramColor changes, by that index's
    /// brightness, darkest first.
    /// </summary>
    std::vector<MCRampStop> StateRamp(std::span<const uint8_t> indices, int32_t state,
                                      const std::array<SDL_Color, ColorCount>& colors)
    {
        std::array<bool, ColorCount> seen{};
        std::vector<MCRampStop> ramp;

        for (size_t at = 0; at + 1 < indices.size(); at += IndexBytes)
        {
            const uint8_t index = indices[at];

            if (indices[at + 1] != HasIndex || seen[index])
            {
                continue;
            }

            seen[index] = true;

            if (const uint8_t shown = MCLogistics::DiagramColor(state, index); shown != index)
            {
                const SDL_Color& then = colors[index];
                const SDL_Color& now = colors[shown];
                const std::array<uint8_t, 3> thenRgb = {then.r, then.g, then.b};
                ramp.push_back(MCRampStop{.Luma = LumaOf(thenRgb.data()),
                                          .Rgb = {now.r / ByteMax, now.g / ByteMax, now.b / ByteMax}});
            }
        }

        std::ranges::sort(ramp, {}, &MCRampStop::Luma);
        return ramp;
    }

    /// <summary>
    /// What <paramref name="ramp"/> shows brightness <paramref name="luma"/> as: between two shades, their colours mixed
    /// by where it falls; past the darkest or brightest, that shade's colour scaled by the brightness. A shading that
    /// changes smoothly stays smooth (the user, 2 Dec: each 1998 pixel's own scale stepped the HD shading).
    /// </summary>
    std::array<float, 3> RampColor(std::span<const MCRampStop> ramp, float luma)
    {
        const auto scaled = [luma](const MCRampStop& stop)
        {
            const float by = luma / std::max(stop.Luma, LeastLuma);
            return std::array<float, 3>{std::clamp(stop.Rgb[0] * by, 0.0f, 1.0f),
                                        std::clamp(stop.Rgb[1] * by, 0.0f, 1.0f),
                                        std::clamp(stop.Rgb[2] * by, 0.0f, 1.0f)};
        };

        if (luma <= ramp.front().Luma)
        {
            return scaled(ramp.front());
        }

        if (luma >= ramp.back().Luma)
        {
            return scaled(ramp.back());
        }

        const auto brighter = std::ranges::upper_bound(ramp, luma, {}, &MCRampStop::Luma);
        const MCRampStop& high = *brighter;
        const MCRampStop& low = *std::prev(brighter);
        const float t = (luma - low.Luma) / std::max(high.Luma - low.Luma, LeastLuma);
        return {std::lerp(low.Rgb[0], high.Rgb[0], t), std::lerp(low.Rgb[1], high.Rgb[1], t),
                std::lerp(low.Rgb[2], high.Rgb[2], t)};
    }

    /// <summary>
    /// The index (two bytes) an HD frame's pixel (<paramref name="x"/>, <paramref name="y"/>) is recoloured by: its
    /// 1998 pixel's, or for an edge the 1998 shape didn't draw, the nearest drawn one beside it (the user, 2 Dec: the
    /// smoother HD edges kept their unhurt teal); none when none is.
    /// </summary>
    const uint8_t* IndexAt(std::span<const uint8_t> indices, int32_t across, int32_t down, int32_t scale, int32_t x,
                           int32_t y)
    {
        const int32_t column = x / scale;
        const int32_t row = y / scale;
        const uint8_t* nearest = nullptr;
        int32_t nearestDistance = std::numeric_limits<int32_t>::max();

        for (int32_t dy = -1; dy <= 1; ++dy)
        {
            for (int32_t dx = -1; dx <= 1; ++dx)
            {
                const int32_t atColumn = column + dx;
                const int32_t atRow = row + dy;

                if (atColumn < 0 || atRow < 0 || atColumn >= across || atRow >= down)
                {
                    continue;
                }

                const uint8_t* at = &indices[(static_cast<size_t>(atRow) * static_cast<size_t>(across) +
                                              static_cast<size_t>(atColumn)) *
                                             IndexBytes];

                // From the HD pixel's centre to the 1998 pixel's, in half HD pixels.
                const int32_t offX = (atColumn * 2 + 1) * scale - (x * 2 + 1);
                const int32_t offY = (atRow * 2 + 1) * scale - (y * 2 + 1);
                const int32_t distance = offX * offX + offY * offY;

                if (at[1] == HasIndex && distance < nearestDistance)
                {
                    nearest = at;
                    nearestDistance = distance;
                }
            }
        }

        return nearest;
    }

    /// <summary>
    /// Whether <paramref name="bounds"/>, a location's frame placed as 1998's tile places it, lies wholly outside the
    /// outline: 1998's diagram shows none of it (fifteen vehicles' fifth location, a 3x3 frame 101 pixels to the left,
    /// which a store's whole outline names), and the pack has no frame for it.
    /// </summary>
    bool OutsideOutline(const MCFrameBounds& bounds)
    {
        return bounds.MinX + bounds.Width <= 0.0f || bounds.MinY + bounds.Height <= 0.0f ||
               bounds.MinX >= static_cast<float>(OutlineWidth) || bounds.MinY >= static_cast<float>(OutlineHeight);
    }

    /// <summary>
    /// Port-only (the 12 v 12 playtest, 4 Dec: "the mauler diagram is off-center"): how far right of 1998's place the
    /// outline is drawn, in its pixels, so the columns its locations' frames cover sit in the middle of the block (half a
    /// pixel where they leave an odd number clear). 1998's shapes leave the Mauler 2 clear columns on its left and 4 on
    /// its right (two vehicles too), five 'Mechs and three vehicles half a column off, which the remade screens' wells
    /// show many times 1998's size. Its rows stay 1998's: every unit stands on one line. The same for every damage state.
    /// </summary>
    float CentringShift(std::span<const uint8_t> table, std::string_view states)
    {
        float left = static_cast<float>(OutlineWidth);
        float right = 0.0f;

        for (size_t location = 0; location < states.size(); ++location)
        {
            const MCFrameBounds bounds = MCShapeFrameBounds(table, static_cast<int32_t>(location));

            if (states[location] == NoLocation || bounds.Width <= 0.0f || OutsideOutline(bounds))
            {
                continue;
            }

            left = std::min(left, bounds.MinX);
            right = std::max(right, bounds.MinX + bounds.Width);
        }

        return left < right ? (static_cast<float>(OutlineWidth) - left - right) / 2.0f : 0.0f;
    }

    /// <summary>
    /// Port-only (round 16): the outline drawn from the pack's HD body diagrams (tools/upscale/body_diagrams.py, the
    /// icon shapes logistics ties to the pack), each location's frame where 1998's tile draws its shape,
    /// <paramref name="shift"/> pixels right (CentringShift), recoloured for its state: a pixel whose index (its own, or
    /// an edge's nearest, IndexAt) the state changes takes the state's shades by its own brightness (StateRamp,
    /// RampColor); none unless every location drawn has a frame (one outside the outline isn't drawn), all at one scale.
    /// The game's thread's.
    /// </summary>
    std::optional<MCRmlRecorder::MCLoaded> HdUnit(std::span<const uint8_t> table, std::string_view states, float shift,
                                                  const std::array<SDL_Color, ColorCount>& colors)
    {
        if (!MCHdArt::Active() || !MCHdArt::Attached(table))
        {
            return std::nullopt;
        }

        int32_t scale = 0;
        std::vector<uint8_t> drawn;

        for (size_t location = 0; location < states.size(); ++location)
        {
            const char mark = states[location];

            if (mark == NoLocation)
            {
                continue;
            }

            const int32_t frame = static_cast<int32_t>(location);
            const MCFrameBounds bounds = MCShapeFrameBounds(table, frame);

            if (OutsideOutline(bounds))
            {
                continue;
            }

            const std::shared_ptr<const MCHdArt::Frame> hd =
                MCHdArt::Find(table, frame, static_cast<int32_t>(bounds.Width), static_cast<int32_t>(bounds.Height));

            if (hd == nullptr || hd->Scale < 1 || (scale != 0 && hd->Scale != scale))
            {
                return std::nullopt;
            }

            if (scale == 0)
            {
                scale = hd->Scale;
                drawn.assign(static_cast<size_t>(OutlineWidth * scale) * static_cast<size_t>(OutlineHeight * scale) *
                                 PixelBytes,
                             0);
            }

            // Its colours now: the cache's may change with the next frame found.
            const std::vector<uint8_t> rgba =
                DecodedColors({hd->Width, hd->Height, scale, hd->Format}, MCHdArt::ColorsOf(*hd));
            const int32_t state = MarkState(mark);
            const bool recolor = state >= 0 && !MCAgShapeIsAlpha(table, frame);
            const int32_t across = hd->OriginalWidth();
            const int32_t down = hd->OriginalHeight();

            if (rgba.empty() ||
                (recolor && hd->Indices.size() <
                                static_cast<size_t>(across) * static_cast<size_t>(hd->OriginalHeight()) * IndexBytes))
            {
                return std::nullopt;
            }

            const std::vector<MCRampStop> ramp =
                recolor ? StateRamp(hd->Indices, state, colors) : std::vector<MCRampStop>{};
            // Placed as 1998's tile draws the shape, its box from the hot spot at the block's corner, then centred.
            const int32_t left = static_cast<int32_t>(std::lround((bounds.MinX + shift) * static_cast<float>(scale)));
            const int32_t top = static_cast<int32_t>(std::lround(bounds.MinY * static_cast<float>(scale)));

            for (int32_t y = 0; y < hd->Height; ++y)
            {
                for (int32_t x = 0; x < hd->Width; ++x)
                {
                    const int32_t toX = left + x;
                    const int32_t toY = top + y;
                    const uint8_t* from =
                        &rgba[(static_cast<size_t>(y) * static_cast<size_t>(hd->Width) + static_cast<size_t>(x)) *
                              PixelBytes];

                    if (toX < 0 || toY < 0 || toX >= OutlineWidth * scale || toY >= OutlineHeight * scale ||
                        from[3] == 0)
                    {
                        continue;
                    }

                    std::array<float, PixelBytes> color = {from[0] / ByteMax, from[1] / ByteMax, from[2] / ByteMax,
                                                           from[3] / ByteMax};

                    if (const uint8_t* index = ramp.empty() ? nullptr : IndexAt(hd->Indices, across, down, scale, x, y);
                        index != nullptr && MCLogistics::DiagramColor(state, index[0]) != index[0])
                    {
                        // Its own brightness: the frame's colours are premultiplied.
                        const std::array<float, 3> shown = RampColor(ramp, LumaOf(from) / color[3]);

                        for (size_t c = 0; c < shown.size(); ++c)
                        {
                            color[c] = shown[c] * color[3];
                        }
                    }

                    // Over what's drawn (premultiplied): a later location over an earlier, as the tile draws them.
                    uint8_t* to = &drawn[(static_cast<size_t>(toY) * static_cast<size_t>(OutlineWidth * scale) +
                                          static_cast<size_t>(toX)) *
                                         PixelBytes];

                    for (size_t c = 0; c < PixelBytes; ++c)
                    {
                        const float over = color[c] + to[c] / ByteMax * (1.0f - color[3]);
                        to[c] = static_cast<uint8_t>(std::lround(std::clamp(over, 0.0f, 1.0f) * ByteMax));
                    }
                }
            }
        }

        if (scale == 0)
        {
            return std::nullopt;
        }

        return MCRmlRecorder::MCLoaded{
            .Texture = MCRmlRecorder::MakeTexture(OutlineWidth * scale, OutlineHeight * scale, std::move(drawn), true),
            .Width = OutlineWidth,
            .Height = OutlineHeight,
        };
    }

    /// <summary>
    /// The outline a <c>unit:</c> source names, drawn as 1998's tile draws it, in the logistics' colours: from the pack's
    /// HD diagrams when it has them.
    /// </summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> LoadUnit(std::string_view source)
    {
        const std::string_view rest = source.substr(MCRmlArt::UnitScheme.size());
        const size_t kindEnd = rest.find('/');
        const size_t indexEnd = kindEnd == std::string_view::npos ? kindEnd : rest.find('/', kindEnd + 1);
        const std::shared_ptr<const MCLogisticsArtFiles> logistics = IconShapes();

        if (indexEnd == std::string_view::npos || logistics == nullptr)
        {
            return std::unexpected(std::format("'{}' isn't a unit's outline the logistics can draw", source));
        }

        const std::string_view kind = rest.substr(0, kindEnd);
        const std::string_view number = rest.substr(kindEnd + 1, indexEnd - kindEnd - 1);
        std::string_view states = rest.substr(indexEnd + 1);
        // Port-only (CLASSIC): where release 12's tile drew it, not centred; in 1998's pixels where it drew it in a
        // picture of its own.
        const std::string_view ending = states.substr(std::min(states.find('/'), states.size()));
        const bool as1998Pixels = ending == MCRmlArt::AsReleasedPixels;
        const bool asBattleCard = ending == MCRmlArt::AsBattleCard;
        const bool asReleased = as1998Pixels || asBattleCard || ending == MCRmlArt::AsReleased;
        std::string marks(states.substr(0, states.size() - (asReleased ? ending.size() : 0)));

        if (asBattleCard)
        {
            std::ranges::replace(marks, StateMark(MCLogistics::GoneState), StateMark(MCLogistics::CardGoneState));
        }

        states = marks;

        size_t index = 0;
        const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), index);
        const bool mech = kind == MechKind;
        const size_t shapes = mech ? logistics->MechIconShapes.size() : logistics->VehicleIconShapes.size();

        if (error != std::errc() || end != number.data() + number.size() || (!mech && kind != VehicleKind) ||
            index >= shapes || states.size() != static_cast<size_t>(mech ? MechLocations : VehicleLocations))
        {
            return std::unexpected(std::format("'{}' isn't a unit's outline the logistics can draw", source));
        }

        const std::span<const uint8_t> table =
            mech ? logistics->MechIconShapes[index].Bytes() : logistics->VehicleIconShapes[index].Bytes();
        const std::expected<std::array<SDL_Color, ColorCount>, std::string> colors = LogisticsOutlineColors();

        if (table.empty() || !colors)
        {
            return std::unexpected(std::format("the outline {} can't be drawn: {}", source,
                                               colors ? std::string("its shapes aren't loaded") : colors.error()));
        }

        const float shift = asReleased ? 0.0f : CentringShift(table, states);

        if (std::optional<MCRmlRecorder::MCLoaded> hd =
                as1998Pixels ? std::nullopt : HdUnit(table, states, shift, *colors);
            hd.has_value())
        {
            return std::move(*hd);
        }

        // 1998's pixels move by whole ones: half a pixel off stays.
        const auto across = static_cast<int32_t>(std::trunc(shift));
        MCLogPort port;
        port.Init(OutlineWidth, OutlineHeight);
        VfxPaneWipe(port.Frame(), OutlineGround);

        for (size_t location = 0; location < states.size(); ++location)
        {
            const char mark = states[location];

            if (mark == NoLocation)
            {
                continue;
            }

            const int32_t state = MarkState(mark);
            MCLogistics::DrawBodyLoc(table, static_cast<int32_t>(location), state, port, across, 0);
        }

        const std::span<const uint8_t> pixels = port.Pixels();
        std::vector<uint8_t> rgba(pixels.size() * PixelBytes);

        for (size_t i = 0; i < pixels.size(); ++i)
        {
            if (pixels[i] != OutlineGround)
            {
                const SDL_Color& color = (*colors)[pixels[i]];
                rgba[i * PixelBytes] = color.r;
                rgba[i * PixelBytes + 1] = color.g;
                rgba[i * PixelBytes + 2] = color.b;
                rgba[i * PixelBytes + 3] = Opaque;
            }
        }

        return MCRmlRecorder::MCLoaded{
            .Texture = MCRmlRecorder::MakeTexture(OutlineWidth, OutlineHeight, std::move(rgba), false),
            .Width = OutlineWidth,
            .Height = OutlineHeight,
        };
    }

    /// <summary>A <c>diagram:</c> source's parts: its shapes' file, its silhouette frame, its screen pixels a hundred MFD pixels.</summary>
    struct MCDiagramName
    {
        std::string File;
        int32_t Silhouette = 0;
        int32_t Scale = 0;
    };

    /// <summary>The smallest and largest scales a <c>diagram:</c> picture is made at (a hundredth of one to 16 screen pixels an MFD pixel).</summary>
    constexpr int32_t LeastDiagramScale = 1;
    constexpr int32_t MostDiagramScale = 1600;
    constexpr float HundredthsOfOne = 100.0f;
    /// <summary>The pixels left clear around each part in a <c>diagram:</c> picture, so smoothing never takes a neighbour's.</summary>
    constexpr int32_t DiagramGap = 2;
    /// <summary>The first side tried for a <c>diagram:</c> picture's packing, doubled while its parts don't fit.</summary>
    constexpr int32_t FirstDiagramSide = 256;
    constexpr int32_t MostDiagramSide = 8192;
    constexpr float MostCoverage = 255.0f;

    std::expected<MCDiagramName, std::string> ParseDiagram(std::string_view source)
    {
        const std::string_view rest = source.substr(MCRmlArt::DiagramScheme.size());
        const size_t fileEnd = rest.find('/');
        const size_t silhouetteEnd = fileEnd == std::string_view::npos ? fileEnd : rest.find('/', fileEnd + 1);
        MCDiagramName name;

        if (silhouetteEnd == std::string_view::npos)
        {
            return std::unexpected(std::format("'{}' isn't a part diagram's source", source));
        }

        name.File = std::string(rest.substr(0, fileEnd));
        const std::string_view silhouette = rest.substr(fileEnd + 1, silhouetteEnd - fileEnd - 1);
        const std::string_view scale = rest.substr(silhouetteEnd + 1);
        const auto silhouetteRead =
            std::from_chars(silhouette.data(), silhouette.data() + silhouette.size(), name.Silhouette);
        const auto scaleRead = std::from_chars(scale.data(), scale.data() + scale.size(), name.Scale);

        if (name.File.empty() || silhouetteRead.ec != std::errc{} || scaleRead.ec != std::errc{} ||
            name.Scale < LeastDiagramScale || name.Scale > MostDiagramScale)
        {
            return std::unexpected(std::format("'{}' isn't a part diagram's source", source));
        }

        return name;
    }

    /// <summary>
    /// The parts of the <c>diagram:</c> pictures made, by source (the game's thread reads them; readers make them), and
    /// the pack's sharp.hda their strokes are taken from (MCHdArt::SharpArchive, asked on the game's thread as one is
    /// asked for: NoteSharpArchive).
    /// </summary>
    struct MCDiagramsKept
    {
        std::mutex Lock;
        std::unordered_map<std::string, std::vector<MCRmlArt::MCDiagramPart>> Parts;
        size_t Made = 0;
        std::optional<std::filesystem::path> Sharp;
    };

    MCDiagramsKept& DiagramsKept()
    {
        static MCDiagramsKept kept;
        return kept;
    }

    /// <summary>The pack's sharp.hda as it is now, for the diagrams made next (the game's thread).</summary>
    void NoteSharpArchive()
    {
        std::optional<std::filesystem::path> sharp = MCHdArt::SharpArchive();
        MCDiagramsKept& kept = DiagramsKept();
        const std::scoped_lock lock(kept.Lock);
        kept.Sharp = std::move(sharp);
    }

    /// <summary>
    /// <paramref name="plane"/> (<paramref name="width"/> x <paramref name="height"/> shares of coverage) made
    /// <paramref name="outWidth"/> x <paramref name="outHeight"/> pixels, each the mean of the plane's pixels it covers:
    /// <paramref name="ratio"/> of them a pixel, the plane's first starting <paramref name="offsetX"/>,
    /// <paramref name="offsetY"/> of a pixel in (a box filter, so thin strokes keep their weight however small).
    /// </summary>
    std::vector<float> Shrink(std::span<const float> plane, int32_t width, int32_t height, float ratio, float offsetX,
                              float offsetY, int32_t outWidth, int32_t outHeight)
    {
        // One axis at a time: each out pixel's span of the plane's, its partly covered ends weighed by their share.
        const auto pass = [ratio](std::span<const float> in, int32_t inLength, int32_t lines, size_t inStep,
                                  size_t inLine, float offset, int32_t outLength, size_t outStep, size_t outLine,
                                  std::span<float> out)
        {
            for (int32_t o = 0; o < outLength; ++o)
            {
                const float from = (static_cast<float>(o) - offset) * ratio;
                const float to = from + ratio;
                const int32_t first = std::max(0, static_cast<int32_t>(std::floor(from)));
                const int32_t last = std::min(inLength, static_cast<int32_t>(std::ceil(to)));

                for (int32_t line = 0; line < lines; ++line)
                {
                    float sum = 0.0f;

                    for (int32_t i = first; i < last; ++i)
                    {
                        const float share =
                            std::min(to, static_cast<float>(i + 1)) - std::max(from, static_cast<float>(i));
                        sum += in[static_cast<size_t>(i) * inStep + static_cast<size_t>(line) * inLine] * share;
                    }

                    out[static_cast<size_t>(o) * outStep + static_cast<size_t>(line) * outLine] = sum / ratio;
                }
            }
        };

        const auto w = static_cast<size_t>(width);
        const auto ow = static_cast<size_t>(outWidth);
        std::vector<float> across(ow * static_cast<size_t>(height));
        pass(plane, width, height, 1, w, offsetX, outWidth, 1, ow, across);
        std::vector<float> out(ow * static_cast<size_t>(outHeight));
        pass(across, height, outWidth, ow, 1, offsetY, outHeight, ow, 1, out);
        return out;
    }

    /// <summary>A part of a <c>diagram:</c> picture made, before it's packed: its place and its coverage.</summary>
    struct MCDiagramMade
    {
        MCRmlArt::MCDiagramPart Part;
        std::vector<float> Coverage;
    };

    /// <summary>
    /// Frame <paramref name="frame"/> of the part diagram <paramref name="table"/> made for <paramref name="scale"/>
    /// screen pixels an MFD pixel: its outline as strokes (the pack's sharp.hda's <paramref name="sharp"/>, as CLASSIC's
    /// page takes them, else redrawn here), or filled when <paramref name="filled"/> (the silhouette); none when the
    /// table has no such frame or it draws nothing.
    /// </summary>
    std::optional<MCDiagramMade> MakeDiagramPart(std::span<const uint8_t> table, int32_t frame, bool filled,
                                                 std::span<const MCSharpLines::MCDrawnLoop> drawn, float scale,
                                                 const std::optional<std::filesystem::path>& sharp)
    {
        if (!MCVfxHasShape(table, frame))
        {
            return std::nullopt;
        }

        const std::optional<MCSharpPictures::MCLineArtCut> cut = MCSharpPictures::CutLineArt(table, frame, drawn);

        if (!cut.has_value())
        {
            return std::nullopt;
        }

        // The value its pixels have (one throughout a part diagram's frame: its outline's); the most common one if not.
        std::array<size_t, 256> counts{};

        for (const uint8_t value : cut->Art)
        {
            counts[value] += value != MCSharpText::NoInk ? 1 : 0;
        }

        const auto ink = static_cast<uint8_t>(std::distance(counts.begin(), std::ranges::max_element(counts)));

        if (counts[ink] == 0)
        {
            return std::nullopt;
        }

        // Its place as 1998's page draws it: from the parts' point, by its header, measured from the ground's corner.
        const std::span<const uint8_t> header = MCVfxShape(table, frame);
        const int32_t left = MCVfxRead32(header, 0x08) + MCTacmapLayout::DiagramPartsX - MCTacmapLayout::DiagramLeft;
        const int32_t top = MCVfxRead32(header, 0x0c) + MCTacmapLayout::DiagramPartsY - MCTacmapLayout::DiagramTop;
        const float x = static_cast<float>(left) * scale;
        const float y = static_cast<float>(top) * scale;
        const float offsetX = x - std::floor(x);
        const float offsetY = y - std::floor(y);
        const auto outWidth = static_cast<int32_t>(std::ceil(offsetX + static_cast<float>(cut->Columns) * scale));
        const auto outHeight = static_cast<int32_t>(std::ceil(offsetY + static_cast<float>(cut->Rows) * scale));

        // The silhouette filled as its pixels lie; an outline as the strokes a sharp screen draws it with.
        std::vector<float> plane;
        int32_t planeScale = 1;

        if (filled)
        {
            plane.reserve(cut->Art.size());
            std::ranges::transform(cut->Art, std::back_inserter(plane),
                                   [](uint8_t value) { return value != MCSharpText::NoInk ? 1.0f : 0.0f; });
        }
        else
        {
            planeScale = MCSharpText::Scale;
            std::optional<MCSharpPictures::MCMadePicture> packed =
                sharp.has_value() ? MCSharpPictures::PackPicture(*sharp, cut->Key, cut->Columns, cut->Rows)
                                  : std::nullopt;
            std::vector<uint8_t> strokes;

            if (packed.has_value())
            {
                strokes.resize(packed->RgbaBytes());
                packed->CopyRgbaTo(strokes);
            }
            else
            {
                strokes = MCSharpLines::Redraw(cut->Art, cut->Columns, cut->Columns, cut->Rows, drawn);
            }

            constexpr size_t CoverageAt = 1;
            constexpr size_t RgbaBytes = 4;
            plane.resize(strokes.size() / RgbaBytes);

            for (size_t i = 0; i < plane.size(); ++i)
            {
                plane[i] = static_cast<float>(strokes[i * RgbaBytes + CoverageAt]) / MostCoverage;
            }
        }

        MCDiagramMade made;
        made.Part = {.Frame = frame,
                     .Width = outWidth,
                     .Height = outHeight,
                     .Left = static_cast<int32_t>(std::floor(x)),
                     .Top = static_cast<int32_t>(std::floor(y)),
                     .Ink = ink};
        made.Coverage = Shrink(plane, cut->Columns * planeScale, cut->Rows * planeScale,
                               static_cast<float>(planeScale) / scale, offsetX, offsetY, outWidth, outHeight);
        return made;
    }

    /// <summary>
    /// The <c>diagram:</c> picture <paramref name="source"/> made from its shapes' file's <paramref name="bytes"/>: its
    /// parts packed (smol-atlas), each white in its coverage; their places kept (MCRmlArt::DiagramParts). Any thread.
    /// </summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> MakeDiagram(std::string_view source,
                                                                    std::span<const uint8_t> bytes)
    {
        const std::expected<MCDiagramName, std::string> name = ParseDiagram(source);

        if (!name)
        {
            return std::unexpected(name.error());
        }

        // A mech's repair shapes (mechrep##) have parts drawn by hand (the Atlas's eyes).
        constexpr std::string_view MechShapes = "mechrep";
        size_t mech = 0;
        const bool mechShapes =
            name->File.starts_with(MechShapes) &&
            std::from_chars(name->File.data() + MechShapes.size(), name->File.data() + name->File.size(), mech).ec ==
                std::errc{};
        const float scale = static_cast<float>(name->Scale) / HundredthsOfOne;
        std::optional<std::filesystem::path> sharp;

        {
            MCDiagramsKept& kept = DiagramsKept();
            const std::scoped_lock lock(kept.Lock);
            sharp = kept.Sharp;
        }

        std::vector<MCDiagramMade> parts;

        for (int32_t frame = 0; frame < VfxShapeCount(bytes); ++frame)
        {
            const std::vector<MCSharpLines::MCDrawnLoop> drawn =
                mechShapes ? MCLogistics::RepairShapesDrawn(mech, frame) : std::vector<MCSharpLines::MCDrawnLoop>{};

            if (std::optional<MCDiagramMade> made =
                    MakeDiagramPart(bytes, frame, frame == name->Silhouette, drawn, scale, sharp);
                made.has_value())
            {
                parts.push_back(std::move(*made));
            }
        }

        if (parts.empty())
        {
            return std::unexpected(std::format("the part diagram {} draws nothing", name->File));
        }

        // Packed, the side doubled until they fit.
        const auto destroy = [](smol_atlas_t* atlas) { sma_atlas_destroy(atlas); };
        std::unique_ptr<smol_atlas_t, decltype(destroy)> atlas(sma_atlas_create(FirstDiagramSide, FirstDiagramSide),
                                                               destroy);
        bool packed = false;

        for (int32_t side = FirstDiagramSide; !packed && side <= MostDiagramSide; side *= 2)
        {
            sma_atlas_clear(atlas.get(), side, side);
            packed = true;

            for (MCDiagramMade& part : parts)
            {
                const smol_atlas_item_t* const item =
                    sma_item_add(atlas.get(), part.Part.Width + DiagramGap, part.Part.Height + DiagramGap);

                if (item == nullptr)
                {
                    packed = false;
                    break;
                }

                part.Part.X = sma_item_x(item);
                part.Part.Y = sma_item_y(item);
            }
        }

        if (!packed)
        {
            return std::unexpected(std::format("the part diagram {} doesn't fit a picture", name->File));
        }

        // The picture only as tall and wide as its parts reach.
        int32_t width = 1;
        int32_t height = 1;

        for (const MCDiagramMade& part : parts)
        {
            width = std::max(width, part.Part.X + part.Part.Width);
            height = std::max(height, part.Part.Y + part.Part.Height);
        }

        constexpr size_t RgbaBytes = 4;
        std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * RgbaBytes);
        std::vector<MCRmlArt::MCDiagramPart> places;

        for (const MCDiagramMade& part : parts)
        {
            for (int32_t row = 0; row < part.Part.Height; ++row)
            {
                for (int32_t column = 0; column < part.Part.Width; ++column)
                {
                    const float coverage =
                        std::clamp(part.Coverage[static_cast<size_t>(row) * static_cast<size_t>(part.Part.Width) +
                                                 static_cast<size_t>(column)],
                                   0.0f, 1.0f);
                    const auto value = static_cast<uint8_t>(std::lround(coverage * MostCoverage));
                    const size_t at = ((static_cast<size_t>(part.Part.Y + row) * static_cast<size_t>(width)) +
                                       static_cast<size_t>(part.Part.X + column)) *
                                      RgbaBytes;
                    std::fill_n(pixels.begin() + static_cast<std::ptrdiff_t>(at), RgbaBytes, value);
                }
            }

            places.push_back(part.Part);
        }

        {
            MCDiagramsKept& kept = DiagramsKept();
            const std::scoped_lock lock(kept.Lock);
            kept.Parts.insert_or_assign(std::string(source), std::move(places));
            ++kept.Made;
        }

        return MCRmlRecorder::MCLoaded{
            .Texture = MCRmlRecorder::MakeTexture(width, height, std::move(pixels), true),
            .Width = width,
            .Height = height,
        };
    }

    /// <summary>The shapes' file a <c>diagram:</c> source names, as the art's other files are found.</summary>
    std::expected<std::string, std::string> DiagramFile(std::string_view source)
    {
        const std::expected<MCDiagramName, std::string> name = ParseDiagram(source);
        return name ? ArtFile(name->File, ".shp") : std::unexpected(name.error());
    }
}

namespace
{
    /// <summary>Port-only (CLASSIC): the 'Mechs' repair shapes (<c>mechrep##.shp</c>).</summary>
    constexpr int32_t RepairShapeFiles = 24;
    constexpr std::string_view RepairShapesFormat = "mechrep{:02}";
    constexpr std::string_view ShapesExtension = ".shp";

    /// <summary>The diagram's block (release 12's PaintDiagram's), and its structure's and armour's first frames.</summary>
    constexpr int32_t DiagramWidth = 0x4b;
    constexpr int32_t DiagramHeight = 100;
    constexpr int32_t StructureFrames = 0xb;
    constexpr int32_t ArmourFrames = 0;
    constexpr int32_t Shades = static_cast<int32_t>(MCRmlArt::ClassicArmourShades.size());

    /// <summary>
    /// Release 12's shade tables (MCLogistics' ShapeLookaside): each draws one colour of a frame, the structure's or the
    /// armour's, in its shade's colour (0 destroyed, then from whole to nearly gone), and leaves the rest out.
    /// </summary>
    struct MCShadePass
    {
        int32_t FirstFrame = 0;
        uint8_t Drawn = 0;
        std::array<uint8_t, Shades> Colours{};
    };

    constexpr std::array<MCShadePass, 2> ShadePasses = {{
        {.FirstFrame = StructureFrames, .Drawn = 0xe6, .Colours = {0x13, 0xe6, 0xf1, 0xf4, 0xed}},
        {.FirstFrame = ArmourFrames, .Drawn = MCRmlArt::ClassicArmourDrawn, .Colours = MCRmlArt::ClassicArmourShades},
    }};

    /// <summary>
    /// The repair shape file <paramref name="name"/> (<c>mechrep00</c>, <c>vr103</c>), empty when missing: read at its
    /// first use and kept while the game reads the same files, as a fan campaign may have its own. The game's thread's;
    /// what it gives stays till the next call.
    /// </summary>
    std::span<const uint8_t> RepairShapes(const std::string& name)
    {
        static MCKeptReads<std::string, std::vector<uint8_t>> kept;
        return kept.Of(name,
                       [&name]
                       {
                           const std::string path = GamePath(ArtPath, name, ShapesExtension);
                           std::expected<std::vector<uint8_t>, std::string> shapes = ReadGameBytes(path);

                           if (!shapes)
                           {
                               SDL_Log("CLASSIC: the repair shapes can't be read: %s", shapes.error().c_str());
                           }

                           return std::move(shapes).value_or(std::vector<uint8_t>());
                       });
    }

    /// <summary>
    /// A CLASSIC repair picture (a diagram, repair shapes) drawn <see cref="Scale"/> times 1998's size, premultiplied, each
    /// colour over what's drawn as a later frame drew over an earlier.
    /// </summary>
    struct MCScaledDrawing
    {
        int32_t Scale = 1;
        int32_t Width = 0;
        int32_t Height = 0;
        std::vector<uint8_t> Pixels;

        MCScaledDrawing(int32_t scale, int32_t width, int32_t height)
            : Scale(scale)
            , Width(width * scale)
            , Height(height * scale)
            , Pixels(static_cast<size_t>(Width) * static_cast<size_t>(Height) * PixelBytes, 0)
        {
        }

        /// <summary><paramref name="colour"/> at the drawing's pixel (x, y), covering <paramref name="coverage"/> of 255.</summary>
        void Put(int32_t x, int32_t y, const SDL_Color& colour, uint8_t coverage)
        {
            if (x < 0 || y < 0 || x >= Width || y >= Height || coverage == 0)
            {
                return;
            }

            uint8_t* to =
                &Pixels[(static_cast<size_t>(y) * static_cast<size_t>(Width) + static_cast<size_t>(x)) * PixelBytes];
            const float alpha = coverage / ByteMax;
            const std::array<float, PixelBytes> over = {colour.r / ByteMax * alpha, colour.g / ByteMax * alpha,
                                                        colour.b / ByteMax * alpha, alpha};

            for (size_t c = 0; c < PixelBytes; ++c)
            {
                const float mixed = over[c] + to[c] / ByteMax * (1.0f - alpha);
                to[c] = static_cast<uint8_t>(std::lround(std::clamp(mixed, 0.0f, 1.0f) * ByteMax));
            }
        }

        /// <summary>
        /// <paramref name="table"/>'s <paramref name="frame"/> as release 12 redrew its line art on a sharp screen
        /// (MCSharpLines, at the drawing's scale), where 1998 drew it (its hot spot at the picture's top left): each
        /// redrawn texel keeps the byte of the art pixel nearest it, shown in <paramref name="colourOf"/>'s colour for
        /// that byte (none: left out).
        /// </summary>
        void Strokes(std::span<const uint8_t> table, int32_t frame,
                     std::span<const MCSharpLines::MCDrawnLoop> handDrawn,
                     const std::function<std::optional<SDL_Color>(uint8_t)>& colourOf)
        {
            const std::optional<MCSharpPictures::MCLineArtCut> cut =
                MCSharpPictures::CutLineArt(table, frame, handDrawn);

            if (!cut.has_value())
            {
                return;
            }

            const MCFrameBounds bounds = MCShapeFrameBounds(table, frame);
            const auto left = static_cast<int32_t>(bounds.MinX) * Scale;
            const auto top = static_cast<int32_t>(bounds.MinY) * Scale;
            const std::vector<uint8_t> strokes =
                MCSharpLines::Redraw(cut->Art, cut->Columns, cut->Columns, cut->Rows, handDrawn);
            const int32_t across = cut->Columns * Scale;

            for (int32_t y = 0; y < cut->Rows * Scale; ++y)
            {
                for (int32_t x = 0; x < across; ++x)
                {
                    const uint8_t* texel =
                        &strokes[(static_cast<size_t>(y) * static_cast<size_t>(across) + static_cast<size_t>(x)) *
                                 PixelBytes];

                    if (const std::optional<SDL_Color> colour = colourOf(texel[0]); colour.has_value())
                    {
                        Put(left + x, top + y, *colour, texel[1]);
                    }
                }
            }
        }

        MCRmlRecorder::MCLoaded Loaded(int32_t width, int32_t height)
        {
            return MCRmlRecorder::MCLoaded{
                .Texture = MCRmlRecorder::MakeTexture(Width, Height, std::move(Pixels), true),
                .Width = width,
                .Height = height,
            };
        }
    };

    /// <summary>
    /// A <c>classic-diagram:</c> source's diagram (MCRmlArt::ClassicDiagramScheme): release 12's PaintDiagram's frames in
    /// its order, each in its shade, at 1998's pixels, or <paramref name="sharp"/> as its line art's smooth strokes.
    /// </summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> LoadClassicDiagram(
        std::string_view source, bool sharp, std::optional<std::span<const uint8_t>> given = std::nullopt)
    {
        std::string_view rest = source.substr(MCRmlArt::ClassicDiagramScheme.size());
        const size_t slash = rest.find('/');
        int32_t mech = -1;
        const std::string_view number = rest.substr(0, slash);
        const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), mech);
        const std::string_view shades = slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
        const auto isShade = [](char c) { return c >= '0' && c < '0' + Shades; };

        if (error != std::errc() || end != number.data() + number.size() || mech < 0 || mech >= RepairShapeFiles ||
            shades.size() != 2 * MCRmlArt::ClassicDiagramLocations || !std::ranges::all_of(shades, isShade))
        {
            return std::unexpected(std::format("'{}' isn't a diagram release 12 drew", source));
        }

        const std::span<const uint8_t> table =
            given.has_value() ? *given : RepairShapes(std::format(RepairShapesFormat, mech));
        const std::expected<std::array<SDL_Color, ColorCount>, std::string> colors = LogisticsOutlineColors();

        if (table.empty() || !colors)
        {
            return std::unexpected(std::format("the diagram {} can't be drawn: {}", source,
                                               colors ? std::string("its shapes can't be read") : colors.error()));
        }

        MCScaledDrawing drawing(sharp ? MCSharpText::Scale : 1, DiagramWidth, DiagramHeight);

        for (size_t pass = 0; pass < ShadePasses.size(); ++pass)
        {
            const MCShadePass& shading = ShadePasses[pass];

            for (int32_t shade = 0; shade < Shades; ++shade)
            {
                for (size_t location = 0; location < MCRmlArt::ClassicDiagramLocations; ++location)
                {
                    if (shades[pass * MCRmlArt::ClassicDiagramLocations + location] - '0' != shade)
                    {
                        continue;
                    }

                    const int32_t frame = shading.FirstFrame + static_cast<int32_t>(location);
                    const SDL_Color& colour = (*colors)[shading.Colours[static_cast<size_t>(shade)]];

                    if (sharp)
                    {
                        // Only the shaded colour's strokes.
                        drawing.Strokes(
                            table, frame, MCLogistics::RepairShapesDrawn(static_cast<size_t>(mech), frame),
                            [&shading, &colour](uint8_t byte)
                            { return byte == shading.Drawn ? std::optional<SDL_Color>(colour) : std::nullopt; });
                        continue;
                    }

                    const std::optional<MCSharpPictures::MCLineArtCut> cut =
                        MCSharpPictures::CutLineArt(table, frame, {});

                    if (!cut.has_value())
                    {
                        continue;
                    }

                    const MCFrameBounds bounds = MCShapeFrameBounds(table, frame);

                    for (int32_t y = 0; y < cut->Rows; ++y)
                    {
                        for (int32_t x = 0; x < cut->Columns; ++x)
                        {
                            if (cut->Art[static_cast<size_t>(y * cut->Columns + x)] == shading.Drawn)
                            {
                                drawing.Put(static_cast<int32_t>(bounds.MinX) + x,
                                            static_cast<int32_t>(bounds.MinY) + y, colour, Opaque);
                            }
                        }
                    }
                }
            }
        }

        return drawing.Loaded(DiagramWidth, DiagramHeight);
    }

    /// <summary>The repair shape files a <c>classic-shapes:</c> source may name: a 'Mech's, then a vehicle's.</summary>
    constexpr std::array<std::string_view, 2> ShapeFilePrefixes = {"mechrep", "vr1"};
    constexpr size_t ShapeFileDigits = 2;
    /// <summary>A <c>classic-shapes:</c> source's drawn colours: every pixel, or one palette entry's in hex.</summary>
    constexpr std::string_view EveryPixel = "all";

    /// <summary>
    /// A <c>classic-shapes:</c> source's picture (MCRmlArt::ClassicShapesScheme): its frames in order, their hot spot at
    /// the picture's top left, every pixel or one palette entry's, at 1998's pixels, or <paramref name="sharp"/> as their
    /// line art's smooth strokes (release 12 redrew every frame of the repair shapes so on a sharp screen).
    /// </summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> LoadClassicShapes(
        std::string_view source, bool sharp, std::optional<std::span<const uint8_t>> given = std::nullopt)
    {
        const std::string_view rest = source.substr(MCRmlArt::ClassicShapesScheme.size());
        const size_t fileEnd = rest.find('/');
        const size_t framesEnd = fileEnd == std::string_view::npos ? fileEnd : rest.find('/', fileEnd + 1);
        const auto refused = [source]
        { return std::unexpected(std::format("'{}' isn't shapes release 12 drew", source)); };

        if (framesEnd == std::string_view::npos)
        {
            return refused();
        }

        const std::string_view file = rest.substr(0, fileEnd);
        const auto named = [file](std::string_view prefix)
        {
            return file.size() == prefix.size() + ShapeFileDigits && file.starts_with(prefix) &&
                   std::ranges::all_of(file.substr(prefix.size()), [](char c) { return c >= '0' && c <= '9'; });
        };

        if (std::ranges::none_of(ShapeFilePrefixes, named))
        {
            return refused();
        }

        const std::string_view drawnText = rest.substr(framesEnd + 1);
        std::optional<uint8_t> drawn;

        if (drawnText != EveryPixel)
        {
            uint32_t entry = 0;
            const auto [end, error] =
                std::from_chars(drawnText.data(), drawnText.data() + drawnText.size(), entry, HexBase);

            if (error != std::errc() || end != drawnText.data() + drawnText.size() || entry > UINT8_MAX)
            {
                return refused();
            }

            drawn = static_cast<uint8_t>(entry);
        }

        // Each frame, and the palette entry it's shown in instead of its own (<frame>:<hex>).
        std::vector<std::pair<int32_t, std::optional<uint8_t>>> frames;

        for (std::string_view list = rest.substr(fileEnd + 1, framesEnd - fileEnd - 1); !list.empty();)
        {
            const size_t comma = list.find(',');
            const std::string_view item = list.substr(0, comma);
            const size_t colon = item.find(':');
            const std::string_view number = item.substr(0, colon);
            int32_t frame = -1;
            const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), frame);

            if (error != std::errc() || end != number.data() + number.size() || frame < 0)
            {
                return refused();
            }

            std::optional<uint8_t> shownAs;

            if (colon != std::string_view::npos)
            {
                const std::string_view hex = item.substr(colon + 1);
                uint32_t entry = 0;
                const auto [hexEnd, hexError] = std::from_chars(hex.data(), hex.data() + hex.size(), entry, HexBase);

                if (hexError != std::errc() || hexEnd != hex.data() + hex.size() || entry > UINT8_MAX)
                {
                    return refused();
                }

                shownAs = static_cast<uint8_t>(entry);
            }

            frames.emplace_back(frame, shownAs);
            list = comma == std::string_view::npos ? std::string_view() : list.substr(comma + 1);
        }

        const std::span<const uint8_t> table = given.has_value() ? *given : RepairShapes(std::string(file));
        const std::expected<std::array<SDL_Color, ColorCount>, std::string> colors = LogisticsOutlineColors();

        if (table.empty() || !colors)
        {
            return std::unexpected(std::format("the shapes {} can't be drawn: {}", source,
                                               colors ? std::string("their file can't be read") : colors.error()));
        }

        // The Atlas's skull: its eyes drawn by hand, as release 12 redrew them (a 'Mech's shapes only).
        std::optional<size_t> mech;

        if (named(ShapeFilePrefixes[0]))
        {
            size_t number = 0;

            if (const auto [end, error] =
                    std::from_chars(file.data() + ShapeFilePrefixes[0].size(), file.data() + file.size(), number);
                error == std::errc())
            {
                mech = number;
            }
        }

        MCScaledDrawing drawing(sharp ? MCSharpText::Scale : 1, DiagramWidth, DiagramHeight);

        for (const auto& [frame, shownAs] : frames)
        {
            if (frame >= VfxShapeCount(table))
            {
                continue;
            }

            const auto colourOf = [&](uint8_t colour) -> std::optional<SDL_Color>
            {
                if (drawn.has_value() && colour != *drawn)
                {
                    return std::nullopt;
                }

                return (*colors)[shownAs.value_or(colour)];
            };

            if (sharp)
            {
                drawing.Strokes(table, frame,
                                mech.has_value() ? MCLogistics::RepairShapesDrawn(*mech, frame)
                                                 : std::vector<MCSharpLines::MCDrawnLoop>{},
                                colourOf);
                continue;
            }

            VfxShapeVisit(table, frame,
                          [&](int32_t x, int32_t y, uint8_t colour)
                          {
                              if (const std::optional<SDL_Color> shown = colourOf(colour); shown.has_value())
                              {
                                  drawing.Put(x, y, *shown, Opaque);
                              }
                          });
        }

        return drawing.Loaded(DiagramWidth, DiagramHeight);
    }
}

namespace
{
    /// <summary>
    /// Port-only (CLASSIC): the repair shapes' file a <c>classic-diagram:</c> or <c>classic-shapes:</c> source draws
    /// from, which the menus' readers read ahead (LoadClassicDiagram's and LoadClassicShapes's when it's read).
    /// </summary>
    std::expected<std::string, std::string> ClassicDrawingFile(std::string_view source)
    {
        const bool diagram = source.starts_with(MCRmlArt::ClassicDiagramScheme);
        const std::string_view rest =
            source.substr(diagram ? MCRmlArt::ClassicDiagramScheme.size() : MCRmlArt::ClassicShapesScheme.size());
        const std::string_view name = rest.substr(0, rest.find('/'));

        if (!diagram)
        {
            return ArtFile(name, ShapesExtension);
        }

        int32_t mech = -1;

        if (const auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), mech);
            error != std::errc() || end != name.data() + name.size() || mech < 0 || mech >= RepairShapeFiles)
        {
            return std::unexpected(std::format("'{}' isn't a diagram release 12 drew", source));
        }

        return ArtFile(std::format(RepairShapesFormat, mech), ShapesExtension);
    }

    /// <summary>
    /// A <c>classic-diagram:</c> or <c>classic-shapes:</c> source's picture drawn from its file's bytes
    /// <paramref name="table"/> (read ahead), as <paramref name="sharp"/> says; any thread, the outlines' colours kept.
    /// </summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> DrawClassic(std::string_view source, bool sharp,
                                                                    std::span<const uint8_t> table)
    {
        return source.starts_with(MCRmlArt::ClassicDiagramScheme) ? LoadClassicDiagram(source, sharp, table)
                                                                  : LoadClassicShapes(source, sharp, table);
    }
}

/// <summary>
/// A picture read ahead: its source and how it's read, and where its read has got to, which the readers and the game's
/// thread take in turn (<see cref="MCStep"/>), under its lock.
/// </summary>
struct MCRmlArt::MCPicturesAhead::MCPart
{
    /// <summary>
    /// The app's art (a PNG, its HD copy beside it), the game's (a TGA, its HD copy the pack's), or the outlines'
    /// colours.
    /// </summary>
    enum class MCKind : uint8_t
    {
        App,
        Game,
        OutlineColors,
        /// <summary>A <c>diagram:</c> picture: its shapes' file read, then made (MakeDiagram).</summary>
        Diagram,
        /// <summary>
        /// Port-only (CLASSIC): a <c>classic-diagram:</c> or <c>classic-shapes:</c> picture: its shapes' file read, then
        /// drawn on a reader once the outlines' colours are in (DrawClassic).
        /// </summary>
        ClassicDrawing,
    };

    /// <summary>
    /// Where the read has got to: its file read on a reader; read, the game's thread's (its HD copy asked of HD art's
    /// readers, then found); made on a reader (decoded, keyed); made.
    /// </summary>
    enum class MCStep : uint8_t
    {
        Reading,
        Read,
        Making,
        Made,
    };

    std::string Source;
    /// <summary>
    /// Its key among the pictures read ahead and drawn (KeyOf: the source with the art it's read for).
    /// </summary>
    std::string Key;
    bool Hd = false;
    MCKind Kind = MCKind::App;
    /// <summary>The app's art's folder (the menus' files', MCRmlFiles::Folder).</summary>
    std::filesystem::path Folder;
    /// <summary>
    /// The game's art's file, and its bytes when the pack has them (MCShapeFile's copy, PackShapeFile).
    /// </summary>
    std::string GamePath;
    std::optional<std::vector<uint8_t>> PackBytes;
    /// <summary>The game whose files it is read from (their archives, open while it lives).</summary>
    std::shared_ptr<MCGameContext> Context;
    /// <summary>Port-only: the reader of a campaign's data not in play it's read from instead (InCampaign's paths).</summary>
    std::shared_ptr<MCFanCampaign::MCReader> Reader;
    /// <summary>
    /// Whether HD art's guard is told of the game's file read (MCShapeFile notes its reads so), once read.
    /// </summary>
    bool GuardsRead = false;
    /// <summary>
    /// Taken by whoever runs the reader's step (a reader, or the game's thread finishing it); set to drop it.
    /// </summary>
    std::atomic<bool> Claimed = false;
    /// <summary>
    /// The read-ahead batches holding it (the game's thread only): a part one batch is reading is shared by the next
    /// that wants it, and dropped when the last lets go (the WIP 16 review).
    /// </summary>
    int Batches = 0;

    std::mutex Lock;
    std::condition_variable Changed;
    MCStep Step = MCStep::Reading;
    /// <summary>
    /// The file left to the game's thread (MCFilesAhead::ReadOnAnyThread can't: a test's, a file the game put).
    /// </summary>
    bool ReadHere = false;
    bool ReadOriginal = false;
    /// <summary>The game's art read: the picture, and its pixels' hash (the pack's name for its HD copy).</summary>
    MCArtPicture Picture;
    uint64_t Hash = 0;
    /// <summary>A CLASSIC drawing's shapes file, read (until it's drawn).</summary>
    std::vector<uint8_t> Shapes;
    /// <summary>The game's thread's: the HD copy asked for, when, and its colours found.</summary>
    bool Asked = false;
    std::chrono::steady_clock::time_point AskedAt;
    std::optional<MCHdShape> Shape;
    std::vector<uint8_t> HdColors;
    /// <summary>A wide page's piece: the app's set that goes over the page as it's drawn (PieceSetOf).</summary>
    MCPieceSet AppSet = MCPieceSet::None;
    /// <summary>What Load gives for it, once made (none for the outlines' colours).</summary>
    std::optional<std::expected<MCRmlRecorder::MCLoaded, std::string>> Result;
};

namespace
{
    using MCPart = MCRmlArt::MCPicturesAhead::MCPart;

    /// <summary>
    /// The longest a picture waits on HD art's readers for its HD copy before its read is left to FindPicture (readers
    /// held, or busy with a large read): its screen shows then.
    /// </summary>
    constexpr std::chrono::milliseconds MostHdWait{2000};
    /// <summary>
    /// RmlUi's names (SourcesOf): an img and its attributes; a tile left out (DecoratorTiled); a raw source.
    /// </summary>
    constexpr std::string_view ImageTag = "img";
    constexpr std::string_view SpriteAttribute = "sprite";
    constexpr std::string_view SourceAttribute = "src";
    constexpr std::string_view ListTemplateAttribute = "data-for";
    constexpr std::string_view NoTile = "auto";
    constexpr char RawSource = '?';
    /// <summary>KeyOf's marks of the art a picture is read for.</summary>
    constexpr std::string_view HdKey = "hd|";
    constexpr std::string_view OriginalKey = "1998|";

    /// <summary>Threads running work in turn: the menus' readers.</summary>
    class MCArtReaders
    {
    public:
        MCArtReaders() = default;

        ~MCArtReaders()
        {
            {
                const std::scoped_lock lock(_Lock);
                _Stopping = true;
                _Queue.clear();
            }

            _Changed.notify_all();
            _Threads.clear();
        }

        MCArtReaders(const MCArtReaders&) = delete;
        MCArtReaders& operator=(const MCArtReaders&) = delete;

        /// <summary>Runs <paramref name="work"/> on a reader (started at the first).</summary>
        void Run(std::function<void()> work)
        {
            {
                const std::scoped_lock lock(_Lock);

                while (_Threads.size() < MCRmlArt::MenusReaders)
                {
                    _Threads.emplace_back([this] { Serve(); });
                }

                _Queue.push_back(std::move(work));
            }

            _Changed.notify_one();
        }

        /// <summary>Waits until the readers have nothing to do: none queued, none running.</summary>
        void Settle()
        {
            std::unique_lock lock(_Lock);
            _Idle.wait(lock, [this] { return _Stopping || (_Queue.empty() && _Running == 0); });
        }

    private:
        void Serve()
        {
            for (;;)
            {
                std::function<void()> work;

                {
                    std::unique_lock lock(_Lock);
                    _Changed.wait(lock, [this] { return _Stopping || !_Queue.empty(); });

                    if (_Stopping)
                    {
                        return;
                    }

                    work = std::move(_Queue.front());
                    _Queue.pop_front();
                    _Running++;
                }

                work();

                {
                    const std::scoped_lock lock(_Lock);
                    _Running--;
                }

                _Idle.notify_all();
            }
        }

        std::mutex _Lock;
        std::condition_variable _Changed;
        /// <summary>Told as a reader finishes its work (<see cref="Settle"/> waits on it).</summary>
        std::condition_variable _Idle;
        std::deque<std::function<void()>> _Queue;
        /// <summary>The works running now.</summary>
        size_t _Running = 0;
        bool _Stopping = false;
        std::vector<std::jthread> _Threads;
    };

    MCArtReaders& Readers()
    {
        static MCArtReaders readers;
        return readers;
    }

    /// <summary>
    /// The game's thread's record of the pictures: those being read ahead (by KeyOf), those RmlUi was given since it
    /// last let go of them all (it asks for each once), and the outlines' colours' read.
    /// </summary>
    struct MCAheadState
    {
        std::map<std::string, std::weak_ptr<MCPart>, std::less<>> Reading;
        std::set<std::string, std::less<>> Given;
        std::weak_ptr<MCPart> OutlineColorsRead;
        /// <summary>
        /// Port-only (SPEC-campaigns.md): the game's pictures RmlUi was given before the game's data changed
        /// (GameDataChanged), let go of once the screen fading out is dark (ReleaseChangedArt).
        /// </summary>
        std::set<std::string, std::less<>> ReleaseWhenDark;
    };

    MCAheadState& AheadState()
    {
        static MCAheadState state;
        return state;
    }

    /// <summary>Pictures read ahead made at once (MCRmlArt::SetReadsAtOnce: the tests').</summary>
    bool& AtOnce()
    {
        static bool atOnce = false;
        return atOnce;
    }

    std::string KeyOf(std::string_view source, bool hd)
    {
        return std::format("{}{}", hd ? HdKey : OriginalKey, source);
    }

    bool IsGameArt(std::string_view source)
    {
        return source.starts_with(MCRmlArt::Scheme) || IsMapPicture(source) || IsPacket(source) ||
               source.starts_with(MCRmlArt::CampaignScheme) || source.starts_with(MCRmlArt::WideScheme);
    }

    /// <summary>
    /// Whether <paramref name="source"/>'s picture is drawn from the logistics outlines' colours when it's first drawn,
    /// never read ahead (its colours are): a unit's.
    /// </summary>
    bool DrawnAtFirstDraw(std::string_view source)
    {
        return source.starts_with(MCRmlArt::UnitScheme);
    }

    /// <summary>Port-only (CLASSIC): whether <paramref name="source"/> is release 12's drawing of repair shapes.</summary>
    bool IsClassicDrawing(std::string_view source)
    {
        return source.starts_with(MCRmlArt::ClassicDiagramScheme) || source.starts_with(MCRmlArt::ClassicShapesScheme);
    }

    /// <summary>Whether <paramref name="source"/>'s picture is drawn in the logistics outlines' colours.</summary>
    bool NeedsOutlineColors(std::string_view source)
    {
        return DrawnAtFirstDraw(source) || IsClassicDrawing(source);
    }

    /// <summary>The part's step reached (with what it made), and whoever waits on it woken.</summary>
    void Reached(MCPart& part, MCPart::MCStep step,
                 std::optional<std::expected<MCRmlRecorder::MCLoaded, std::string>> result = std::nullopt)
    {
        {
            const std::scoped_lock lock(part.Lock);
            part.Step = step;

            if (result.has_value())
            {
                part.Result = std::move(result);
            }
        }

        part.Changed.notify_all();
    }

    MCPart::MCStep StepOf(MCPart& part)
    {
        const std::scoped_lock lock(part.Lock);
        return part.Step;
    }

    /// <summary>
    /// The game's picture read for <paramref name="part"/>: the outlines' colours kept, a picture for the 1998 art made
    /// in its colours, one for HD art left to the game's thread to find its HD copy. Any thread.
    /// </summary>
    void Parsed(MCPart& part, std::expected<MCArtPicture, std::string> picture)
    {
        if (!picture)
        {
            Reached(part, MCPart::MCStep::Made, std::unexpected(picture.error()));
            return;
        }

        if (part.Kind == MCPart::MCKind::OutlineColors)
        {
            KeepOutlineColors(picture->Colors);
            Reached(part, MCPart::MCStep::Made);
            return;
        }

        if (!part.Hd)
        {
            const std::optional<MCRmlArt::MCWide> wide = MCRmlArt::WideOf(part.Source);

            if (wide.has_value())
            {
                const uint64_t page = MCHdArt::PictureHash(picture->Pixels, picture->Width, picture->Height);
                Reached(part, MCPart::MCStep::Made,
                        LoadAppPiece(*wide, page, PieceSetOf(*wide, *picture, page, false), MCRmlFiles(part.Folder)));
                return;
            }

            Reached(part, MCPart::MCStep::Made, ColouredTexture(*picture));
            return;
        }

        const uint64_t hash = MCHdArt::PictureHash(picture->Pixels, picture->Width, picture->Height);

        {
            const std::scoped_lock lock(part.Lock);
            part.Picture = std::move(*picture);
            part.Hash = hash;
            part.Step = MCPart::MCStep::Read;
        }

        part.Changed.notify_all();
    }

    /// <summary>
    /// Port-only (CLASSIC): a CLASSIC drawing's shapes file read for <paramref name="part"/>, kept for its drawing, which
    /// waits on the game's thread for the outlines' colours. Any thread.
    /// </summary>
    void ShapesRead(MCPart& part, std::vector<uint8_t> bytes)
    {
        {
            const std::scoped_lock lock(part.Lock);
            part.Shapes = std::move(bytes);
            part.Step = MCPart::MCStep::Read;
        }

        part.Changed.notify_all();
    }

    /// <summary>A reader's read of <paramref name="part"/>'s file (the app's art made whole).</summary>
    void ReadPart(MCPart& part)
    {
        if (part.Kind == MCPart::MCKind::App)
        {
            Reached(part, MCPart::MCStep::Made, LoadAppArt(part.Source, part.Hd, MCRmlFiles(part.Folder)));
            return;
        }

        std::vector<uint8_t> bytes;

        if (part.PackBytes.has_value())
        {
            bytes = std::move(*part.PackBytes);
        }
        else if (part.Reader != nullptr)
        {
            std::optional<std::vector<uint8_t>> read = part.Reader->Read(InCampaign(part.GamePath)->second);

            if (!read.has_value())
            {
                Reached(part, MCPart::MCStep::Made, std::unexpected(NotInGameFiles(part.GamePath)));
                return;
            }

            bytes = std::move(*read);
        }
        else
        {
            std::optional<MCFilesAhead::MCAheadFile> read =
                MCFilesAhead::ReadOnAnyThread(part.GamePath, part.Context->FastFiles());

            if (!read.has_value())
            {
                {
                    const std::scoped_lock lock(part.Lock);
                    part.ReadHere = true;
                    part.Step = MCPart::MCStep::Read;
                }

                part.Changed.notify_all();
                return;
            }

            if (!read->Found)
            {
                Reached(part, MCPart::MCStep::Made, std::unexpected(NotInGameFiles(part.GamePath)));
                return;
            }

            bytes = std::move(read->Bytes);
            const std::scoped_lock lock(part.Lock);
            part.ReadOriginal = true;
        }

        if (part.Kind == MCPart::MCKind::Diagram)
        {
            Reached(part, MCPart::MCStep::Made, MakeDiagram(part.Source, bytes));
            return;
        }

        if (part.Kind == MCPart::MCKind::ClassicDrawing)
        {
            ShapesRead(part, std::move(bytes));
            return;
        }

        Parsed(part, ParseArt(bytes, part.GamePath));
    }

    /// <summary>
    /// A reader's making of <paramref name="part"/>'s picture: its HD copy decoded and keyed, else its colours.
    /// </summary>
    void MakePart(MCPart& part)
    {
        if (part.Kind == MCPart::MCKind::ClassicDrawing)
        {
            std::expected<MCRmlRecorder::MCLoaded, std::string> drawn = DrawClassic(part.Source, part.Hd, part.Shapes);
            part.Shapes = {};
            Reached(part, MCPart::MCStep::Made, std::move(drawn));
            return;
        }

        if (const std::optional<MCRmlArt::MCWide> wide = MCRmlArt::WideOf(part.Source); wide.has_value())
        {
            std::expected<MCRmlRecorder::MCLoaded, std::string> piece =
                MakeWide(*wide, part.Hash, part.Shape.has_value(), part.Shape.value_or(MCHdShape{}), part.HdColors,
                         part.AppSet, MCRmlFiles(part.Folder));
            part.HdColors = {};
            part.Picture = {};
            Reached(part, MCPart::MCStep::Made, std::move(piece));
            return;
        }

        std::optional<MCRmlRecorder::MCLoaded> made =
            part.Shape.has_value() ? MakeHdCopy(part.Picture, *part.Shape, part.HdColors) : std::nullopt;

        if (made.has_value())
        {
            made->Labels = LabelsFor(part.Hash, part.HdColors, MCRmlFiles(part.Folder));
        }
        else
        {
            made = ColouredTexture(part.Picture);
        }

        part.HdColors = {};
        part.Picture = {};
        Reached(part, MCPart::MCStep::Made, std::move(*made));
    }

    /// <summary>The reader's step <paramref name="part"/> is at (reading or making), on the calling thread.</summary>
    void Work(MCPart& part)
    {
        try
        {
            switch (StepOf(part))
            {
                case MCPart::MCStep::Reading:
                    ReadPart(part);
                    break;
                case MCPart::MCStep::Making:
                    MakePart(part);
                    break;
                case MCPart::MCStep::Read:
                case MCPart::MCStep::Made:
                    break;
            }
        }
        catch (const std::exception& error)
        {
            SDL_Log("Menus: the picture %s couldn't be read ahead: %s", part.Source.c_str(), error.what());
            Reached(part, MCPart::MCStep::Made,
                    std::unexpected(std::format("the picture {} couldn't be read: {}", part.Source, error.what())));
        }
    }

    /// <summary>
    /// Has a reader take <paramref name="part"/>'s step (unless it's taken first: by a finish, or dropped).
    /// </summary>
    void Start(const std::shared_ptr<MCPart>& part)
    {
        part->Claimed.store(false);
        Readers().Run(
            [part]
            {
                if (!part->Claimed.exchange(true))
                {
                    Work(*part);
                }
            });
    }

    /// <summary>
    /// The game's art's file found for <paramref name="part"/>, as MCShapeFile finds it (the pack's copy with HD art's
    /// numbered folders, which the guard then hears no read of); an error when the source names none. The game's
    /// thread's.
    /// </summary>
    void Gather(MCPart& part, std::expected<std::string, std::string> path, std::shared_ptr<MCGameContext> context)
    {
        if (!path)
        {
            part.Step = MCPart::MCStep::Made;
            part.Result = std::unexpected(path.error());
            return;
        }

        part.GamePath = std::move(*path);

        // Port-only (SPEC-campaigns.md): a campaign's not in play read through its reader, on a reader.
        if (const auto campaign = InCampaign(part.GamePath); campaign.has_value())
        {
            part.Reader = CampaignReader(campaign->first);
            part.Context = std::move(context);
            return;
        }

        if (MCHdArt::NumberedFolders())
        {
            if (const std::optional<uint32_t> size = FileSizeOf(part.GamePath); size.has_value())
            {
                part.PackBytes = MCHdArt::PackShapeFile(part.GamePath, std::nullopt, *size);
            }

            part.GuardsRead = !part.PackBytes.has_value();
        }

        part.Context = std::move(context);

        // No game (a tool's): its file read on the game's thread.
        if (part.Context == nullptr && !part.PackBytes.has_value())
        {
            part.ReadHere = true;
            part.Step = MCPart::MCStep::Read;
        }
    }

    /// <summary>
    /// The guard told of the game's file the readers read, as MCShapeFile tells it (the game's thread).
    /// </summary>
    void GuardRead(MCPart& part)
    {
        bool read = false;

        {
            const std::scoped_lock lock(part.Lock);
            read = part.ReadOriginal;
            part.ReadOriginal = false;
        }

        if (read && part.GuardsRead)
        {
            MCHdArt::NoteOriginalRead(MCShapeFile::FileRead, part.GamePath);
        }
    }

    /// <summary>
    /// The game's thread's steps of <paramref name="part"/>: a file left to it read; an HD copy asked of HD art's
    /// readers, then (once they have read it, after MostHdWait, or now when <paramref name="finishing"/>) found and
    /// handed to a reader to make. Whether it's made.
    /// </summary>
    bool Advance(const std::shared_ptr<MCPart>& part, bool finishing)
    {
        MCPart::MCStep step = MCPart::MCStep::Reading;
        bool here = false;

        {
            const std::scoped_lock lock(part->Lock);
            step = part->Step;
            here = part->ReadHere;
            part->ReadHere = false;
        }

        // Read: the game's archives no longer needed (a part kept past its game, the next briefing's map, holds none).
        if (step != MCPart::MCStep::Reading)
        {
            part->Context.reset();
            part->Reader.reset();
        }

        if (step == MCPart::MCStep::Made)
        {
            GuardRead(*part);
            return true;
        }

        if (step != MCPart::MCStep::Read)
        {
            return false;
        }

        if (here)
        {
            // MCShapeFile tells the guard of its own reads; a first use, one of the menus' pictures.
            if (IsPacket(part->Source))
            {
                Parsed(*part, ReadPacketArt(part->Source));
                return Advance(part, finishing);
            }

            MCFirstUseScope use(
                MCFirstUseKind::Read, [&part] { return std::format("a menus' picture: {}", part->Source); }, 0);
            const std::expected<std::vector<uint8_t>, std::string> bytes = ReadGameBytes(part->GamePath);

            if (part->Kind == MCPart::MCKind::Diagram)
            {
                Reached(*part, MCPart::MCStep::Made,
                        bytes ? MakeDiagram(part->Source, *bytes) : std::unexpected(bytes.error()));
            }
            else if (part->Kind == MCPart::MCKind::ClassicDrawing)
            {
                if (bytes)
                {
                    ShapesRead(*part, *bytes);
                }
                else
                {
                    Reached(*part, MCPart::MCStep::Made, std::unexpected(bytes.error()));
                }
            }
            else
            {
                Parsed(*part, bytes ? ParseArt(*bytes, part->GamePath) : std::unexpected(bytes.error()));
            }

            return Advance(part, finishing);
        }

        GuardRead(*part);

        // Port-only (CLASSIC): a drawing drawn on a reader in the outlines' colours, once they're in (now, finishing).
        if (part->Kind == MCPart::MCKind::ClassicDrawing)
        {
            if (!HasOutlineColors())
            {
                if (!finishing)
                {
                    return false;
                }

                if (const auto colors = LogisticsOutlineColors(); !colors)
                {
                    SDL_Log("Menus: the outlines' colours for %s can't be read: %s", part->Source.c_str(),
                            colors.error().c_str());
                }
            }

            Reached(*part, MCPart::MCStep::Making);
            Start(part);
            return false;
        }

        if (MCHdArt::Active())
        {
            const auto now = std::chrono::steady_clock::now();
            // Port-only (MCRmlArt::WideScheme): a wide page's piece is the pack's picture named for the page and band.
            const std::optional<MCRmlArt::MCWide> wide = MCRmlArt::WideOf(part->Source);
            const bool packPiece = wide.has_value() && !wide->TodaysHdAlone;
            const uint64_t hash = packPiece ? MCHdArt::PieceHash(part->Hash, wide->Top) : part->Hash;
            // The page's own HD copy too, where the app's piece may go over it (PieceSetOf looks at it below).
            const bool pageToo = wide.has_value() && !wide->AppPiece.empty();

            // A map's own HD copy, where the pack has none, read meanwhile off the game's thread (and waited for
            // below).
            if (!part->Asked && !wide.has_value())
            {
                NoteIfMapPicture(part->Source, part->GamePath, part->Picture);
            }

            // Finishing: found now, read here if it must be (asking the readers first would only wait on them).
            if (!part->Asked && !finishing)
            {
                part->Asked = true;
                part->AskedAt = now;

                if (packPiece)
                {
                    MCHdArt::ReadNamedPictureAhead(hash, wide->Width, wide->Height, MCHdArt::ReadAs::Load);
                }

                if (!wide.has_value() || pageToo)
                {
                    const MCHdArt::PictureAhead picture{part->Picture.Pixels, part->Picture.Width,
                                                        part->Picture.Height};
                    MCHdArt::ReadPicturesAhead(std::span(&picture, 1), MCHdArt::ReadAs::Load);
                }
            }

            if (!finishing && now - part->AskedAt < MostHdWait &&
                (MCHdArt::PictureBeingRead(hash) || (pageToo && MCHdArt::PictureBeingRead(part->Hash))))
            {
                return false;
            }

            if (const std::optional<std::pair<MCHdShape, std::span<const uint8_t>>> found =
                    wide.has_value() ? FindPiece(*wide, part->Hash) : FindHd(part->Picture);
                found.has_value())
            {
                part->Shape = found->first;
                part->HdColors.assign(found->second.begin(), found->second.end());
            }
        }

        if (const std::optional<MCRmlArt::MCWide> wide = MCRmlArt::WideOf(part->Source);
            wide.has_value() && !part->Shape.has_value())
        {
            part->AppSet = PieceSetOf(*wide, part->Picture, part->Hash, true);
        }

        Reached(*part, MCPart::MCStep::Making);
        Start(part);
        return false;
    }

    /// <summary>
    /// <paramref name="part"/> made now: its steps run on the calling thread (the game's), or waited for on a reader.
    /// </summary>
    void Finish(const std::shared_ptr<MCPart>& part)
    {
        while (!Advance(part, true))
        {
            if (!part->Claimed.exchange(true))
            {
                Work(*part);
                continue;
            }

            std::unique_lock lock(part->Lock);
            const MCPart::MCStep step = part->Step;

            if (step == MCPart::MCStep::Reading || step == MCPart::MCStep::Making)
            {
                part->Changed.wait(lock, [&part, step] { return part->Step != step; });
            }
        }
    }

    /// <summary>The picture <paramref name="source"/> names, made now (the game's thread's).</summary>
    std::expected<MCRmlRecorder::MCLoaded, std::string> LoadNow(std::string_view source, bool hd,
                                                                const MCRmlFiles& files)
    {
        if (source.starts_with(MCRmlArt::UnitScheme))
        {
            return LoadUnit(source);
        }

        if (source.starts_with(MCRmlArt::ClassicDiagramScheme))
        {
            return LoadClassicDiagram(source, hd);
        }

        if (source.starts_with(MCRmlArt::ClassicShapesScheme))
        {
            return LoadClassicShapes(source, hd);
        }

        // Port-only (SPEC-menus.md: no late read): a picture made on the game's thread, not read ahead, is a first use
        // (the menus' screens' check finds it).
        MCFirstUseScope use(
            MCFirstUseKind::Unpack, [source] { return std::format("a menus' picture: {}", source); }, 0);

        if (source.starts_with(MCRmlArt::DiagramScheme))
        {
            NoteSharpArchive();
            const std::expected<std::string, std::string> path = DiagramFile(source);
            const std::expected<std::vector<uint8_t>, std::string> bytes =
                path ? ReadGameBytes(*path) : std::unexpected(path.error());
            return bytes ? MakeDiagram(source, *bytes) : std::unexpected(bytes.error());
        }

        if (const std::optional<MCRmlArt::MCWide> wide = MCRmlArt::WideOf(source); wide.has_value())
        {
            const std::expected<MCArtPicture, std::string> page = ReadArt(source);

            if (!page)
            {
                return std::unexpected(page.error());
            }

            const uint64_t hash = MCHdArt::PictureHash(page->Pixels, page->Width, page->Height);
            const std::optional<std::pair<MCHdShape, std::span<const uint8_t>>> found =
                hd && MCHdArt::Active() ? FindPiece(*wide, hash) : std::nullopt;

            if (found.has_value())
            {
                return MakeWide(*wide, hash, true, found->first, found->second, MCPieceSet::None, files);
            }

            return LoadAppPiece(*wide, hash, PieceSetOf(*wide, *page, hash, hd), files);
        }

        const bool lettered = source.starts_with(MCRmlArt::ClassicTabsScheme);

        if (!IsGameArt(source) && !lettered)
        {
            return LoadAppArt(source, hd, files);
        }

        const std::expected<MCArtPicture, std::string> picture =
            lettered ? LetteredTabs(source.substr(MCRmlArt::ClassicTabsScheme.size())) : ReadArt(source);

        if (!picture)
        {
            return std::unexpected(picture.error());
        }

        if (hd)
        {
            const std::optional<std::pair<MCHdShape, std::span<const uint8_t>>> found = FindHd(*picture);
            std::optional<MCRmlRecorder::MCLoaded> copy =
                found.has_value() ? MakeHdCopy(*picture, found->first, found->second) : std::nullopt;

            if (copy.has_value())
            {
                copy->Labels = LabelsFor(MCHdArt::PictureHash(picture->Pixels, picture->Width, picture->Height),
                                         found->second, files);
                return std::move(*copy);
            }
        }

        return ColouredTexture(*picture);
    }
}

bool MCRmlArt::MCHd::For(std::string_view source) const
{
    // With no pack the pictures beside it are 1998's: so is it.
    return IsMadeFrom1998(source) ? Pictures && MCHdArt::Active() : Is1998Picture(source) ? Pictures : On;
}

MCRmlArt::MCPicturesAhead::MCPicturesAhead(std::vector<std::shared_ptr<MCPart>> parts) : _Parts(std::move(parts))
{
    for (const std::shared_ptr<MCPart>& part : _Parts)
    {
        ++part->Batches;
    }
}

MCRmlArt::MCPicturesAhead::~MCPicturesAhead()
{
    MCAheadState& state = AheadState();

    for (const std::shared_ptr<MCPart>& part : _Parts)
    {
        // Still wanted by a later batch (shared): kept going.
        if (--part->Batches > 0)
        {
            continue;
        }

        // A step no reader has taken yet is dropped; one running ends on its own.
        part->Claimed.store(true);

        if (const auto found = state.Reading.find(part->Key);
            found != state.Reading.end() && found->second.lock() == part)
        {
            state.Reading.erase(found);
        }
    }
}

bool MCRmlArt::MCPicturesAhead::Advance()
{
    if (!_Made)
    {
        bool made = true;

        for (const std::shared_ptr<MCPart>& part : _Parts)
        {
            made = ::Advance(part, false) && made;
        }

        _Made = made;
    }

    return _Made;
}

void MCRmlArt::MCPicturesAhead::Finish()
{
    for (const std::shared_ptr<MCPart>& part : _Parts)
    {
        ::Finish(part);
    }

    _Made = true;
}

namespace
{
    /// <summary>
    /// The pictures the elements under <paramref name="root"/> draw (MCRmlArt::SourcesOf): the shown ones', or with
    /// <paramref name="hidden"/> those hidden now (MCRmlArt::HiddenSourcesOf).
    /// </summary>
    std::vector<std::string> Sources(Rml::Element& root, bool hidden);
}

namespace MCRmlArt
{
    std::string DiagramSource(std::string_view file, int32_t silhouette, int32_t scale)
    {
        return std::format("{}{}/{}/{}", DiagramScheme, file, silhouette, scale);
    }

    std::optional<std::vector<MCDiagramPart>> DiagramParts(std::string_view source)
    {
        MCDiagramsKept& kept = DiagramsKept();
        const std::scoped_lock lock(kept.Lock);
        const auto found = kept.Parts.find(std::string(source));
        return found != kept.Parts.end() ? std::optional(found->second) : std::nullopt;
    }

    size_t DiagramsMade()
    {
        MCDiagramsKept& kept = DiagramsKept();
        const std::scoped_lock lock(kept.Lock);
        return kept.Made;
    }

    std::string UnitSource(bool mech, int32_t nameIndex, std::span<const std::optional<int32_t>> states)
    {
        std::string marks;

        for (const std::optional<int32_t>& state : states)
        {
            marks += StateMark(state);
        }

        return std::format("{}{}/{}/{}", UnitScheme, mech ? MechKind : VehicleKind, nameIndex, marks);
    }

    bool DrawsUnits()
    {
        return IconShapes() != nullptr;
    }

    std::string UnitSource(const MCLogPart& part)
    {
        if (part.PartType == 1)
        {
            const auto& mech = static_cast<const MCLogMech&>(part);
            std::array<std::optional<int32_t>, MechLocations> states;

            for (int32_t location = 0; location < MechLocations; ++location)
            {
                states[static_cast<size_t>(location)] = MCLogistics::MechBodyLocState(mech, location);
            }

            return UnitSource(true, mech.NameIndex, states);
        }

        const auto& vehicle = static_cast<const MCLogVehicle&>(part);
        std::array<std::optional<int32_t>, VehicleLocations> states;

        for (int32_t location = 0; location < VehicleLocations; ++location)
        {
            states[static_cast<size_t>(location)] = MCLogistics::VehicleBodyLocState(vehicle, location);
        }

        return UnitSource(false, vehicle.NameIndex, states);
    }

    std::string WholeUnitSource(bool mech, int32_t nameIndex)
    {
        const std::vector<std::optional<int32_t>> states(static_cast<size_t>(mech ? MechLocations : VehicleLocations),
                                                         -1);
        return UnitSource(mech, nameIndex, states);
    }

    bool IsOneMissions(std::string_view source)
    {
        if (IsMapPicture(source) || IsClassicDrawing(source))
        {
            return true;
        }

        if (!source.starts_with(UnitScheme))
        {
            return false;
        }

        // unit:<kind>/<name index>/<states>, and how it's drawn after them for some.
        constexpr size_t StatesPart = 2;
        auto parts = source | std::views::split('/') | std::views::drop(StatesPart);
        return !parts.empty() && std::ranges::any_of(*parts.begin(), [](char mark) { return mark != Unhurt; });
    }

    std::string TerrainPicture(std::string_view map)
    {
        return map.empty() ? std::string(NoPicture) : std::format(TerrainPictureFormat, TerrainScheme, map);
    }

    std::string HdPath(std::string_view path)
    {
        return InFolder(path, HdFolder);
    }

    std::string EarlierHdPath(std::string_view path)
    {
        return InFolder(path, EarlierHdFolder);
    }

    std::string OwnPiecePath(uint64_t pageHash, int32_t key)
    {
        return std::format(OwnPieceFormat, MCHdArt::PictureName(MCHdArt::PieceHash(pageHash, key)));
    }

    std::expected<MCRmlRecorder::MCLoaded, std::string> Load(std::string_view source, MCHd look,
                                                             const MCRmlFiles& files)
    {
        MCAheadState& state = AheadState();
        const bool hd = look.For(source);
        const std::string key = KeyOf(source, hd);
        state.Given.insert(key);

        // Port-only (SPEC-menus.md: no late read): one read ahead taken made, or finished now if it isn't yet.
        if (const auto found = state.Reading.find(key); found != state.Reading.end())
        {
            const std::shared_ptr<MCPart> part = found->second.lock();
            state.Reading.erase(found);

            if (part != nullptr && part->Kind != MCPart::MCKind::OutlineColors)
            {
                if (StepOf(*part) != MCPart::MCStep::Made)
                {
                    MCFirstUseScope wait(
                        MCFirstUseKind::Wait,
                        [source] { return std::format("a menus' picture not read yet: {}", source); }, 0);
                    ::Finish(part);
                }

                GuardRead(*part);
                const std::scoped_lock lock(part->Lock);

                if (part->Result.has_value())
                {
                    std::expected<MCRmlRecorder::MCLoaded, std::string> made = std::move(*part->Result);
                    part->Result.reset();
                    return made;
                }
            }
        }

        return LoadNow(source, hd, files);
    }

    std::shared_ptr<MCPicturesAhead> ReadAhead(std::span<const std::string> sources, MCHd look, const MCRmlFiles& files)
    {
        MCAheadState& state = AheadState();
        const std::shared_ptr<MCGameContext> context = MCGameContext::CurrentShared();
        std::vector<std::shared_ptr<MCPart>> parts;
        // Parts an earlier batch is reading, wanted again: shared, not started again.
        std::vector<std::shared_ptr<MCPart>> shared;
        bool outlines = false;

        // The HD copies' archives opened on HD art's readers from the first screen on, before a picture is looked for
        // in them (a screen's own read ahead, or the saves' map's).
        if (look.On)
        {
            MCHdArt::OpenPictureArchivesAhead();
        }

        for (const std::string& source : sources)
        {
            outlines = outlines || NeedsOutlineColors(source);

            if (DrawnAtFirstDraw(source))
            {
                continue;
            }

            const bool hd = look.For(source);
            std::string key = KeyOf(source, hd);

            // Port-only (CLASSIC): the lettered tabs are made from two pictures each, at their first draw.
            if (source.empty() || source.starts_with(MCRmlRecorder::LiveScheme) ||
                source.starts_with(MCRmlArt::ClassicTabsScheme) || state.Given.contains(key))
            {
                continue;
            }

            // Port-only (the WIP 16 review): a part being read for an earlier batch is held by this one too. Skipped,
            // the earlier batch let go of (CHOOSE MAP two maps on, then back one) dropped it unread, and the picture
            // was read in the frame or not drawn.
            if (const auto found = state.Reading.find(key); found != state.Reading.end())
            {
                if (std::shared_ptr<MCPart> held = found->second.lock())
                {
                    shared.push_back(std::move(held));
                    continue;
                }
            }

            auto part = std::make_shared<MCPart>();
            part->Source = source;
            part->Key = key;
            part->Hd = hd;

            if (source.starts_with(DiagramScheme))
            {
                part->Kind = MCPart::MCKind::Diagram;
                NoteSharpArchive();
                Gather(*part, DiagramFile(source), context);
            }
            else if (IsPacket(source))
            {
                // Port-only (CLASSIC's results): from the packets held, on the game's thread.
                part->Kind = MCPart::MCKind::Game;
                part->ReadHere = true;
                part->Step = MCPart::MCStep::Read;
            }
            else if (IsGameArt(source))
            {
                part->Kind = MCPart::MCKind::Game;
                // Port-only: a wide page's piece may be the app's (MCRmlArt::WideScheme).
                part->Folder = files.Folder();
                Gather(*part, GameFile(source), context);
            }
            else if (IsClassicDrawing(source))
            {
                part->Kind = MCPart::MCKind::ClassicDrawing;
                Gather(*part, ClassicDrawingFile(source), context);
            }
            else
            {
                part->Folder = files.Folder();
            }

            state.Reading.insert_or_assign(std::move(key), part);
            parts.push_back(std::move(part));
        }

        // The outlines are drawn at their first draw (from the logistics' shapes), in colours read ahead.
        if (outlines && !HasOutlineColors() && state.OutlineColorsRead.expired())
        {
            auto part = std::make_shared<MCPart>();
            part->Source = LogisticsColors;
            part->Kind = MCPart::MCKind::OutlineColors;
            Gather(*part, ArtFile(LogisticsColors), context);
            state.OutlineColorsRead = part;
            parts.push_back(std::move(part));
        }

        for (const std::shared_ptr<MCPart>& part : parts)
        {
            if (part->Step == MCPart::MCStep::Reading && !AtOnce())
            {
                Start(part);
            }
        }

        parts.insert(parts.end(), std::make_move_iterator(shared.begin()), std::make_move_iterator(shared.end()));
        auto ahead = std::make_shared<MCPicturesAhead>(std::move(parts));

        if (AtOnce())
        {
            ahead->Finish();
        }

        return ahead;
    }

    bool Drawable(std::span<const std::string> sources, MCHd look)
    {
        MCAheadState& state = AheadState();

        return std::ranges::all_of(sources,
                                   [&state, look](const std::string& source)
                                   {
                                       if (DrawnAtFirstDraw(source))
                                       {
                                           return HasOutlineColors();
                                       }

                                       if (source.empty() || source.starts_with(MCRmlRecorder::LiveScheme))
                                       {
                                           return true;
                                       }

                                       const std::string key = KeyOf(source, look.For(source));

                                       if (state.Given.contains(key))
                                       {
                                           return true;
                                       }

                                       const auto found = state.Reading.find(key);
                                       const std::shared_ptr<MCPart> part =
                                           found != state.Reading.end() ? found->second.lock() : nullptr;
                                       return part != nullptr && ::Advance(part, false);
                                   });
    }

    std::vector<std::string> SourcesOf(Rml::Element& root)
    {
        return Sources(root, false);
    }

    std::vector<std::string> HiddenSourcesOf(Rml::Element& root)
    {
        return Sources(root, true);
    }

    void AdvanceAhead()
    {
        for (const auto& [key, reading] : AheadState().Reading)
        {
            if (const std::shared_ptr<MCPart> part = reading.lock(); part != nullptr)
            {
                ::Advance(part, false);
            }
        }
    }
}

namespace
{
    std::vector<std::string> Sources(Rml::Element& root, bool hidden)
    {
        std::vector<std::string> sources;
        Rml::SystemInterface* const system = Rml::GetSystemInterface();

        if (system == nullptr)
        {
            return sources;
        }

        // As RmlUi names them: an img's joined to its document's folder (ElementImage), a decorator's to the path of
        // the sheet or document naming it (ElementEffects), through the system's JoinPath (RenderManager::LoadTexture).
        const Rml::ElementDocument* const document = root.GetOwnerDocument();
        const Rml::StyleSheet* const sheet = document != nullptr ? document->GetStyleSheet() : nullptr;
        const Rml::String url = document != nullptr ? document->GetSourceURL() : Rml::String();
        const Rml::String folder = Rml::URL(url).GetPath();
        const auto add = [&](const Rml::String& from, const Rml::String& name)
        {
            if (name.empty() || name == NoTile)
            {
                return;
            }

            Rml::String path;

            if (name.front() == RawSource)
            {
                path = name;
            }
            else
            {
                system->JoinPath(path, Rml::StringUtilities::Replace(from, '|', ':'), name);
            }

            if (std::ranges::find(sources, path) == sources.end())
            {
                sources.push_back(std::move(path));
            }
        };

        // Each element with whether it or one above it is hidden.
        std::vector<std::pair<Rml::Element*, bool>> elements{{&root, false}};

        while (!elements.empty())
        {
            const auto [at, hiddenAbove] = elements.back();
            Rml::Element& element = *at;
            elements.pop_back();
            const bool none = element.GetComputedValues().display() == Rml::Style::Display::None;
            const bool hiddenHere = hiddenAbove || none;

            // Hidden: none of it for the shown; a list's template (data-for's, hidden by RmlUi) draws nothing at all,
            // its copies being the list's rows.
            if ((none && !hidden) || (none && element.HasAttribute(Rml::String(ListTemplateAttribute))))
            {
                continue;
            }

            for (int child = element.GetNumChildren() - 1; child >= 0; --child)
            {
                elements.emplace_back(element.GetChild(child), hiddenHere);
            }

            if (hiddenHere != hidden)
            {
                continue;
            }

            if (element.GetTagName() == ImageTag &&
                element.GetAttribute<Rml::String>(Rml::String(SpriteAttribute), "").empty())
            {
                add(folder, element.GetAttribute<Rml::String>(Rml::String(SourceAttribute), ""));
            }

            if (const Rml::Property* const decorator = element.GetProperty(Rml::PropertyId::Decorator);
                decorator != nullptr && decorator->unit == Rml::Unit::DECORATOR)
            {
                if (const Rml::DecoratorsPtr declared = decorator->Get<Rml::DecoratorsPtr>(); declared != nullptr)
                {
                    const Rml::String& from = decorator->source != nullptr ? decorator->source->path : url;

                    // An image decorator's picture is its one string (image-src; its fit and alignment are keywords).
                    // A string naming a sprite (a ninepatch's two) is its @spritesheet's picture, joined to the path
                    // of the sheet declaring it (Spritesheet's TextureSource).
                    for (const Rml::DecoratorDeclaration& declaration : declared->list)
                    {
                        for (const auto& [id, property] : declaration.properties.GetProperties())
                        {
                            if (property.unit != Rml::Unit::STRING)
                            {
                                continue;
                            }

                            const Rml::String& name = property.Get<Rml::String>();

                            if (const Rml::Sprite* const sprite = sheet != nullptr ? sheet->GetSprite(name) : nullptr;
                                sprite != nullptr && sprite->sprite_sheet != nullptr)
                            {
                                const Rml::TextureSource& texture = sprite->sprite_sheet->texture_source;
                                add(texture.GetDefinitionSource(), texture.GetSource());
                            }
                            else
                            {
                                add(from, name);
                            }
                        }
                    }
                }
            }
        }

        return sources;
    }
}

namespace MCRmlArt
{

    void SetReadsAtOnce(bool atOnce)
    {
        AtOnce() = atOnce;
    }

    bool ReadsAtOnce()
    {
        return AtOnce();
    }

    void TexturesReleased()
    {
        AheadState().Given.clear();
    }

    void TextureReleased(std::string_view source)
    {
        MCAheadState& state = AheadState();

        for (const bool hd : {false, true})
        {
            state.Given.erase(KeyOf(source, hd));
        }
    }

    void OnReader(std::function<void()> work)
    {
        Readers().Run(std::move(work));
    }

    void SettleReaders()
    {
        Readers().Settle();
    }

    void GameDataChanged()
    {
        MCAheadState& state = AheadState();
        const auto gameArt = [](std::string_view key)
        {
            const std::string_view source = key.substr(key.starts_with(HdKey)         ? HdKey.size()
                                                       : key.starts_with(OriginalKey) ? OriginalKey.size()
                                                                                      : 0);
            return std::pair{IsGameArt(source) || NeedsOutlineColors(source), source};
        };

        for (auto given = state.Given.begin(); given != state.Given.end();)
        {
            if (const auto [game, source] = gameArt(*given); game)
            {
                state.ReleaseWhenDark.emplace(source);
                given = state.Given.erase(given);
            }
            else
            {
                ++given;
            }
        }

        std::erase_if(state.Reading, [&](const auto& reading) { return gameArt(reading.first).first; });
        state.OutlineColorsRead.reset();
        MapFiles().clear();
        const std::scoped_lock lock(OutlineColors().Lock);
        OutlineColors().Colors.reset();
    }

    void ReleaseChangedArt()
    {
        MCAheadState& state = AheadState();

        for (const std::string& source : std::exchange(state.ReleaseWhenDark, {}))
        {
            Rml::ReleaseTexture(source);
        }
    }

    void Forget()
    {
        MCAheadState& state = AheadState();
        state.ReleaseWhenDark.clear();
        state.Given.clear();
        state.Reading.clear();
        state.OutlineColorsRead.reset();
        MapFiles().clear();
        CampaignReaders().clear();
        const std::scoped_lock lock(OutlineColors().Lock);
        OutlineColors().Colors.reset();
    }

    std::string MapSource(std::string_view scenario, const std::optional<std::string>& package, std::string_view map)
    {
        const bool inPlay = MCFanCampaign::InPlayId() == package;
        const std::string mission =
            inPlay ? std::string(scenario)
                   : std::format("{}{}{}", scenario, CampaignMark, package.value_or(std::string()));

        // Port-only (the Astra review's a4-9): its map as the caller's read found it, kept as MapFile keeps one it reads.
        if (!map.empty())
        {
            if (const std::expected<std::string, std::string> file = TerrainFile(map); file.has_value())
            {
                MapFiles().try_emplace(
                    mission,
                    inPlay ? *file : std::format("{}{}{}", package.value_or(std::string()), CampaignMark, *file));
            }
        }

        return std::format("{}{}", MapScheme, mission);
    }

    uint64_t MapReadsForTests()
    {
        return MapReads.load(std::memory_order_relaxed);
    }

    std::string WideSource(const MCWide& wide)
    {
        return std::format("{}{}{}{}{}{}{}{:016x}{}{:016x}{}{:016x}{}{:d}{}{}{}{}", WideScheme, wide.Top, WideMark,
                           wide.Width, WideMark, wide.Height, WideMark, wide.Retail.Pixels, WideMark,
                           wide.Retail.HdCopy, WideMark, wide.Retail.EarlierHdCopy, WideMark, wide.TodaysHdAlone,
                           WideMark, wide.AppPiece, WideMark, wide.Page);
    }

    std::optional<uint64_t> HdCopyHash(std::span<const uint8_t> pixels, int32_t width, int32_t height)
    {
        const std::shared_ptr<const MCHdArt::Frame> frame = MCHdArt::FindPicture(pixels, width, height);

        if (frame == nullptr)
        {
            return std::nullopt;
        }

        // Once for each frame read: a page's pieces each ask for their page's, megabytes to hash.
        static std::unordered_map<uint64_t, uint64_t> hashes;
        const auto [known, unhashed] = hashes.try_emplace(frame->Id);

        if (unhashed)
        {
            const std::span<const uint8_t> colors = MCHdArt::ColorsOf(*frame);
            known->second = XXH3_64bits(colors.data(), colors.size());
        }

        return known->second;
    }

    std::optional<MCWide> WideOf(std::string_view source)
    {
        if (!source.starts_with(WideScheme))
        {
            return std::nullopt;
        }

        // Top, width, height, retail's hash and its HD copies', whether today's HD's alone, app piece; the page the rest
        // (its own source).
        constexpr size_t Fields = 8;
        constexpr int HexBase = 16;
        constexpr int DecimalBase = 10;
        std::array<std::string_view, Fields> fields;
        std::string_view rest = source.substr(WideScheme.size());

        for (std::string_view& field : fields)
        {
            const size_t mark = rest.find(WideMark);

            if (mark == std::string_view::npos)
            {
                return std::nullopt;
            }

            field = rest.substr(0, mark);
            rest.remove_prefix(mark + 1);
        }

        MCWide wide{.AppPiece = std::string(fields[7]), .Page = std::string(rest), .TodaysHdAlone = fields[6] == "1"};
        const auto number = [](std::string_view text, auto& value, int base)
        {
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
            return error == std::errc{} && end == text.data() + text.size();
        };

        if (!number(fields[0], wide.Top, DecimalBase) || !number(fields[1], wide.Width, DecimalBase) ||
            !number(fields[2], wide.Height, DecimalBase) || !number(fields[3], wide.Retail.Pixels, HexBase) ||
            !number(fields[4], wide.Retail.HdCopy, HexBase) || !number(fields[5], wide.Retail.EarlierHdCopy, HexBase) ||
            wide.Width <= 0 || wide.Height <= 0 || !wide.Page.starts_with(Scheme))
        {
            return std::nullopt;
        }

        return wide;
    }

    std::optional<SDL_Color> MeanColour(std::string_view source, MCZone zone)
    {
        const std::vector<SDL_Color> colours = ZoneColours(source, zone);

        if (colours.empty())
        {
            return std::nullopt;
        }

        const auto mean = [&colours](Uint8 SDL_Color::* channel)
        {
            const size_t sum = std::transform_reduce(colours.begin(), colours.end(), size_t{0}, std::plus{},
                                                     [channel](const SDL_Color& colour) { return colour.*channel; });
            return static_cast<uint8_t>((sum + colours.size() / 2) / colours.size());
        };

        return SDL_Color{mean(&SDL_Color::r), mean(&SDL_Color::g), mean(&SDL_Color::b), Opaque};
    }

    std::optional<SDL_Color> LetteringColour(std::string_view source, MCZone zone)
    {
        const std::vector<SDL_Color> colours = ZoneColours(source, zone);

        if (colours.empty())
        {
            return std::nullopt;
        }

        const auto brightness = [](const SDL_Color& colour)
        { return (LetteringLuma[0] * colour.r + LetteringLuma[1] * colour.g + LetteringLuma[2] * colour.b) / 1000; };
        std::vector<int> levels(colours.size());
        std::ranges::transform(colours, levels.begin(), brightness);
        std::vector<int> sorted = levels;
        std::ranges::nth_element(sorted, sorted.begin() + static_cast<ptrdiff_t>(sorted.size() / 2));
        const int middle = sorted[sorted.size() / 2];

        // The lettering: well darker than the zone's middle and not grey; its commonest colour (its face: the
        // shadow's darker pixels are fewer).
        std::map<uint32_t, int> counts;

        for (size_t at = 0; at < colours.size(); ++at)
        {
            const SDL_Color& colour = colours[at];
            const int spread = std::max({colour.r, colour.g, colour.b}) - std::min({colour.r, colour.g, colour.b});

            if (levels[at] < middle - LetteringBelow && spread >= LetteringSpread)
            {
                ++counts[(static_cast<uint32_t>(colour.r) << 16) | (static_cast<uint32_t>(colour.g) << 8) | colour.b];
            }
        }

        if (counts.empty())
        {
            return std::nullopt;
        }

        const uint32_t commonest = std::ranges::max_element(counts, {}, &std::pair<const uint32_t, int>::second)->first;
        return SDL_Color{static_cast<uint8_t>(commonest >> 16), static_cast<uint8_t>(commonest >> 8),
                         static_cast<uint8_t>(commonest), Opaque};
    }

    std::string CampaignPicture(std::string_view id, std::string_view slot)
    {
        const std::optional<std::string> path = MCFanCampaign::PicturePath(id, slot);

        if (!path.has_value())
        {
            return {};
        }

        // A loose file in the release's own data (the release script's), or one the tests put.
        std::error_code error;

        if (!MCFileSystem::PutsImage(*path) &&
            !std::filesystem::is_regular_file(CampaignReader(std::string_view())->Resolve(*path), error))
        {
            return {};
        }

        return std::format("{}{}.{}", CampaignScheme, id, slot);
    }

    const std::array<uint8_t, 256>& LogisticsFade()
    {
        static const std::array<uint8_t, ColorCount> fade = []
        {
            std::array<uint8_t, ColorCount> identity{};
            std::ranges::iota(identity, uint8_t{0});
            const std::expected<std::array<SDL_Color, ColorCount>, std::string> colors = LogisticsOutlineColors();

            if (!colors)
            {
                SDL_Log("CLASSIC: the logistics darkening can't be made (the palette can't be read: %s)",
                        colors.error().c_str());
                return identity;
            }

            // The VFX palette's 6-bit colours, as AlphaTable was made from.
            constexpr int32_t SixBits = 2;
            std::array<MCVfxRgb, ColorCount> palette{};

            for (size_t at = 0; at < ColorCount; ++at)
            {
                palette[at] = MCVfxRgb{static_cast<uint8_t>((*colors)[at].r >> SixBits),
                                       static_cast<uint8_t>((*colors)[at].g >> SixBits),
                                       static_cast<uint8_t>((*colors)[at].b >> SixBits)};
            }

            return AlphaRow(palette, LogisticsFadeColor);
        }();
        return fade;
    }

    bool Reserved(uint8_t index)
    {
        return index < FirstFreeColor || index > LastFreeColor;
    }

    std::expected<std::array<SDL_Color, 256>, std::string> Colors(std::string_view name)
    {
        const std::expected<MCArtPicture, std::string> picture = ReadArt(std::string(Scheme) + std::string(name));

        if (!picture)
        {
            return std::unexpected(picture.error());
        }

        return picture->Colors;
    }
}
