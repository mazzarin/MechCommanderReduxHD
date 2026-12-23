#include "stdafx.h"
#include "gui/MCGuiPort.h"
#include "gui/MCGuiSystem.h"
#include "lib/MCFatal.h"
#include "lib/MCFile.h"
#include "lib/MCPacketFile.h"
#include "main/MCGamePaths.h"
#include "ai/MCMoveGeometry.h"
#include "vfx/MCVfxFunctions.h"
#include "platform/MCBlockStore.h"
#include "sprite/MCShapeFile.h"

namespace
{
    /// <summary>
    /// A TGA as the game's pictures are (MCGuiPort::Init by name): its 16-bit width and height at +0x0c and +0x0e, a
    /// colour map of 256 colours (blue, green and red) after the 18-byte header, its 8-bit pixels after that, row by
    /// row.
    /// </summary>
    constexpr size_t TgaWidthAt = 0x0c;
    constexpr size_t TgaHeightAt = 0x0e;
    constexpr size_t TgaHeaderBytes = 0x12;
    constexpr size_t TgaPixelsAt = TgaHeaderBytes + std::tuple_size_v<MCTgaColors> * MCTgaColorBytes;
    static_assert(TgaPixelsAt == 0x312);
    constexpr uint8_t Opaque = 0xff;
    /// <summary>The colour index of a picture's pixels its file cuts off: a new bitmap's.</summary>
    constexpr uint8_t ClearedPixel = 0;

    /// <summary>
    /// Points <paramref name="window"/> and <paramref name="pane"/> at a <paramref name="width"/> x
    /// <paramref name="height"/> bitmap (the pane covers all of it).
    /// </summary>
    void SetExtent(MCWindow& window, std::weak_ptr<MCWindow> shared, MCPane& pane, int32_t width, int32_t height)
    {
        window.XMax = width - 1;
        window.YMax = height - 1;
        pane.Window = std::move(shared);
        pane.X1 = width - 1;
        pane.Y1 = height - 1;
    }

    /// <summary>
    /// Zeroed pixels for a <paramref name="width"/> x <paramref name="height"/> bitmap, none for none (the original
    /// heaps' allocation of 0 bytes failed).
    /// </summary>
    std::shared_ptr<uint8_t[]> AllocatePixels(int32_t width, int32_t height)
    {
        const auto size = static_cast<uint32_t>(width * height);
        return size != 0 ? std::make_shared<uint8_t[]>(size) : nullptr;
    }

    /// <summary>A picture with words painted in: its file's name (a ? any character) and their place.</summary>
    struct MCPaintedWords
    {
        std::string_view File;
        MCRect Place;
    };

    /// <summary>
    /// Port-only: the battle interface's pictures with words painted in 1998's small letters: the pilot's skills on the
    /// DATA page; ARMOR, FRONT, PAYLOAD and REAR, inside their frames; the ranges' C, S, M and L, in their boxes; the G
    /// LosTech has on GUARD's shield (1998's is bare there, as is its HD copy); TEAM on its side by the chat. A button's
    /// three pictures have them in one place.
    /// </summary>
    constexpr auto PaintedWords = std::to_array<MCPaintedWords>({
        {"mfddwn00.tga", {36, 44, 73, 77}},
        {"mfddb?00.tga", {1, 1, 30, 10}},
        {"mfddb?01.tga", {1, 1, 29, 10}},
        {"mfddb?02.tga", {1, 1, 39, 10}},
        {"mfddb?03.tga", {1, 1, 24, 10}},
        {"mfdcb?00.tga", {12, 7, 18, 14}},
        {"mfdcb?01.tga", {13, 7, 19, 14}},
        {"mfdcb?02.tga", {12, 7, 18, 14}},
        {"mfdcb?03.tga", {12, 7, 18, 14}},
        {"mfdcb?04.tga", {13, 7, 18, 12}},
        {"mfdsb?00.tga", {1, 1, 10, 24}},
    });

    /// <summary>
    /// Where picture <paramref name="fileName"/>, <paramref name="width"/> x <paramref name="height"/>, has words
    /// painted in (<see cref="PaintedWords"/>); none for one without, or too small for its place (a mod's).
    /// </summary>
    std::optional<MCRect> WordsIn(std::string_view fileName, int32_t width, int32_t height)
    {
        const auto alike = [](char wanted, char given) { return wanted == '?' || wanted == given; };
        const auto found = std::ranges::find_if(PaintedWords, [&](const MCPaintedWords& words)
                                                { return std::ranges::equal(words.File, fileName, alike); });

        if (found == PaintedWords.end() || found->Place.X1 >= width || found->Place.Y1 >= height)
        {
            return std::nullopt;
        }

        return found->Place;
    }
}

