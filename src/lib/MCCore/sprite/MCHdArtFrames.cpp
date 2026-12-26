#include "stdafx.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHdArtParts.h"
#include "lib/MCDiskFile.h"
#include "lib/MCFastFile.h"
#include "lib/MCFirstUse.h"
#include "lib/MCOptionalRef.h"
#include "platform/MCFileSystem.h"
#include "platform/MCSdlHandle.h"
#include "sprite/MCBc7.h"
#include "sprite/MCHdfFile.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// A frame of the HD pack from its bytes to a picture (sprite/MCHdArt.h): read from its archive or its loose files,
// unpacked, checked against its shape, and written (EncodeHdf); its baked shadows marked, its pixels copied.

using namespace MCHdArtParts;

namespace
{
    /// <summary>What the palette index picture of a frame adds to its name.</summary>
    constexpr std::string_view IndexSuffix = "_idx";
    // The frame file's layout (sprite/MCHdfFile.h).
    constexpr std::array<uint8_t, 4> HdfMagic = MCHdfFile::Magic;
    constexpr uint32_t HdfVersion = MCHdfFile::Version;
    constexpr uint32_t HdfMarkedVersion = MCHdfFile::MarkedVersion;
    constexpr uint32_t HdfBc7 = MCHdfFile::Bc7;
    constexpr uint32_t HdfBc7Blended = MCHdfFile::Bc7Blended;
    constexpr uint32_t HdfBc5 = MCHdfFile::Bc5;
    constexpr size_t HdfHeaderBytes = MCHdfFile::HeaderBytes;
    using MCHdArt::HasIndex;
    constexpr int32_t BytesPerPixel = 4;
    /// <summary>
    /// The largest scale a frame may have (packs are made at 3x or 4x), and the largest side its colour texture may have
    /// (SDL GPU guarantees 8192; the indices are a texture of their own, at the original's size).
    /// </summary>
    constexpr int32_t MaxScale = 8;
    constexpr int32_t MaxTextureSide = 8192;
    /// <summary>A PNG file's signature and IHDR chunk header, then the width and height (big-endian).</summary>
    constexpr std::array<uint8_t, 16> PngHeader = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n',
                                                   0,    0,   0,   13,  'I',  'H',  'D',  'R'};

    /// <summary>An RGBA picture.</summary>
    struct Rgba
    {
        int32_t Width = 0;
        int32_t Height = 0;
        std::vector<uint8_t> Pixels;
    };

    /// <summary>The PNG at <paramref name="path"/> as RGBA (rows <c>4 * width</c> bytes), or what went wrong.</summary>
    std::expected<Rgba, std::string> LoadRgba(const std::filesystem::path& path)
    {
        const MCSdlHandle<SDL_Surface> loaded(SDL_LoadPNG(MCFileSystem::ToUtf8(path).c_str()));

        if (loaded == nullptr)
        {
            return std::unexpected(
                std::format("{} can't be read: {}", MCFileSystem::ToUtf8(path.filename()), SDL_GetError()));
        }

        const MCSdlHandle<SDL_Surface> rgba(SDL_ConvertSurface(loaded.get(), SDL_PIXELFORMAT_RGBA32));

        if (rgba == nullptr)
        {
            return std::unexpected(
                std::format("{} can't be converted: {}", MCFileSystem::ToUtf8(path.filename()), SDL_GetError()));
        }

        Rgba image{rgba->w, rgba->h, {}};
        const size_t row = static_cast<size_t>(rgba->w) * BytesPerPixel;
        image.Pixels.resize(row * static_cast<size_t>(rgba->h));

        for (int32_t y = 0; y < rgba->h; ++y)
        {
            std::memcpy(image.Pixels.data() + row * static_cast<size_t>(y),
                        static_cast<const uint8_t*>(rgba->pixels) + static_cast<ptrdiff_t>(y) * rgba->pitch, row);
        }

        return image;
    }

    /// <summary>The size a PNG file declares in its header, read before decoding it; none when it isn't a PNG.</summary>
    std::optional<std::pair<int32_t, int32_t>> PngSize(const std::filesystem::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        std::array<uint8_t, PngHeader.size() + 8> bytes{};

        if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())) ||
            !std::equal(PngHeader.begin(), PngHeader.end(), bytes.begin()))
        {
            return std::nullopt;
        }

        const auto bigEndian = [&](size_t at)
        {
            return (static_cast<uint32_t>(bytes[at]) << 24) | (static_cast<uint32_t>(bytes[at + 1]) << 16) |
                   (static_cast<uint32_t>(bytes[at + 2]) << 8) | static_cast<uint32_t>(bytes[at + 3]);
        };

        const uint32_t width = bigEndian(PngHeader.size());
        const uint32_t height = bigEndian(PngHeader.size() + 4);

        if (width > static_cast<uint32_t>(INT32_MAX) || height > static_cast<uint32_t>(INT32_MAX))
        {
            return std::nullopt;
        }

        return std::pair{static_cast<int32_t>(width), static_cast<int32_t>(height)};
    }

    /// <summary>
    /// Whether an HD frame of <paramref name="hdWidth"/> x <paramref name="hdHeight"/> at <paramref name="scale"/> fits a
    /// shape of <paramref name="width"/> x <paramref name="height"/> and the GPU's textures.
    /// </summary>
    bool FitsShape(int32_t hdWidth, int32_t hdHeight, int32_t scale, int32_t width, int32_t height)
    {
        return width > 0 && height > 0 && scale >= 1 && scale <= MaxScale && hdWidth == scale * width &&
               hdHeight == scale * height && MCBc7::Padded(hdWidth) <= MaxTextureSide &&
               MCBc7::Padded(hdHeight) <= MaxTextureSide;
    }

    /// <summary>The little-endian value of <paramref name="size"/> bytes at <paramref name="at"/>.</summary>
    uint32_t ReadLittle(std::span<const uint8_t> bytes, size_t at, size_t size)
    {
        uint32_t value = 0;

        for (size_t i = 0; i < size; i++)
        {
            value |= static_cast<uint32_t>(bytes[at + i]) << (8 * i);
        }

        return value;
    }

    /// <summary>The whole file at <paramref name="path"/>, up to <paramref name="limit"/> bytes, or what went wrong.</summary>
    std::expected<std::vector<uint8_t>, std::string> ReadFile(const std::filesystem::path& path, size_t limit)
    {
        std::error_code error;
        const uintmax_t size = std::filesystem::file_size(path, error);

        if (error || size > limit)
        {
            return std::unexpected(
                std::format("{} can't be read or is too large", MCFileSystem::ToUtf8(path.filename())));
        }

        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        std::ifstream in(path, std::ios::binary);

        if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        {
            return std::unexpected(std::format("{} can't be read", MCFileSystem::ToUtf8(path.filename())));
        }

        return bytes;
    }

    /// <summary>
    /// Entry <paramref name="index"/> of <paramref name="file"/> (named <paramref name="name"/>, for what is wrong) from
    /// its <paramref name="stored"/> bytes, a <c>.hdf</c> file, unpacked (MCFastFile::Unpack: inflated when packed, or
    /// cut from its version 2 stream), as a frame for a shape of <paramref name="width"/> x <paramref name="height"/>
    /// (0 x 0: any).
    /// </summary>
    std::expected<MCHdArt::Frame, std::string> DecodeEntry(const MCFastFile& file, int32_t index,
                                                           std::span<const uint8_t> stored, std::string_view name,
                                                           int32_t width, int32_t height)
    {
        if (!FitsFrameFile(file.EntryAt(index)))
        {
            return std::unexpected(std::format("{} is too large", name));
        }

        std::expected<std::vector<uint8_t>, std::string> unpacked = file.Unpack(index, stored);

        if (!unpacked)
        {
            return std::unexpected(std::format("{} doesn't unpack: {}", name, unpacked.error()));
        }

        return MCHdArt::DecodeHdf(*unpacked, width, height);
    }

    /// <summary>
    /// The frame <paramref name="frame"/> of <paramref name="folder"/> from its archive (ArchiveOf): its entry
    /// <c>&lt;the rest of the folder's path&gt;\&lt;frame&gt;.hdf</c>, inflated when packed; none when there is no such
    /// entry.
    /// </summary>
    std::expected<std::optional<MCHdArt::Frame>, std::string> ReadArchived(FrameFolder& folder, std::string_view frame,
                                                                           int32_t width, int32_t height)
    {
        const FrameFolder::InArchive& archived = ArchiveOf(folder);
        const std::shared_ptr<MCHdArchive>& archive = archived.Archive;

        if (archive != nullptr)
        {
            const std::string name = archived.Prefix + std::string(frame);
            const std::optional<int32_t> index = archive->File->Find(name + std::string(HdfExtension));

            if (!index.has_value())
            {
                return std::optional<MCHdArt::Frame>();
            }

            auto decoded = ReadEntry(archive, *index, name, width, height);

            if (!decoded)
            {
                return std::unexpected(decoded.error());
            }

            return std::optional<MCHdArt::Frame>(std::move(*decoded));
        }

        return std::optional<MCHdArt::Frame>();
    }
}

