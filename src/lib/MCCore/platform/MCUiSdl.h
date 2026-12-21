#pragma once

#include <atomic>

#include "platform/MCSdlHandle.h"
#include "platform/MCUiDraws.h"

/// <summary>
/// Port-only: the remade menus' draws (platform/MCUiDraws.h) drawn by the graphics chip behind SDL's 2D renderer
/// (Direct3D 11 or 9, Metal, OpenGL), for the software renderer's presenter (MCSdlPresenter) on a machine without
/// Vulkan, whose chip still draws: the menus' triangles given to it as they are (SDL_RenderGeometry), each frame, as the
/// GPU renderer's menus are drawn (platform/MCUiGpu): colours premultiplied and blended so, a scissor its clip rectangle,
/// every draw on whole window pixels (<see cref="MCUiPlace"/>, CLASSIC's too: as the CPU draws them, so the picture
/// shown is the one read back, <see cref="MCSdlPresenter::ReadOverlay"/>). The CPU's drawing (platform/MCUiSoftware) is
/// left for SDL's own software renderer.
/// </summary>
/// <remarks>
/// A frame's draws are converted to SDL's vertices when they change (the menus hand out the same draws while nothing
/// changes), only from the first that differs from the last frame's (a mouse move: the cursor, drawn last), and pictures
/// are uploaded once, kept while their picture is (a live picture's frames written over one texture). A movie's frame
/// (<see cref="MCUiTexture::Movie"/>), which only the GPU renderer's menus are given, is left out. A reset of the chip
/// (SDL_EVENT_RENDER_DEVICE_RESET: Direct3D 11 lets go of every texture's texels) has them all made again.
/// </remarks>
class MCUiSdl
{
public:
    /// <summary>Draws with <paramref name="renderer"/>, which outlives this.</summary>
    explicit MCUiSdl(SDL_Renderer& renderer);
    ~MCUiSdl();
    MCUiSdl(const MCUiSdl&) = delete;
    MCUiSdl& operator=(const MCUiSdl&) = delete;

    /// <summary>
    /// Whether <paramref name="renderer"/> draws on a graphics chip (any of SDL's renderers but its software one), so
    /// the menus are drawn by it.
    /// </summary>
    static bool DrawsOnChip(SDL_Renderer& renderer);

    /// <summary>Why the menus weren't drawn.</summary>
    struct MCFailure
    {
        std::string What;
        /// <summary>Whether some of them were given to the renderer before (so the frame shows them, cut short).</summary>
        bool PartlyDrawn = false;
    };

    /// <summary>
    /// Draws <paramref name="draws"/> over the renderer's whole output (the caller turns its logical presentation off),
    /// their colours times <paramref name="shown"/> (the frame's fade: the colour scaled, the coverage kept); the
    /// renderer's clip rectangle, draw blend mode and colour scale are as they were after. Nothing is given to the
    /// renderer unless every texture is there to draw.
    /// </summary>
    std::expected<void, MCFailure> Draw(const std::shared_ptr<const MCUiDraws>& draws, float shown);

    /// <summary>Lets go of every texture and the vertices kept: the next <see cref="Draw"/> makes them again.</summary>
    void Forget();

    /// <summary>How many draws were converted so far (tests: none again while they're the same).</summary>
    uint64_t Converted() const { return _Converted; }
    /// <summary>The textures kept (tests: let go of with their pictures).</summary>
    size_t TexturesKept() const { return _Textures.size(); }

private:
    /// <summary>SDL's events as they're sent: a reset of this renderer's chip noted in <see cref="_Reset"/>.</summary>
    static bool SDLCALL Watch(void* self, SDL_Event* event);

    /// <summary>A picture's texture, kept while the picture is (by its number, or its live picture's).</summary>
    struct MCKept
    {
        std::weak_ptr<const MCUiTexture> Picture;
        MCSdlHandle<SDL_Texture> Texture;
        /// <summary>The picture whose texels it holds (a live picture's latest frame).</summary>
        uint64_t Shows = 0;
        int32_t Width = 0;
        int32_t Height = 0;
    };

    /// <summary>
    /// One draw as SDL takes it: its vertices and indices in the lists, its texture's key in <see cref="_Textures"/>
    /// (none: untextured; looked up as it's drawn, so a texture made again is the one drawn), its clip.
    /// </summary>
    struct MCRun
    {
        size_t FirstVertex = 0;
        int VertexCount = 0;
        size_t FirstIndex = 0;
        int IndexCount = 0;
        std::optional<uint64_t> Texture;
        /// <summary>Its picture's scaling (smooth or nearest; SDL takes a texture's with each draw).</summary>
        SDL_ScaleMode Scale = SDL_SCALEMODE_NEAREST;
        std::optional<SDL_Rect> Clip;
    };

    /// <summary>Where a draw's runs, vertices and indices begin in the lists.</summary>
    struct MCStart
    {
        size_t Runs = 0;
        size_t Vertices = 0;
        size_t Indices = 0;
    };

    /// <summary>
    /// <paramref name="draws"/> in <see cref="_Vertices"/>, <see cref="_Indices"/> and <see cref="_Runs"/>, their
    /// pictures uploaded: those the last converted began with kept, the rest converted.
    /// </summary>
    std::expected<void, std::string> Convert(const MCUiDraws& draws);
    /// <summary><paramref name="draw"/> added to the lists (nothing when it draws nothing).</summary>
    std::expected<void, std::string> ConvertOne(const MCUiDraw& draw, const SDL_Rect& window);
    /// <summary>
    /// The key of the texture showing <paramref name="picture"/> in <see cref="_Textures"/>, uploaded (or written over)
    /// when it isn't yet.
    /// </summary>
    std::expected<uint64_t, std::string> TextureOf(const std::shared_ptr<const MCUiTexture>& picture);
    /// <summary>
    /// A texture of <paramref name="picture"/>'s texels (streaming when <paramref name="live"/>), from a copy scaled down
    /// to the renderer's largest texture when it's larger.
    /// </summary>
    std::expected<MCSdlHandle<SDL_Texture>, std::string> Upload(const MCUiTexture& picture, bool live);

    SDL_Renderer& _Renderer;
    /// <summary>The renderer's window, whose resets are this chip's.</summary>
    SDL_WindowID _WindowId = 0;
    bool _Watching = false;
    /// <summary>Set by <see cref="Watch"/> (on whichever thread sent the event): every texture is made again.</summary>
    std::atomic<bool> _Reset{false};
    std::unordered_map<uint64_t, MCKept> _Textures;
    /// <summary>The draws converted last (the menus hand the same ones out again while nothing changes).</summary>
    std::shared_ptr<const MCUiDraws> _ConvertedDraws;
    /// <summary>Their draws, and where each one's begin in the lists.</summary>
    std::vector<MCUiDraw> _Kept;
    std::vector<MCStart> _Starts;
    /// <summary>Their window's size.</summary>
    SDL_Point _Window{};
    std::vector<SDL_Vertex> _Vertices;
    std::vector<int32_t> _Indices;
    std::vector<MCRun> _Runs;
    /// <summary>Each run's texture, found before any is drawn.</summary>
    std::vector<SDL_Texture*> _RunTextures;
    /// <summary>The renderer's largest texture side (0 until asked).</summary>
    int _LargestSide = 0;
    uint64_t _Converted = 0;
};