// aPort

MCGuiPort::~MCGuiPort()
{
    FreeBitmap();
}

auto MCGuiPort::MakeBitmap(int32_t width, int32_t height) -> int32_t
{
    if (_Window != nullptr)
    {
        MCRenderer::DestroyTexture(*_Window);
    }

    _Window = std::make_shared<MCWindow>();
    _Window->XMax = width - 1;
    _Window->YMax = height - 1;

    if (!_Screen)
    {
        _Window->Pixels = AllocatePixels(width, height);

        if (_Window->Pixels == nullptr)
        {
            return 3;
        }
    }

    _Pane = std::make_shared<MCPane>();
    SetExtent(*_Window, _Window, *_Pane, width, height);
    PortWidth = width;
    PortHeight = height;

    if (_Window->Pixels != nullptr)
    {
        MCRenderer::CreateTexture(*_Window, MCTextureUse::Dynamic);
    }

    return 0;
}

auto MCGuiPort::ResizeBitmap(int32_t width, int32_t height) -> int32_t
{
    // A view has no pixels to reallocate, and the screen port's are the display's.
    if (!_Screen && !IsView())
    {
        _Window->Pixels = AllocatePixels(width, height);
    }

    SetExtent(*_Window, _Window, *_Pane, width, height);
    PortWidth = width;
    PortHeight = height;
    MCRenderer::ResizeTexture(*_Window);
    return 0;
}

auto MCGuiPort::FreeBitmap() -> void
{
    if (_Window != nullptr)
    {
        MCRenderer::DestroyTexture(*_Window);
    }

    _Window.reset();
    _Pane.reset();
}

auto MCGuiPort::Init(int32_t width, int32_t height) -> int32_t
{
    if (width == PortWidth && height == PortHeight)
    {
        return 0;
    }

    return MakeBitmap(width, height);
}

auto MCGuiPort::InitScreen(int32_t width, int32_t height) -> void
{
    _Screen = true;
    MakeBitmap(width, height);
}

auto MCGuiPort::Init(int32_t artPacket) -> int32_t
{
    MCPacketFile& artFile = *GuiSystem().ArtFile;

    if (artFile.SeekPacket(artPacket) != 0)
    {
        Fatal(0, "Art packet not found");
    }

    const int32_t size = artFile.GetPacketSize();

    if (size <= 0)
    {
        Fatal(-2, "Bad child file in art.pak");
    }

    // Port-only: the packet read whole (the original read it as a child file of the art file's): with HD art's numbered
    // folders drawn, the pack's copy (MCShapeFile); else from the bytes held (MCGuiSystem holds them all), not the disk.
    std::vector<uint8_t> gif(static_cast<size_t>(size));

    if (MCShapeFile::ReadPacket(artFile, artPacket, gif) != size)
    {
        Fatal(0, "Cant open child file.");
    }

    // The game's own art: a picture it can't draw means a damaged install, which it can't run without.
    const std::expected<int32_t, std::string> resolution = VfxGifResolution(gif);

    if (!resolution.has_value())
    {
        Fatal(-2, "Bad picture in art.pak: ", resolution.error());
    }

    const auto dimensions = static_cast<uint32_t>(*resolution);
    const int32_t result = Init(static_cast<int32_t>(dimensions >> 16), static_cast<int32_t>(dimensions & 0xffff));

    if (result != 0)
    {
        return result;
    }

    // The layout was checked above, so the draw refuses nothing.
    static_cast<void>(VfxGifDraw(*_Pane, gif));
    return 0;
}