namespace MCHdArtParts
{
    /// <summary>Whether <paramref name="entry"/> unpacks to no more than a frame file may be (MaxHdfBytes).</summary>
    bool FitsFrameFile(const MCFileEntry& entry)
    {
        return entry.Size >= 0 && entry.RealSize >= 0 && static_cast<size_t>(entry.RealSize) <= MaxHdfBytes;
    }

    /// <summary>
    /// Entry <paramref name="index"/> of <paramref name="archive"/> (named <paramref name="name"/>, for what is wrong),
    /// a <c>.hdf</c> file, inflated when packed, as a frame for a shape of <paramref name="width"/> x
    /// <paramref name="height"/> (0 x 0: any): read through a reader's handle <paramref name="own"/>, else the archive's
    /// own, under State::ArchiveFiles; what's read from the disk the hold keeps (KeepRead). Call without ReadAhead::Lock.
    /// </summary>
    std::expected<MCHdArt::Frame, std::string> ReadEntry(const std::shared_ptr<MCHdArchive>& from, int32_t index,
                                                         std::string_view name, int32_t width, int32_t height,
                                                         MCOptionalRef<MCDiskFile> own)
    {
        const MCHdArchive& archive = *from;
        const MCFileEntry& entry = archive.File->EntryAt(index);
        // Port-only (lib/MCFirstUse.h): an HD frame the game's thread reads in play (or unpacks, below), not a reader.
        MCFirstUseScope use(
            MCFirstUseKind::Read,
            [&]
            {
                return std::format("{} {}",
                                   MCFileSystem::ToUtf8(archive.Path.lexically_relative(MCHdArt::PackFolder())), name);
            },
            static_cast<uint64_t>(std::max(entry.RealSize, 0)));

        // Checked before the read, so a malformed pack can't make the game read a huge entry.
        if (!FitsFrameFile(entry))
        {
            return std::unexpected(std::format("{} is too large", name));
        }

        // A version 2 entry whose stream is kept unpacked from an earlier read (the readers', its packet's) needs no read.
        if (const std::shared_ptr<const std::vector<uint8_t>> kept = archive.File->KeptStreamOf(index); kept != nullptr)
        {
            use.Kind = MCFirstUseKind::Unpack;
            return MCHdArt::DecodeHdf(archive.File->EntryIn(index, *kept), width, height);
        }

        // Port-only: nor one whose stored bytes are held (MCHdArt::StartHold): it's unpacked from memory.
        if (const std::optional<MCFastFile::Held> held = archive.File->HeldOf(index); held.has_value())
        {
            use.Kind = MCFirstUseKind::Unpack;
            return DecodeEntry(*archive.File, index, held->Stored, name, width, height);
        }

        std::vector<uint8_t> stored;

        if (own)
        {
            stored = archive.File->ReadStored(index, *own);
        }
        else
        {
            std::scoped_lock lock(TheState().ArchiveFiles);
            stored = archive.File->ReadStored(index);
            KeepOpen(archive.File);
        }

        std::expected<MCHdArt::Frame, std::string> frame =
            DecodeEntry(*archive.File, index, stored, name, width, height);

        if (frame.has_value())
        {
            ReadAhead& ahead = TheState().Ahead;
            std::scoped_lock lock(ahead.Lock);
            KeepRead(ahead, from, index, index, std::move(stored));
        }

        return frame;
    }

