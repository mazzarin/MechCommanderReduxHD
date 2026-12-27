#pragma once

#include "platform/MCUiDraws.h"
#include "ui/MCRmlLettering.h"

#include <RmlUi/Core/Types.h>
#include <RmlUi/Core/RenderInterface.h>

#include <map>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>

/// <summary>
/// Port-only (SPEC-menus.md, "How it's built"): RmlUi's render interface, recording a frame's draws
/// (platform/MCUiDraws.h) for the presenter to draw over the window: the GPU renderer's (MCVulkanPresenter) and the
/// software renderer's (MCSdlPresenter) each draw what is recorded here, the GPU's on a thread of its own after the game
/// has gone on. Geometry and pictures are kept as RmlUi compiles and loads them and are shared with the frames that draw
/// them, so letting go of one here never pulls it from under a frame. Only the basic draws, and CLASSIC's stage's
/// transform with the clip masks RmlUi clips its contents by (as scissors): no layers, filters or shaders, which the
/// menus' style sheets never ask for (RmlUi draws nothing for them).
/// </summary>
class MCRmlRecorder final : public Rml::RenderInterface
{
public:
    /// <summary>
    /// Port-only: the labels painted into one of 1998's pictures (WEIGHT:, CALLSIGN:, GUNNERY...), which its HD copy has
    /// drawn again in strokes: each one's own pixels, and what lies under it in the HD copy, so CLASSIC writes them over
    /// the picture as it writes its words (MCRmlGameFonts::MCLettering). Places are the 1998 picture's pixels.
    /// </summary>
    struct MCLabels
    {
        struct MCLabel
        {
            /// <summary>The label's letters and shadow.</summary>
            SDL_Rect Box{};
            /// <summary>The part of the picture laid over the painted label, the label's box and a little round it.</summary>
            SDL_Rect Under{};
            /// <summary>Where that part starts in <see cref="Ground"/> (its texels), and the box in <see cref="Letters"/>.</summary>
            SDL_Point GroundAt{};
            SDL_Point LettersAt{};
            /// <summary>Stands by its right end (its value is written after its colon), else by its left.</summary>
            bool Right = false;
        };

        /// <summary>What's under the labels, <see cref="Scale"/> texels a picture's pixel, clear past what it covers.</summary>
        std::shared_ptr<const MCUiTexture> Ground;
        int32_t Scale = 1;
        /// <summary>The labels' own pixels, a texel each.</summary>
        std::shared_ptr<const MCUiTexture> Letters;
        std::vector<MCLabel> Labels;
    };

    /// <summary>A picture a source names, and the size RmlUi is told it has (its parts are named in that size).</summary>
    struct MCLoaded
    {
        std::shared_ptr<const MCUiTexture> Texture;
        int32_t Width = 0;
        int32_t Height = 0;
        /// <summary>
        /// Port-only (CLASSIC's words, MCRmlGameFonts): how many whole window pixels a stage's pixel of it is drawn as
        /// (<see cref="Whole"/>), whatever the stage's transform makes it; 0: as the transform does.
        /// </summary>
        int32_t WholeTimes = 0;
        /// <summary>The labels painted into it, which CLASSIC's stage writes itself; none: none known.</summary>
        std::shared_ptr<const MCLabels> Labels;
    };

    /// <summary>What <see cref="LoadTexture"/> reads a picture's source with.</summary>
    using MCLoader = std::function<std::expected<MCLoaded, std::string>(std::string_view source)>;

    /// <summary>
    /// Port-only (stage 8): the scheme of a picture the game changes as it shows (<c>live:video</c>, the operation's
    /// video): RmlUi keeps one handle for it, and each draw takes the picture <see cref="ShowLive"/> gave it last (none
    /// yet: nothing drawn). A style sheet sizes its box, since RmlUi reads its size once, when it is first drawn.
    /// </summary>
    static constexpr std::string_view LiveScheme = "live:";
    /// <summary>How a font's letters made in play are named as a first use (GenerateTexture).</summary>
    static constexpr std::string_view LettersUse = "a menus' letters made";

    explicit MCRmlRecorder(MCLoader loader);
    ~MCRmlRecorder() override;

    /// <summary>Starts recording a frame over a window of <paramref name="width"/> x <paramref name="height"/> pixels.</summary>
    void Begin(int32_t width, int32_t height);