auto MCGuiPort::Init(std::string_view fileName, MCOptionalRef<MCTgaColors> colors) -> int32_t
{
    std::string path;
    // Port-only: with HD art's numbered folders drawn, the pack's copy of the picture (MCShapeFile).
    MCShapeFile file;
    bool opened = false;

    // The expansion's planet (1) has its own copy of some pictures, named with an "x_" prefix ("%sx_%s" in MCX.EXE).
    if (CurPlanet == 1)
    {
        path = std::format("{}x_{}", std::string_view(ArtPath), fileName);
        opened = file.Open(path) == 0;
    }

    if (!opened)
    {
        path = std::format("{}{}", std::string_view(ArtPath), fileName);

        if (file.Open(path) != 0)
        {
            path = fileName;

            if (file.Open(path) != 0)
            {
                GeneralMsg(std::format("Error reading '{}'", path));
            }
        }
    }

    const uint32_t size = file.FileSize();

    // OB-278 (fixed): a file too short for the header is one that can't be read, as an empty one (the original read
    // the picture's size from past its end).
    if (size < TgaHeaderBytes)
    {
        GeneralMsg(std::format("Error reading '{}'", path));
    }

    std::vector<uint8_t> data(size);
    file.Read(data);
    file.Close();
    int16_t tgaWidth = 0;
    int16_t tgaHeight = 0;
    std::memcpy(&tgaWidth, data.data() + TgaWidthAt, sizeof(tgaWidth));
    std::memcpy(&tgaHeight, data.data() + TgaHeightAt, sizeof(tgaHeight));
    const int32_t width = tgaWidth;
    const int32_t height = tgaHeight;

    // OB-278 (fixed): a header giving no picture can't be read either (the original sized a port by it).
    if (width <= 0 || height <= 0)
    {
        GeneralMsg(std::format("Error reading '{}': its header gives a {} by {} picture", path, width, height));
    }

    const int32_t result = Init(width, height);

    if (result != 0)
    {
        Fatal(result, std::format("Failed trying to create a {} by {} aPort with dataBuffer", width, height));
    }

    // OB-278 (fixed): a file cut short (a fan campaign's tactical map, Darkest Hours' X-Ray 01/01) draws the rows it
    // holds, the rest blank, and says so in the log (the original copied the whole picture, reading past the file).
    const auto rowBytes = static_cast<size_t>(width);
    const size_t pictureBytes = rowBytes * static_cast<size_t>(height);
    const std::span<const uint8_t> held = std::span<const uint8_t>(data).subspan(std::min(data.size(), TgaPixelsAt));
    const size_t rows = std::min(held.size(), pictureBytes) / rowBytes;

    if (held.size() < pictureBytes)
    {
        SDL_Log("%s", std::format("'{}' is cut short: {} bytes of its {} by {} picture's {}; {} of its {} rows drawn, "
                                  "the rest blank",
                                  path, size, width, height, TgaPixelsAt + pictureBytes, rows, height)
                          .c_str());
    }

    if (const std::shared_ptr<MCTexture> texture = _Window->Texture.lock(); texture != nullptr)
    {
        const std::span<uint8_t> pixels = MCRenderer::LockTexture(*texture);
        const size_t drawn = std::min(rows * rowBytes, pixels.size());
        std::copy_n(held.begin(), drawn, pixels.begin());
        std::ranges::fill(pixels.subspan(drawn), ClearedPixel);
        MCRenderer::UnlockTexture(*texture);
        texture->Words = WordsIn(fileName, width, height);
    }

    // Port-only (Redux HD): the colour map.
    if (colors.has_value())
    {
        colors->get() = ReadTgaColors(data);
    }

    return 0;
}

auto MCGuiPort::Resize(int32_t width, int32_t height) -> int32_t
{
    return ResizeBitmap(width, height);
}

auto MCGuiPort::InitView(int32_t width, int32_t height) -> int32_t
{
    if (IsView() && width == PortWidth && height == PortHeight)
    {
        return 0;
    }

    FreeBitmap();
    _Window = std::make_shared<MCWindow>();
    _Pane = std::make_shared<MCPane>();
    _Window->View.emplace();
    SetExtent(*_Window, _Window, *_Pane, width, height);
    PortWidth = width;
    PortHeight = height;
    return 0;
}