    /// <summary>
    /// A frame just read: numbered <paramref name="id"/>, its baked shadow marked if it is an object's (its folder's
    /// <paramref name="bakedShadows"/>), else whether the pack marked one (MCHdArt::Frame::PaintedShadow).
    /// </summary>
    std::shared_ptr<MCHdArt::Frame> Finished(MCHdArt::Frame&& frame, bool bakedShadows, uint64_t id)
    {
        auto made = std::make_shared<MCHdArt::Frame>(std::move(frame));
        made->Id = id;

        if (bakedShadows)
        {
            // A version 2 frame's shadow is marked in the pack, by the same rule.
            if (!made->Marked)
            {
                MCHdArt::MarkBakedShadows(*made);
            }
        }
        else
        {
            for (size_t at = 1; at < made->Indices.size() && !made->PaintedShadow; at += MCHdArt::IndexBytes)
            {
                made->PaintedShadow = MCHdArt::InShadowMark(made->Indices[at]);
            }
        }

        return made;
    }

    /// <summary>
    /// The frame <paramref name="key"/> for a shape of <paramref name="width"/> x <paramref name="height"/>, numbered
    /// <paramref name="id"/>: its <c>.hdf</c> file, else its PNG pair, else its entry in an archive; none when the pack
    /// has no such frame, or what is wrong with the one it has.
    /// </summary>
    std::expected<std::shared_ptr<MCHdArt::Frame>, std::string> ReadFrame(const FrameKey& key, int32_t width,
                                                                          int32_t height, uint64_t id)
    {
        FrameFolder& folder = TheState().Folders.at(key.Folder);
        std::error_code error;

        // Port-only: art a fan campaign's package changed, which its HD hasn't made, draws as the original.
        if (folder.Unmade)
        {
            return nullptr;
        }

        // Loose frame files lie in a folder; an archive's, in none (a pack of archives costs no file checks a frame).
        if (!folder.Loose.has_value())
        {
            folder.Loose = IsDirectory(folder.Path);
        }

        const std::string frame = folder.Names == Naming::Hash ? HashName(key.Name) : NumberedName(key.Name);
        const std::filesystem::path path = folder.Path / frame;
        const bool loose = *folder.Loose;
        std::expected<MCHdArt::Frame, std::string> read = std::unexpected(std::string());

        if (const std::filesystem::path hdfPath = std::filesystem::path(path).concat(HdfExtension);
            loose && std::filesystem::is_regular_file(hdfPath, error))
        {
            auto bytes = ReadFile(hdfPath, MaxHdfBytes);

            if (!bytes)
            {
                return std::unexpected(bytes.error());
            }

            read = MCHdArt::DecodeHdf(*bytes, width, height);
        }
        else
        {
            const std::filesystem::path colorPath = std::filesystem::path(path).concat(PngExtension);

            if (!loose || !std::filesystem::is_regular_file(colorPath, error))
            {
                auto archived = ReadArchived(folder, frame, width, height);

                if (!archived)
                {
                    return std::unexpected(std::format("frame {}: {}", frame, archived.error()));
                }

                if (!archived->has_value())
                {
                    return nullptr;
                }

                return Finished(std::move(**archived), folder.BakedShadows, id);
            }

            // Sizes are checked before decoding, so a malformed pack can't make the game decode a huge picture.
            const std::filesystem::path indexPath =
                std::filesystem::path(path).concat(std::format("{}{}", IndexSuffix, PngExtension));
            const std::optional<std::pair<int32_t, int32_t>> declared = PngSize(colorPath);

            if (!declared.has_value() || PngSize(indexPath) != declared)
            {
                return std::unexpected(std::format("frame {}'s pictures aren't two PNGs of one size", frame));
            }

            const auto [declaredWidth, declaredHeight] = *declared;
            const int32_t scale = declaredWidth / std::max(width, 1);

            if (!FitsShape(declaredWidth, declaredHeight, scale, width, height))
            {
                return std::unexpected(
                    std::format("frame {} is {}x{}: not 1 to {} times the shape's {}x{}, or too large", frame,
                                declaredWidth, declaredHeight, MaxScale, width, height));
            }

            read = MCHdArt::FrameFromPngs(colorPath, indexPath, scale);
        }

        if (!read)
        {
            return std::unexpected(std::format("frame {}: {}", frame, read.error()));
        }

        return Finished(std::move(*read), folder.BakedShadows, id);
    }
}