    /// <summary>The frame recorded since <see cref="Begin"/>, handed over; recording stops.</summary>
    std::shared_ptr<const MCUiDraws> Finish();

    /// <summary>
    /// A picture of <paramref name="pixels"/> (RGBA8, premultiplied), numbered anew; a frame of live picture
    /// <paramref name="live"/> (MCUiNewLive; none: 0).
    /// </summary>
    static std::shared_ptr<const MCUiTexture> MakeTexture(int32_t width, int32_t height, std::vector<uint8_t> pixels,
                                                          bool smooth, uint64_t live = 0);

    /// <summary>
    /// The live picture <paramref name="source"/> (<see cref="LiveScheme"/>) draws from now on; none: nothing (the
    /// picture let go of).
    /// </summary>
    void ShowLive(const std::string& source, std::shared_ptr<const MCUiTexture> picture);

    /// <summary>The geometry and pictures kept (tests: none once RmlUi has let go of them).</summary>
    size_t GeometryKept() const { return _Geometry.size(); }
    size_t TexturesKept() const { return _Textures.size(); }
    /// <summary>Those of the pictures kept read from a file (LoadTexture), not made (a font's letters).</summary>
    size_t PicturesKept() const { return _Read.size(); }

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions) override;
    void ReleaseTexture(Rml::TextureHandle texture) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;

    /// <summary>
    /// Port-only (CLASSIC's screens, SPEC-menus.md): the transform the draws after it go through (none: the window's
    /// pixels). CLASSIC's stage is laid out in 1998's pixels and scaled to the window by one, so its pictures and words
    /// land at 0.7.3's fractional places, which RmlUi's pixel-snapped boxes can't. Only 2D affine transforms are drawn
    /// as asked: a perspective's depth is left out.
    /// </summary>
    void SetTransform(const Rml::Matrix4f* transform) override;

    /// <summary>
    /// Port-only: RmlUi clips a transformed box's contents with a mask (its border box), drawn here as the scissor that
    /// bounds it in the window's pixels (a pixel is in when its centre is): exact for CLASSIC's axis-aligned stage. An
    /// inverse mask, or one with a radius, clips to its bounds' scissor too.
    /// </summary>
    void EnableClipMask(bool enable) override;
    void RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry,
                          Rml::Vector2f translation) override;