auto MCGuiPort::OpenView(std::shared_ptr<MCWindow> target, int32_t x, int32_t y, const MCRect& scissor,
                         bool keyTransparent) -> void
{
    MCView& view = View();
    view.OriginX = x;
    view.OriginY = y;
    view.Scissor = scissor;
    view.KeyTransparent = keyTransparent;

    // A view as the target (a block drawn in place, see lBlockPort): the view lands on that view's target, moved by
    // its origin and cut to its scissor; shut when it is.
    if (target != nullptr && target->View.has_value())
    {
        const MCView& outer = *target->View;

        if (outer.Target == nullptr || !outer.Open())
        {
            view.Target = nullptr;
            CloseView();
            return;
        }

        view.Target = outer.Target;
        view.OriginX += outer.OriginX;
        view.OriginY += outer.OriginY;
        view.Scissor.X0 = std::max({scissor.X0, 0}) + outer.OriginX;
        view.Scissor.Y0 = std::max({scissor.Y0, 0}) + outer.OriginY;
        view.Scissor.X1 = std::min(scissor.X1, target->XMax) + outer.OriginX;
        view.Scissor.Y1 = std::min(scissor.Y1, target->YMax) + outer.OriginY;
        view.Scissor.X0 = std::max(view.Scissor.X0, outer.Scissor.X0);
        view.Scissor.Y0 = std::max(view.Scissor.Y0, outer.Scissor.Y0);
        view.Scissor.X1 = std::min(view.Scissor.X1, outer.Scissor.X1);
        view.Scissor.Y1 = std::min(view.Scissor.Y1, outer.Scissor.Y1);
        view.KeyTransparent = keyTransparent || outer.KeyTransparent;
        return;
    }

    view.Target = std::move(target);
}

auto MCGuiPort::OpenViewOn(const MCPane& dest, int32_t xPos, int32_t yPos, bool keyTransparent) -> void
{
    // The block in the destination window's coordinates: the pane cut to its window, and to the view's size.
    std::shared_ptr<MCWindow> target = dest.Window.lock();

    if (target == nullptr)
    {
        CloseView();
        return;
    }

    const int32_t originX = dest.X0 + xPos;
    const int32_t originY = dest.Y0 + yPos;
    const MCRect scissor{std::max({dest.X0, 0, originX}), std::max({dest.Y0, 0, originY}),
                         std::min({dest.X1, target->XMax, originX + PortWidth - 1}),
                         std::min({dest.Y1, target->YMax, originY + PortHeight - 1})};
    OpenView(std::move(target), originX, originY, scissor, keyTransparent);
}

auto MCGuiPort::CopyTo(const MCPane& dest, int32_t xPos, int32_t yPos, bool transparent) const -> void
{
    // A view has no picture to copy (its owner draws itself in the frame pass).
    if (IsView())
    {
        return;
    }

    if (transparent)
    {
        DrawTransparent(dest, *_Window, xPos, yPos, _Window->XMax + 1, _Window->YMax + 1);
        return;
    }

    VfxPaneCopy(*_Pane, 0, 0, dest, xPos, yPos, -1);
}

auto ReadTgaColors(std::span<const uint8_t> data) -> MCTgaColors
{
    MCTgaColors colors;
    colors.fill(SDL_Color{0, 0, 0, Opaque});

    for (size_t entry = 0; entry < colors.size(); entry++)
    {
        const size_t at = TgaHeaderBytes + entry * MCTgaColorBytes;

        if (data.size() < at + MCTgaColorBytes)
        {
            break;
        }

        const std::span<const uint8_t> color = data.subspan(at, MCTgaColorBytes);
        colors[entry] = SDL_Color{color[2], color[1], color[0], Opaque};
    }

    return colors;
}

auto ReadTgaPalette(std::span<const uint8_t> data) -> MCTgaPalette
{
    // The game's palette holds 6 bits of each 8-bit component.
    constexpr int32_t ToSixBits = 2;
    const MCTgaColors colors = ReadTgaColors(data);
    MCTgaPalette palette{};

    for (size_t entry = 0; entry < colors.size(); entry++)
    {
        palette[entry * MCTgaColorBytes] = static_cast<uint8_t>(colors[entry].r >> ToSixBits);
        palette[entry * MCTgaColorBytes + 1] = static_cast<uint8_t>(colors[entry].g >> ToSixBits);
        palette[entry * MCTgaColorBytes + 2] = static_cast<uint8_t>(colors[entry].b >> ToSixBits);
    }

    return palette;
}

// aScrollPort

auto MCGuiScrollPort::Init(int32_t width, int32_t height) -> int32_t
{
    return MakeBitmap(width, height);
}

auto MCGuiScrollPort::Resize(int32_t width, int32_t height) -> int32_t
{
    return ResizeBitmap(width, height);
}