auto MCHdArt::FrameFromPngs(const std::filesystem::path& colorPath, const std::filesystem::path& indexPath,
                            int32_t scale) -> std::expected<Frame, std::string>
{
    auto color = LoadRgba(colorPath);

    if (!color)
    {
        return std::unexpected(color.error());
    }

    auto index = LoadRgba(indexPath);

    if (!index)
    {
        return std::unexpected(index.error());
    }

    if (scale < 1 || scale > MaxScale || color->Width % scale != 0 || color->Height % scale != 0 ||
        index->Width != color->Width || index->Height != color->Height)
    {
        return std::unexpected(std::format("{} and {} are {}x{} and {}x{}: not one size, a whole {} times the original",
                                           MCFileSystem::ToUtf8(colorPath.filename()),
                                           MCFileSystem::ToUtf8(indexPath.filename()), color->Width, color->Height,
                                           index->Width, index->Height, scale));
    }

    Frame made;
    made.Width = color->Width;
    made.Height = color->Height;
    made.Scale = scale;
    made.Format = ColorFormat::Rgba8;
    made.Colors = std::move(color->Pixels);
    made.Blended = !index->Pixels.empty() && index->Pixels[2] == HoldsBlended;

    // Premultiplied, so the GPU's blend and filtering need no division.
    for (size_t at = 0; !made.Blended && at < made.Colors.size(); at += BytesPerPixel)
    {
        const uint32_t alpha = made.Colors[at + 3];

        for (size_t channel = 0; channel < 3; ++channel)
        {
            made.Colors[at + channel] = static_cast<uint8_t>((made.Colors[at + channel] * alpha + 127) / 255);
        }
    }

    const int32_t width = made.OriginalWidth();
    const int32_t height = made.OriginalHeight();
    made.Indices.resize(static_cast<size_t>(width) * height * IndexBytes);

    for (int32_t y = 0; y < height; ++y)
    {
        for (int32_t x = 0; x < width; ++x)
        {
            const size_t from =
                (static_cast<size_t>(y) * scale * index->Width + static_cast<size_t>(x) * scale) * BytesPerPixel;
            const size_t to = (static_cast<size_t>(y) * width + x) * IndexBytes;
            made.Indices[to] = index->Pixels[from];
            const uint8_t green = index->Pixels[from + 1];
            made.Indices[to + 1] = green == HasIndex || green == BakedShadow ? green : 0;
        }
    }

    return made;
}