private:
    /// <summary>Keeps <paramref name="texture"/> under a new handle.</summary>
    Rml::TextureHandle Keep(std::shared_ptr<const MCUiTexture> texture);

    MCLoader _Loader;
    std::unordered_map<Rml::CompiledGeometryHandle, std::shared_ptr<const MCUiGeometry>> _Geometry;
    std::unordered_map<Rml::TextureHandle, std::shared_ptr<const MCUiTexture>> _Textures;
    /// <summary>The handles of those read from a file (PicturesKept).</summary>
    std::unordered_set<Rml::TextureHandle> _Read;
    /// <summary>The letters drawn leaning (<see cref="Leaning"/>), by their own handle.</summary>
    std::unordered_map<Rml::TextureHandle, std::shared_ptr<const MCUiTexture>> _Leaning;
    /// <summary>Those drawn in whole window pixels, and how many a stage's pixel is (MCLoaded::WholeTimes).</summary>
    std::unordered_map<Rml::TextureHandle, int32_t> _WholeTimes;
    /// <summary>The pictures with labels to write (MCLoaded::Labels), and each one's size as RmlUi has it.</summary>
    struct MCLabelled
    {
        std::shared_ptr<const MCLabels> Labels;
        Rml::Vector2f Size;
    };

    std::unordered_map<Rml::TextureHandle, MCLabelled> _Labelled;
    /// <summary>The live pictures' handles, by the source each stands for, and what each source shows now.</summary>
    std::unordered_map<Rml::TextureHandle, std::string> _LiveOf;
    std::unordered_map<std::string, std::shared_ptr<const MCUiTexture>> _Live;
    /// <summary>The next handle given out (0 is none, to RmlUi).</summary>
    uintptr_t _NextHandle = 1;
    /// <summary>The frame being recorded; none between frames.</summary>
    std::shared_ptr<MCUiDraws> _Frame;
    bool _ScissorOn = false;
    SDL_Rect _Scissor{};
    /// <summary>The transform set (<see cref="SetTransform"/>); none: the window's pixels.</summary>
    std::optional<Rml::Matrix4f> _Transform;
    /// <summary>The clip mask's bounds while one is on (<see cref="EnableClipMask"/>); empty: clips everything.</summary>
    bool _ClipOn = false;
    SDL_Rect _Clip{};

    /// <summary>A transformed draw's geometry kept for the next frame's same draw: its source, place and transform.</summary>
    struct MCTransformed
    {
        Rml::Vector2f Translation;
        Rml::Matrix4f Transform;
        int32_t WholeTimes = 0;
        std::shared_ptr<const MCUiGeometry> Geometry;
    };

    std::unordered_map<Rml::CompiledGeometryHandle, MCTransformed> _TransformedOf;

    /// <summary>A labelled picture's draw's labels kept for the next frame's same draw, as <see cref="MCTransformed"/> is.</summary>
    struct MCLabelsDrawn
    {
        Rml::Vector2f Translation;
        Rml::Matrix4f Transform;
        Rml::TextureHandle Texture = 0;
        MCRmlGameFonts::MCLettering Lettering;
        /// <summary>What's under them, then the letters; without a scissor (the picture's).</summary>
        std::vector<MCUiDraw> Draws;
        /// <summary>The window's pixels they reach over: a picture's slice that shows none of them draws none.</summary>
        SDL_Rect Over{};
    };

    std::unordered_map<Rml::CompiledGeometryHandle, MCLabelsDrawn> _LabelsOf;
    /// <summary>
    /// The labels' letters drawn larger for MCWay::Shapes: by their picture's number, the texels a pixel; a few sizes
    /// (<see cref="MostEnlarged"/>), all let go of when another window needs more.
    /// </summary>
    std::map<std::pair<uint64_t, int32_t>, std::shared_ptr<const MCUiTexture>> _Enlarged;
    /// <summary>A window's sizes at most: the stage's words, its enlarged part's, an enlarged card's.</summary>
    static constexpr size_t MostEnlarged = 3;

    /// <summary>
    /// The labels of picture <paramref name="texture"/> as <paramref name="geometry"/> shows it on CLASSIC's stage, drawn
    /// as its words are, that <paramref name="scissor"/> leaves any of; none when they're left as painted (no transform,
    /// or lettering that has none of its own).
    /// </summary>
    std::span<const MCUiDraw> LabelsOf(Rml::CompiledGeometryHandle geometry, const MCUiGeometry& source,
                                       Rml::Vector2f translation, Rml::TextureHandle texture,
                                       const std::optional<SDL_Rect>& scissor);
    std::vector<MCUiDraw> DrawLabels(const MCUiGeometry& source, Rml::Vector2f translation, const MCLabelled& picture,
                                     const MCRmlGameFonts::MCLettering& lettering);
    std::shared_ptr<const MCUiTexture> EnlargedLetters(const std::shared_ptr<const MCUiTexture>& letters,
                                                       int32_t times);

    /// <summary>
    /// The geometry <paramref name="geometry"/> moved by <paramref name="translation"/> through the transform; with
    /// <paramref name="wholeTimes"/>, in whole window pixels (<see cref="Whole"/>).
    /// </summary>
    std::shared_ptr<const MCUiGeometry> Transformed(Rml::CompiledGeometryHandle geometry, const MCUiGeometry& source,
                                                    Rml::Vector2f translation, int32_t wholeTimes);

    /// <summary>
    /// Port-only: lines of words as rectangles, four corners each from its top left (MCRmlGameFonts' glyph cells), each
    /// of the stage's pixels <paramref name="times"/> whole window pixels a side: a line starts on the window pixel
    /// nearest where the transform puts its first letter, in the middle of its height there.
    /// </summary>
    std::shared_ptr<MCUiGeometry> Whole(const MCUiGeometry& source, Rml::Vector2f translation, int32_t times) const;

    /// <summary>Port-only: whether the transform leans what it draws (a sheet's skewX).</summary>
    bool Leans() const;
    /// <summary>
    /// Port-only: the letters <paramref name="letters"/>, kept as <paramref name="handle"/>, filtered smoothly: leaning,
    /// each of their rows starts between pixels, and by the nearest one their edges are steps.
    /// </summary>
    std::shared_ptr<const MCUiTexture> Leaning(Rml::TextureHandle handle, const MCUiTexture& letters);

    /// <summary>The window pixels whose centres lie in the bounds of <paramref name="vertices"/> as drawn.</summary>
    SDL_Rect Covered(const MCUiGeometry& source, Rml::Vector2f translation) const;
};