std::vector<uint8_t> MCHdArt::EncodeHdf(const Frame& frame, const MCBc7::MCBc7Options& options)
{
    const std::vector<uint8_t> blocks = frame.Format != ColorFormat::Rgba8
                                            ? frame.Colors
                                            : MCBc7::Encode(frame.Colors, frame.Width, frame.Height, options);
    return MCHdfFile::Bytes({frame.Marked ? HdfMarkedVersion : HdfVersion,
                             frame.Format == ColorFormat::Bc5 ? HdfBc5 : (frame.Blended ? HdfBc7Blended : HdfBc7),
                             static_cast<uint32_t>(frame.Scale), static_cast<uint32_t>(frame.OriginalWidth()),
                             static_cast<uint32_t>(frame.OriginalHeight())},
                            blocks, frame.Indices);
}

auto MCHdArt::DecodeHdf(std::span<const uint8_t> bytes, int32_t width, int32_t height)
    -> std::expected<Frame, std::string>
{
    if (bytes.size() < HdfHeaderBytes || !std::equal(HdfMagic.begin(), HdfMagic.end(), bytes.begin()) ||
        (ReadLittle(bytes, 4, 2) != HdfVersion && ReadLittle(bytes, 4, 2) != HdfMarkedVersion) ||
        (ReadLittle(bytes, 6, 1) != HdfBc7 && ReadLittle(bytes, 6, 1) != HdfBc7Blended &&
         ReadLittle(bytes, 6, 1) != HdfBc5))
    {
        return std::unexpected(std::string("not a version 1 or 2 BC7 or BC5 HD frame"));
    }

    Frame frame;
    frame.Marked = ReadLittle(bytes, 4, 2) == HdfMarkedVersion;
    frame.Blended = ReadLittle(bytes, 6, 1) == HdfBc7Blended;
    frame.Scale = static_cast<int32_t>(ReadLittle(bytes, 7, 1));
    const auto originalWidth = static_cast<int32_t>(ReadLittle(bytes, 8, 2));
    const auto originalHeight = static_cast<int32_t>(ReadLittle(bytes, 10, 2));
    const size_t colorBytes = ReadLittle(bytes, 12, 4);
    frame.Width = originalWidth * frame.Scale;
    frame.Height = originalHeight * frame.Scale;

    if ((width != 0 || height != 0) && (originalWidth != width || originalHeight != height))
    {
        return std::unexpected(
            std::format("made for a {}x{} shape, not {}x{}", originalWidth, originalHeight, width, height));
    }

    const size_t blocks = static_cast<size_t>(MCBc7::Padded(frame.Width) / MCBc7::BlockSide) *
                          static_cast<size_t>(MCBc7::Padded(frame.Height) / MCBc7::BlockSide);
    // A relief map (BC5) carries no indices: its tile's colour frame has them.
    const bool relief = ReadLittle(bytes, 6, 1) == HdfBc5;
    const size_t indexBytes = relief ? 0 : static_cast<size_t>(originalWidth) * originalHeight * IndexBytes;

    if (!FitsShape(frame.Width, frame.Height, frame.Scale, originalWidth, originalHeight) ||
        colorBytes != blocks * MCBc7::BlockBytes || bytes.size() != HdfHeaderBytes + colorBytes + indexBytes)
    {
        return std::unexpected(std::format("a {}x{} frame at {}x with {} colour bytes in a {}-byte file", originalWidth,
                                           originalHeight, frame.Scale, colorBytes, bytes.size()));
    }

    frame.Format = relief ? ColorFormat::Bc5 : ColorFormat::Bc7;
    frame.Colors.assign(bytes.begin() + HdfHeaderBytes,
                        bytes.begin() + static_cast<ptrdiff_t>(HdfHeaderBytes + colorBytes));
    frame.Indices.assign(bytes.begin() + static_cast<ptrdiff_t>(HdfHeaderBytes + colorBytes), bytes.end());
    return frame;
}

void MCHdArt::MarkBakedShadows(Frame& frame)
{
    const int32_t width = frame.OriginalWidth();
    const int32_t height = frame.OriginalHeight();

    if (frame.Blended || frame.Marked || width <= 0 || height <= 0 ||
        frame.Indices.size() != static_cast<size_t>(width) * height * IndexBytes)
    {
        return;
    }

    // Per original pixel, with a one-pixel empty border so every walk below stays inside: what the art draws there.
    enum class Drawn : uint8_t
    {
        Empty,
        Black,
        Body,
    };

    const int32_t paddedWidth = width + 2;
    const int32_t paddedHeight = height + 2;
    const auto at = [paddedWidth](int32_t x, int32_t y) { return static_cast<size_t>(y) * paddedWidth + x; };
    std::vector<Drawn> drawn(static_cast<size_t>(paddedWidth) * paddedHeight, Drawn::Empty);

    for (int32_t y = 0; y < height; ++y)
    {
        for (int32_t x = 0; x < width; ++x)
        {
            const size_t from = (static_cast<size_t>(y) * width + x) * IndexBytes;

            if (frame.Indices[from + 1] == HasIndex)
            {
                drawn[at(x + 1, y + 1)] = frame.Indices[from] == BakedShadowIndex ? Drawn::Black : Drawn::Body;
            }
        }
    }

    // The body's outline, closed over one-pixel gaps (dilated, then eroded, by a 3 x 3 square).
    constexpr int32_t Reach = 1;
    const auto anyAround = [&](const std::vector<uint8_t>& mask, int32_t x, int32_t y, bool all)
    {
        for (int32_t dy = -Reach; dy <= Reach; ++dy)
        {
            for (int32_t dx = -Reach; dx <= Reach; ++dx)
            {
                const int32_t nx = x + dx;
                const int32_t ny = y + dy;
                const bool set = nx >= 0 && ny >= 0 && nx < paddedWidth && ny < paddedHeight && mask[at(nx, ny)] != 0;

                if (set != all)
                {
                    return !all;
                }
            }
        }

        return all;
    };

    std::vector<uint8_t> body(drawn.size());
    std::ranges::transform(drawn, body.begin(), [](Drawn pixel) { return pixel == Drawn::Body ? 1 : 0; });
    std::vector<uint8_t> grown(drawn.size());
    std::vector<uint8_t> closed(drawn.size());

    for (int32_t y = 0; y < paddedHeight; ++y)
    {
        for (int32_t x = 0; x < paddedWidth; ++x)
        {
            grown[at(x, y)] = anyAround(body, x, y, false) ? 1 : 0;
        }
    }

    for (int32_t y = 0; y < paddedHeight; ++y)
    {
        for (int32_t x = 0; x < paddedWidth; ++x)
        {
            closed[at(x, y)] = anyAround(grown, x, y, true) ? 1 : 0;
        }
    }

    // Holes filled: what the outside can't reach (4-connected) past the closed outline is inside it.
    constexpr std::array<std::pair<int32_t, int32_t>, 4> Sides = {{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
    std::vector<uint8_t> outside(drawn.size());
    std::vector<std::pair<int32_t, int32_t>> todo = {{0, 0}};
    outside[at(0, 0)] = 1;

    while (!todo.empty())
    {
        const auto [x, y] = todo.back();
        todo.pop_back();

        for (const auto [dx, dy] : Sides)
        {
            const int32_t nx = x + dx;
            const int32_t ny = y + dy;

            if (nx >= 0 && ny >= 0 && nx < paddedWidth && ny < paddedHeight && outside[at(nx, ny)] == 0 &&
                closed[at(nx, ny)] == 0)
            {
                outside[at(nx, ny)] = 1;
                todo.emplace_back(nx, ny);
            }
        }
    }

    // The black outside the outline, in groups (8-connected): a group touching at least as many empty pixels as drawn
    // ones (the black inside the outline counts as drawn) is shadow.
    std::vector<uint8_t> seen(drawn.size());
    std::vector<std::pair<int32_t, int32_t>> group;
    const auto shadowBlack = [&](int32_t x, int32_t y)
    { return drawn[at(x, y)] == Drawn::Black && outside[at(x, y)] != 0; };

    for (int32_t y = 1; y <= height; ++y)
    {
        for (int32_t x = 1; x <= width; ++x)
        {
            if (seen[at(x, y)] != 0 || !shadowBlack(x, y))
            {
                continue;
            }

            group.assign({{x, y}});
            seen[at(x, y)] = 1;
            int32_t empty = 0;
            int32_t art = 0;

            for (size_t next = 0; next < group.size(); ++next)
            {
                const auto [gx, gy] = group[next];

                for (const auto [dx, dy] : Sides)
                {
                    const Drawn side = drawn[at(gx + dx, gy + dy)];
                    empty += side == Drawn::Empty ? 1 : 0;
                    art += side != Drawn::Empty && !shadowBlack(gx + dx, gy + dy) ? 1 : 0;
                }

                for (int32_t dy = -1; dy <= 1; ++dy)
                {
                    for (int32_t dx = -1; dx <= 1; ++dx)
                    {
                        if (seen[at(gx + dx, gy + dy)] == 0 && shadowBlack(gx + dx, gy + dy))
                        {
                            seen[at(gx + dx, gy + dy)] = 1;
                            group.emplace_back(gx + dx, gy + dy);
                        }
                    }
                }
            }

            if (empty == 0 || empty < art)
            {
                continue;
            }

            for (const auto [gx, gy] : group)
            {
                frame.Indices[(static_cast<size_t>(gy - 1) * width + (gx - 1)) * IndexBytes + 1] = BakedShadow;
            }
        }
    }
}

namespace
{
    /// <summary>
    /// How a frame's colours are laid out, for copying a part of them: the bytes of a unit (a pixel, or a block of
    /// them), its side in HD pixels, and the units in a row; none for a format whose units can't be copied apart.
    /// </summary>
    struct ColorUnits
    {
        size_t Bytes = 0;
        int32_t Side = 1;
        size_t Wide = 0;
        size_t High = 0;
    };

    std::optional<ColorUnits> UnitsOf(const MCHdArt::Frame& frame)
    {
        ColorUnits units;

        switch (frame.Format)
        {
            case MCHdArt::ColorFormat::Rgba8:
                units.Bytes = static_cast<size_t>(BytesPerPixel);
                break;
            case MCHdArt::ColorFormat::Bc7:
            {
                units.Bytes = MCBc7::BlockBytes;
                units.Side = MCBc7::BlockSide;
                break;
            }
            case MCHdArt::ColorFormat::Bc5:
            default:
                return std::nullopt;
        }

        units.Wide = static_cast<size_t>((frame.Width + units.Side - 1) / units.Side);
        units.High = static_cast<size_t>((frame.Height + units.Side - 1) / units.Side);
        return units;
    }

    /// <summary>The bytes <paramref name="frame"/>'s colours take, laid out as UnitsOf says; none in another format.</summary>
    size_t ColorBytesOf(const MCHdArt::Frame& frame)
    {
        const std::optional<ColorUnits> units = UnitsOf(frame);
        return units.has_value() ? units->Wide * units->High * units->Bytes : 0;
    }
}

size_t MCHdArt::StoredBytes(const Frame& frame)
{
    return ColorBytesOf(frame) +
           static_cast<size_t>(frame.OriginalWidth()) * static_cast<size_t>(frame.OriginalHeight()) * IndexBytes;
}

MCHdArt::Frame MCHdArt::BlankFrame(const Frame& like, int32_t width, int32_t height)
{
    Frame blank;
    blank.Scale = like.Scale;
    blank.Format = like.Format;
    blank.Blended = like.Blended;
    blank.Width = width * like.Scale;
    blank.Height = height * like.Scale;
    blank.Colors.assign(ColorBytesOf(blank), 0);
    blank.Indices.assign(static_cast<size_t>(width) * height * IndexBytes, 0);
    return blank;
}

bool MCHdArt::CopyArea(const Frame& source, int32_t x, int32_t y, int32_t width, int32_t height, Frame& target,
                       int32_t toX, int32_t toY)
{
    const auto inside = [width, height](const Frame& frame, int32_t left, int32_t top)
    {
        return width > 0 && height > 0 && left >= 0 && top >= 0 && left + width <= frame.OriginalWidth() &&
               top + height <= frame.OriginalHeight() &&
               frame.Indices.size() == static_cast<size_t>(frame.OriginalWidth()) * frame.OriginalHeight() * IndexBytes;
    };

    const std::optional<ColorUnits> from = UnitsOf(source);
    const std::optional<ColorUnits> to = UnitsOf(target);

    if (source.Scale != target.Scale || source.Format != target.Format || !from.has_value() || !to.has_value() ||
        source.Scale % from->Side != 0 || !inside(source, x, y) || !inside(target, toX, toY) ||
        source.Colors.size() != from->Wide * from->High * from->Bytes ||
        target.Colors.size() != to->Wide * to->High * to->Bytes)
    {
        return false;
    }

    // The colours, a row of units at a time: each original pixel's HD pixels are whole units.
    const auto perPixel = static_cast<size_t>(source.Scale / from->Side);
    const size_t rowBytes = static_cast<size_t>(width) * perPixel * from->Bytes;

    for (size_t row = 0; row < static_cast<size_t>(height) * perPixel; ++row)
    {
        const size_t read =
            ((static_cast<size_t>(y) * perPixel + row) * from->Wide + static_cast<size_t>(x) * perPixel) * from->Bytes;
        const size_t write =
            ((static_cast<size_t>(toY) * perPixel + row) * to->Wide + static_cast<size_t>(toX) * perPixel) * to->Bytes;
        std::copy_n(source.Colors.begin() + static_cast<ptrdiff_t>(read), rowBytes,
                    target.Colors.begin() + static_cast<ptrdiff_t>(write));
    }

    // The indices, an original pixel each.
    for (int32_t row = 0; row < height; ++row)
    {
        const size_t read =
            (static_cast<size_t>(y + row) * static_cast<size_t>(source.OriginalWidth()) + static_cast<size_t>(x)) *
            IndexBytes;
        const size_t write =
            (static_cast<size_t>(toY + row) * static_cast<size_t>(target.OriginalWidth()) + static_cast<size_t>(toX)) *
            IndexBytes;
        std::copy_n(source.Indices.begin() + static_cast<ptrdiff_t>(read), static_cast<size_t>(width) * IndexBytes,
                    target.Indices.begin() + static_cast<ptrdiff_t>(write));
    }

    return true;
}

std::bitset<256> MCHdArt::DrawnColorsOf(std::span<const uint8_t> indices)
{
    std::bitset<256> colors;

    for (size_t at = 0; at + IndexBytes <= indices.size(); at += IndexBytes)
    {
        if (OriginalDrawsMark(indices[at + 1]))
        {
            colors.set(indices[at]);
        }
    }

    return colors;
}
