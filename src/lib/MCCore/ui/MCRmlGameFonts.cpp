#include "stdafx.h"
#include "ui/MCRmlGameFonts.h"

#include "gui/MCFontGlyphs.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "lib/MCOptionalRef.h"
#include "platform/MCDisplay.h"
#include "platform/MCSharpPictures.h"
#include "platform/MCSharpText.h"
#include "platform/MCUiDraws.h"
#include "vfx/MCVfxFunctions.h"

#include <RmlUi/Core/FontMetrics.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/StringUtilities.h>

// RmlUi's own engine (FreeType), exported from its core, which serves every family but the game's.
#include "../../RmlUi-6.3/Source/Core/FontEngineDefault/FontEngineInterfaceDefault.h"

namespace
{
    /// <summary>A game font by its file's name without <c>.fnt</c>, as MCGuiSystem loads them.</summary>
    struct MCNamedFont
    {
        std::string_view Stem;
        std::reference_wrapper<std::shared_ptr<MCGuiFont>> Font;
    };

    /// <summary>The fonts MCGuiSystem::Start loads (gui/MCGuiSystem.cpp's files).</summary>
    const std::array<MCNamedFont, 26>& NamedFonts()
    {
        static const std::array<MCNamedFont, 26> fonts = {{
            {"blkfnt", BlackFont},       {"red", RedFont},           {"yellow", YellowFont},
            {"green", GreenFont},        {"blue", BlueFont},         {"gryfnt", GreyFont},
            {"white", WhiteFont},        {"dim", DimFont},           {"yelldrp", YellowDropFont},
            {"bluedrp", BlueDropFont},   {"blkfnt10", MedBlackFont}, {"red10", MedRedFont},
            {"yellow10", MedYellowFont}, {"green10", MedGreenFont},  {"blue10", MedBlueFont},
            {"gryfnt10", MedGreyFont},   {"white10", MedWhiteFont},  {"dim10", MedDimFont},
            {"blkfnt12", LgBlackFont},   {"red12", LgRedFont},       {"yellow12", LgYellowFont},
            {"green12", LgGreenFont},    {"blue12", LgBlueFont},     {"gryfnt12", LgGreyFont},
            {"white12", LgWhiteFont},    {"dim12", LgDimFont},
        }};
        return fonts;
    }

    /// <summary>The characters a VFX font's table can list.</summary>
    constexpr int32_t Characters = 256;
    /// <summary>The picture's texels a glyph's are kept apart by (its border's, or none), so a smooth sample at its edge
    /// reads only its own.</summary>
    constexpr int32_t Padding = 1;
    /// <summary>The glyph pictures' width; they grow down.</summary>
    constexpr int32_t PictureWidth = 1024;
    constexpr size_t RgbaBytes = 4;
    constexpr uint8_t Opaque = 255;
    /// <summary>A redraw's texel: its font byte (red) and coverage (green), MCSharpText::Redraw's.</summary>
    constexpr size_t ByteChannel = 0;
    constexpr size_t CoverageChannel = 1;
    /// <summary>The fields of a glyph picture's source after the scheme: font, drawing, colours.</summary>
    constexpr size_t SourceFields = 3;
    /// <summary>A drawing's word in a source, by MCLettering::MCWay; the last two have their Times after it.</summary>
    constexpr std::array<std::string_view, 4> WayWords = {"pixels", "sharp", "whole", "shapes"};
    constexpr std::string_view InkWord = "ink";
    constexpr char FieldMark = ':';

    using MCRmlGameFonts::MCLettering;
    using MCRmlGameFonts::MCPart;
    using MCWay = MCLettering::MCWay;

    /// <summary>The engine's state: the drawing chosen, the palette and the pictures made.</summary>
    struct MCState
    {
        /// <summary>By MCPart.</summary>
        std::array<MCLettering, 2> Letterings;
        uint64_t Palette = 0;
        /// <summary>The window's pixels a stage's pixel is shown over (SetStageScale).</summary>
        float StageScale = 1.0f;
        /// <summary>One more whenever the words are to be made again (RmlUi's GetVersion).</summary>
        int Version = 1;

        /// <summary>A layer of a glyph in its picture: the texels its cell's top-left lies at.</summary>
        struct MCLayerPlace
        {
            int32_t X = 0;
            int32_t Y = 0;
        };

        /// <summary>A character's glyph in a picture: its cell (the font's pixels) and its layers, back to front.</summary>
        struct MCGlyph
        {
            int32_t Columns = 0;
            int32_t Rows = 0;
            std::vector<MCLayerPlace> Layers;
        };

        /// <summary>A font's glyphs in one picture, drawn one way in one set of colours.</summary>
        struct MCPicture
        {
            std::shared_ptr<const MCUiTexture> Texture;
            int32_t Width = 0;
            int32_t Height = 0;
            /// <summary>The picture's texels a font pixel spans.</summary>
            int32_t Scale = 1;
            /// <summary>The whole window pixels a font pixel is drawn as; 0: as the stage's scale makes it.</summary>
            int32_t Whole = 0;
            /// <summary>
            /// The texels past a glyph's cell drawn with it, so an edge on the cell's side is blended both ways (the
            /// padding round it, clear).
            /// </summary>
            int32_t Margin = 0;
            std::array<MCGlyph, Characters> Glyphs;
        };

        std::map<std::string, MCPicture, std::less<>> Pictures;
    };

    MCState& State()
    {
        static MCState state;
        return state;
    }

    uint64_t PaletteKey(const std::array<MCVfxRgb, Characters>& palette)
    {
        // FNV-1a over the entries, a number for the picture's source.
        constexpr uint64_t Offset = 14695981039346656037ull;
        constexpr uint64_t Prime = 1099511628211ull;
        uint64_t key = Offset;

        for (const MCVfxRgb& entry : palette)
        {
            for (const uint8_t channel : {entry.R, entry.G, entry.B})
            {
                key = (key ^ channel) * Prime;
            }
        }

        return key;
    }

    /// <summary>A game font's bytes by its family's stem, if it's loaded.</summary>
    std::optional<std::span<const uint8_t>> FontBytes(std::string_view stem)
    {
        const auto& fonts = NamedFonts();
        const auto named = std::ranges::find(fonts, stem, &MCNamedFont::Stem);

        if (named == fonts.end() || named->Font.get() == nullptr)
        {
            return std::nullopt;
        }

        const std::span<const uint8_t> bytes = named->Font.get()->FontData.Bytes();

        if (!VfxFontFits(bytes))
        {
            return std::nullopt;
        }

        return bytes;
    }

    /// <summary>The source of a font's glyph picture: <c>mc-font:&lt;stem&gt;:&lt;drawing&gt;:&lt;colours&gt;</c>.</summary>
    std::string SourceOf(std::string_view stem, const MCLettering& lettering, bool ink, uint64_t palette)
    {
        const bool timed = lettering.Way == MCWay::Whole || lettering.Way == MCWay::Shapes;
        return std::format("{}{}{}{}{}{}{}", MCRmlGameFonts::Scheme, stem, FieldMark,
                           WayWords[static_cast<size_t>(lettering.Way)],
                           timed ? std::to_string(lettering.Times) : std::string(), FieldMark,
                           ink ? std::string(InkWord) : std::format("{:016x}", palette));
    }

    /// <summary>The drawing a source's field names (<see cref="WayWords"/>, and its Times); none: no drawing's.</summary>
    std::optional<MCLettering> LetteringNamed(std::string_view field)
    {
        for (size_t way = 0; way < WayWords.size(); ++way)
        {
            if (!field.starts_with(WayWords[way]))
            {
                continue;
            }

            MCLettering named{.Way = static_cast<MCWay>(way)};
            const std::string_view times = field.substr(WayWords[way].size());

            if (named.Way != MCWay::Whole && named.Way != MCWay::Shapes)
            {
                return times.empty() ? std::optional(named) : std::nullopt;
            }

            const auto [end, error] = std::from_chars(times.data(), times.data() + times.size(), named.Times);
            return error == std::errc() && end == times.data() + times.size() && named.Times > 0 ? std::optional(named)
                                                                                                 : std::nullopt;
        }

        return std::nullopt;
    }

    /// <summary>Places glyph layers left to right in rows of <see cref="PictureWidth"/>, growing down.</summary>
    class MCShelves
    {
    public:
        /// <summary>Where a box <paramref name="width"/> x <paramref name="height"/> (padding and all) goes.</summary>
        MCState::MCLayerPlace Place(int32_t width, int32_t height)
        {
            if (_X + width > PictureWidth)
            {
                _X = 0;
                _Y += _RowHeight;
                _RowHeight = 0;
            }

            const MCState::MCLayerPlace place{_X, _Y};
            _X += width;
            _RowHeight = std::max(_RowHeight, height);
            return place;
        }

        int32_t Height() const { return _Y + _RowHeight; }

    private:
        int32_t _X = 0;
        int32_t _Y = 0;
        int32_t _RowHeight = 0;
    };

    /// <summary>A layer's texels to copy in: <paramref name="width"/> x <paramref name="height"/>, premultiplied RGBA.</summary>
    struct MCLayerTexels
    {
        int32_t Width = 0;
        int32_t Height = 0;
        std::vector<uint8_t> Rgba;
        /// <summary>Whether its border runs on into the padding (a sharp layer behind the front one), else none.</summary>
        bool RunsOn = false;
    };

    /// <summary>
    /// A colour times a coverage, premultiplied: <paramref name="ink"/> white (the text's colour multiplies it), else
    /// the palette entry of font byte <paramref name="value"/>.
    /// </summary>
    std::array<uint8_t, RgbaBytes> Covered(bool ink, const std::array<MCVfxRgb, Characters>& palette, uint8_t value,
                                           uint8_t coverage)
    {
        const MCVfxRgb colour = ink ? MCVfxRgb{Opaque, Opaque, Opaque} : palette[value];
        const auto times = [coverage](uint8_t channel)
        { return static_cast<uint8_t>((static_cast<uint32_t>(channel) * coverage + Opaque / 2) / Opaque); };
        return {times(colour.R), times(colour.G), times(colour.B), coverage};
    }

    /// <summary>
    /// A glyph's layers as its picture holds them: its sharp redraws for <paramref name="strokes"/>, else its pixels,
    /// each <paramref name="scale"/> texels a side.
    /// </summary>
    std::vector<MCLayerTexels> LayersOf(const MCSharpPictures::MCFontGlyph& glyph,
                                        const MCSharpText::MCFontLayers& layers, bool strokes, int32_t scale, bool ink,
                                        const std::array<MCVfxRgb, Characters>& palette)
    {
        std::vector<MCLayerTexels> made;

        if (!strokes)
        {
            MCLayerTexels pixels{glyph.Pitch * scale, glyph.Height * scale, {}, false};
            pixels.Rgba.resize(static_cast<size_t>(pixels.Width) * static_cast<size_t>(pixels.Height) * RgbaBytes);

            for (int32_t y = 0; y < pixels.Height; ++y)
            {
                for (int32_t x = 0; x < pixels.Width; ++x)
                {
                    const uint8_t value =
                        glyph.Pixels[static_cast<size_t>(y / scale) * static_cast<size_t>(glyph.Pitch) +
                                     static_cast<size_t>(x / scale)];

                    if (value != MCSharpText::NoInk)
                    {
                        const size_t to =
                            (static_cast<size_t>(y) * static_cast<size_t>(pixels.Width) + static_cast<size_t>(x)) *
                            RgbaBytes;
                        std::ranges::copy(Covered(ink, palette, value, Opaque),
                                          pixels.Rgba.begin() + static_cast<ptrdiff_t>(to));
                    }
                }
            }

            made.push_back(std::move(pixels));
            return made;
        }

        const MCSharpPictures::MCGlyphPictures how =
            MCSharpPictures::GlyphPictures(glyph.Pixels, glyph.Pitch, glyph.Height, layers);
        std::vector<std::vector<uint8_t>> redrawn =
            MCSharpPictures::RedrawGlyph(glyph.Pixels, glyph.Pitch, glyph.Height, how);
        const int32_t width = glyph.Pitch * MCSharpText::Scale;
        const int32_t height = glyph.Height * MCSharpText::Scale;

        for (size_t layer = 0; layer < redrawn.size(); ++layer)
        {
            std::vector<uint8_t>& texels = redrawn[layer];

            if (texels.size() != static_cast<size_t>(width) * static_cast<size_t>(height) * RgbaBytes)
            {
                continue;
            }

            // Release 12's sharp glyph: the coverage between the texels round a place, coloured as the nearest texel's
            // font byte; a one-colour layer's premultiplied texels give the same between them.
            for (size_t at = 0; at < texels.size(); at += RgbaBytes)
            {
                const std::array<uint8_t, RgbaBytes> covered =
                    Covered(ink, palette, texels[at + ByteChannel], texels[at + CoverageChannel]);
                std::ranges::copy(covered, texels.begin() + static_cast<ptrdiff_t>(at));
            }

            made.push_back({width, height, std::move(texels), how.Layers.has_value() && how.Layers->RunsOn(layer)});
        }

        return made;
    }

    /// <summary>Copies <paramref name="layer"/> into <paramref name="rgba"/> with its padding at <paramref name="place"/>.</summary>
    void CopyLayer(std::vector<uint8_t>& rgba, const MCLayerTexels& layer, MCState::MCLayerPlace place)
    {
        for (int32_t y = -Padding; y < layer.Height + Padding; ++y)
        {
            for (int32_t x = -Padding; x < layer.Width + Padding; ++x)
            {
                const bool inside = x >= 0 && y >= 0 && x < layer.Width && y < layer.Height;

                if (!inside && !layer.RunsOn)
                {
                    continue;
                }

                const int32_t fromX = std::clamp(x, 0, layer.Width - 1);
                const int32_t fromY = std::clamp(y, 0, layer.Height - 1);
                const size_t from =
                    (static_cast<size_t>(fromY) * static_cast<size_t>(layer.Width) + static_cast<size_t>(fromX)) *
                    RgbaBytes;
                const size_t to =
                    (static_cast<size_t>(place.Y + y) * PictureWidth + static_cast<size_t>(place.X + x)) * RgbaBytes;
                std::copy_n(layer.Rgba.begin() + static_cast<ptrdiff_t>(from), RgbaBytes,
                            rgba.begin() + static_cast<ptrdiff_t>(to));
            }
        }
    }

    /// <summary>A font's glyphs in one picture, or why not.</summary>
    std::expected<MCState::MCPicture, std::string> MakePicture(std::string_view stem, const MCLettering& lettering,
                                                               bool ink,
                                                               const std::array<MCVfxRgb, Characters>& palette)
    {
        const std::optional<std::span<const uint8_t>> font = FontBytes(stem);

        if (!font.has_value())
        {
            return std::unexpected(std::format("the game's font {}.fnt isn't loaded", stem));
        }

        const bool strokes = lettering.Way == MCWay::Strokes;
        const bool shapes = lettering.Way == MCWay::Shapes;
        const MCSharpText::MCFontLayers layers = strokes ? MCSharpText::LayersOf(*font) : MCSharpText::MCFontLayers{};
        MCState::MCPicture picture;
        picture.Scale = strokes ? MCSharpText::Scale : (shapes ? lettering.Times : 1);
        picture.Whole = lettering.Way == MCWay::Whole ? lettering.Times : 0;
        picture.Margin = shapes ? Padding : 0;
        MCShelves shelves;
        std::vector<std::pair<MCState::MCLayerPlace, MCLayerTexels>> placed;
        const int32_t count = std::min(MCSharpPictures::FontGlyphCount(*font), Characters);

        for (int32_t character = 0; character < count; ++character)
        {
            const std::optional<MCSharpPictures::MCFontGlyph> glyph = MCSharpPictures::FontGlyph(*font, character);

            if (!glyph.has_value() || glyph->Pitch <= 0 || glyph->Height <= 0 ||
                std::ranges::all_of(glyph->Pixels, [](uint8_t value) { return value == MCSharpText::NoInk; }))
            {
                continue;
            }

            MCState::MCGlyph& kept = picture.Glyphs[static_cast<size_t>(character)];
            kept.Columns = glyph->Pitch;
            kept.Rows = glyph->Height;

            for (MCLayerTexels& layer : LayersOf(*glyph, layers, strokes, picture.Scale, ink, palette))
            {
                if (layer.Width + Padding * 2 > PictureWidth)
                {
                    return std::unexpected(std::format("character {} of the game's font {}.fnt is {} pixels wide",
                                                       character, stem, glyph->Pitch));
                }

                const MCState::MCLayerPlace box = shelves.Place(layer.Width + Padding * 2, layer.Height + Padding * 2);
                const MCState::MCLayerPlace place{box.X + Padding, box.Y + Padding};
                kept.Layers.push_back(place);
                placed.emplace_back(place, std::move(layer));
            }
        }

        picture.Width = PictureWidth;
        picture.Height = std::max(shelves.Height(), 1);
        std::vector<uint8_t> rgba(static_cast<size_t>(picture.Width) * static_cast<size_t>(picture.Height) * RgbaBytes);

        for (const auto& [place, layer] : placed)
        {
            CopyLayer(rgba, layer, place);
        }

        picture.Texture = MCRmlRecorder::MakeTexture(picture.Width, picture.Height, std::move(rgba), strokes || shapes);
        return picture;
    }

    /// <summary>The picture a source names, made the first time.</summary>
    std::expected<std::reference_wrapper<const MCState::MCPicture>, std::string> PictureOf(std::string_view source)
    {
        MCState& state = State();

        if (const auto found = state.Pictures.find(source); found != state.Pictures.end())
        {
            return std::cref(found->second);
        }

        // mc-font:<stem>:<drawing>:<colours>
        std::array<std::string_view, SourceFields> fields{};
        std::string_view rest = source.substr(MCRmlGameFonts::Scheme.size());

        for (size_t field = 0; field < SourceFields; ++field)
        {
            const size_t mark = field + 1 < SourceFields ? rest.find(FieldMark) : rest.size();

            if (mark == std::string_view::npos)
            {
                return std::unexpected(std::format("'{}' isn't a game font's glyphs", source));
            }

            fields[field] = rest.substr(0, mark);
            rest = rest.substr(std::min(mark + 1, rest.size()));
        }

        const std::optional<MCLettering> lettering = LetteringNamed(fields[1]);

        if (!lettering.has_value())
        {
            return std::unexpected(
                std::format("'{}' isn't a way the game's fonts are drawn ('{}')", fields[1], source));
        }

        const bool ink = fields[2] == InkWord;
        // A picture in palette colours is made in the palette now: its source names the one it was asked in, and the
        // words are made again (Refresh) when the palette changes.
        std::expected<MCState::MCPicture, std::string> made =
            MakePicture(fields[0], *lettering, ink, MCRmlGameFonts::PaletteNow());

        if (!made)
        {
            return std::unexpected(made.error());
        }

        return std::cref(state.Pictures.emplace(std::string(source), std::move(*made)).first->second);
    }

    /// <summary>A game font as RmlUi asked for it: its family's font, drawn in its own colours or the text's.</summary>
    struct MCFace
    {
        std::string Stem;
        bool Ink = false;
        MCPart Part = MCPart::Stage;
        std::vector<uint8_t> Bytes;
        Rml::FontMetrics Metrics{};
    };

    /// <summary>
    /// A family of the menus' own on the stage (StageSuffix): laid out by its metrics at the size asked for, drawn by the
    /// same family's letters at that size as the window shows it.
    /// </summary>
    struct MCStageFace
    {
        Rml::String Family;
        Rml::Style::FontStyle Style = Rml::Style::FontStyle::Normal;
        Rml::Style::FontWeight Weight = Rml::Style::FontWeight::Normal;
        int Size = 0;
        /// <summary>The letters its words were last made of and their version; one more whenever either is another.</summary>
        Rml::FontFaceHandle Letters = 0;
        int LettersVersion = 0;
        int Version = 1;
    };

    class MCEngine final : public Rml::FontEngineInterfaceDefault
    {
    public:
        Rml::FontFaceHandle GetFontFaceHandle(const Rml::String& family, Rml::Style::FontStyle style,
                                              Rml::Style::FontWeight weight, int size) override
        {
            if (!family.starts_with(MCRmlGameFonts::FamilyPrefix))
            {
                return family.ends_with(MCRmlGameFonts::StageSuffix)
                           ? OnStage(family.substr(0, family.size() - MCRmlGameFonts::StageSuffix.size()), style,
                                     weight, size)
                           : FontEngineInterfaceDefault::GetFontFaceHandle(family, style, weight, size);
            }

            if (const auto found = _ByFamily.find(family); found != _ByFamily.end())
            {
                return Handle(*found->second);
            }

            std::string_view stem = std::string_view(family).substr(MCRmlGameFonts::FamilyPrefix.size());
            const bool pane = stem.ends_with(MCRmlGameFonts::PaneSuffix);
            stem.remove_suffix(pane ? MCRmlGameFonts::PaneSuffix.size() : 0);
            const bool ink = stem.ends_with(MCRmlGameFonts::InkSuffix);
            stem.remove_suffix(ink ? MCRmlGameFonts::InkSuffix.size() : 0);
            const std::optional<std::span<const uint8_t>> bytes = FontBytes(stem);

            if (!bytes.has_value())
            {
                Rml::Log::Message(Rml::Log::LT_WARNING, "The game's font %.*s.fnt isn't loaded (family '%s')",
                                  static_cast<int>(stem.size()), stem.data(), family.c_str());
                return 0;
            }

            auto face = std::make_unique<MCFace>();
            face->Stem = std::string(stem);
            face->Ink = ink;
            face->Part = pane ? MCPart::Pane : MCPart::Stage;
            face->Bytes.assign(bytes->begin(), bytes->end());
            const auto height = static_cast<float>(VfxFontHeight(face->Bytes));
            face->Metrics.size = static_cast<int>(height);
            face->Metrics.ascent = height;
            face->Metrics.descent = 0.0f;
            face->Metrics.line_spacing = height;
            face->Metrics.x_height = height;
            face->Metrics.underline_position = 1.0f;
            face->Metrics.underline_thickness = 1.0f;
            face->Metrics.has_ellipsis = false;
            const Rml::FontFaceHandle handle = Handle(*face);
            _Faces.emplace(handle, face.get());
            _ByFamily.emplace(family, std::move(face));
            return handle;
        }

        Rml::FontEffectsHandle PrepareFontEffects(Rml::FontFaceHandle handle,
                                                  const Rml::FontEffectList& effects) override
        {
            // None on the stage: an effect is made for one size of a family's letters.
            return Ours(handle) != nullptr || Stage(handle).has_value()
                       ? 0
                       : FontEngineInterfaceDefault::PrepareFontEffects(handle, effects);
        }

        const Rml::FontMetrics& GetFontMetrics(Rml::FontFaceHandle handle) override
        {
            if (const MCFace* face = Ours(handle); face != nullptr)
            {
                return face->Metrics;
            }

            const MCOptionalRef<MCStageFace> stage = Stage(handle);
            return FontEngineInterfaceDefault::GetFontMetrics(
                stage.has_value() ? LettersOf(stage->get(), stage->get().Size) : handle);
        }

        int GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView string, const Rml::TextShapingContext& shaping,
                           Rml::Character prior) override
        {
            if (const MCOptionalRef<MCStageFace> stage = Stage(handle); stage.has_value())
            {
                return OnStagePixels(FontEngineInterfaceDefault::GetStringWidth(ShownLetters(stage->get()), string,
                                                                                Shown(shaping), prior));
            }

            const MCFace* face = Ours(handle);

            if (face == nullptr)
            {
                return FontEngineInterfaceDefault::GetStringWidth(handle, string, shaping, prior);
            }

            int width = 0;

            for (const uint8_t character : MCRmlGameFonts::Characters(std::string_view(string.begin(), string.end())))
            {
                width += VfxCharacterWidth(face->Bytes, character);
            }

            // As it's drawn, so what RmlUi puts after a line, or at its right, is by the letters.
            return MCRmlGameFonts::WidthShown(width, face->Part);
        }

        int GenerateString(Rml::RenderManager& render, Rml::FontFaceHandle handle, Rml::FontEffectsHandle effects,
                           Rml::StringView string, Rml::Vector2f position, Rml::ColourbPremultiplied colour,
                           float opacity, const Rml::TextShapingContext& shaping,
                           Rml::TexturedMeshList& meshes) override
        {
            if (const MCOptionalRef<MCStageFace> stage = Stage(handle); stage.has_value())
            {
                // Made at the window's size from the line's start, each of its pixels then one of the window's. The
                // meshes hold the text's lines before this one, already placed.
                std::vector<size_t> placed;
                std::ranges::transform(meshes, std::back_inserter(placed),
                                       [](const Rml::TexturedMesh& made) { return made.mesh.vertices.size(); });
                const int width = FontEngineInterfaceDefault::GenerateString(
                    render, ShownLetters(stage->get()), 0, string, {}, colour, opacity, Shown(shaping), meshes);
                placed.resize(meshes.size());

                for (size_t i = 0; i < meshes.size(); ++i)
                {
                    for (Rml::Vertex& vertex : std::span(meshes[i].mesh.vertices).subspan(placed[i]))
                    {
                        vertex.position = position + vertex.position / State().StageScale;
                    }
                }

                return OnStagePixels(width);
            }

            const MCFace* face = Ours(handle);

            if (face == nullptr)
            {
                return FontEngineInterfaceDefault::GenerateString(render, handle, effects, string, position, colour,
                                                                  opacity, shaping, meshes);
            }

            const MCState& state = State();
            const MCLettering& lettering = MCRmlGameFonts::Lettering(face->Part);
            const std::string source = SourceOf(face->Stem, lettering, face->Ink, state.Palette);
            const auto picture = PictureOf(source);
            const std::vector<uint8_t> characters =
                MCRmlGameFonts::Characters(std::string_view(string.begin(), string.end()));
            int advance = 0;

            if (!picture)
            {
                Rml::Log::Message(Rml::Log::LT_WARNING, "No glyphs for '%s': %s", source.c_str(),
                                  picture.error().c_str());

                for (const uint8_t character : characters)
                {
                    advance += VfxCharacterWidth(face->Bytes, character);
                }

                return MCRmlGameFonts::WidthShown(advance, face->Part);
            }

            const MCState::MCPicture& glyphs = picture->get();
            Rml::Mesh mesh;
            const auto u = [&glyphs](int32_t texel)
            { return static_cast<float>(texel) / static_cast<float>(glyphs.Width); };
            const auto v = [&glyphs](int32_t texel)
            { return static_cast<float>(texel) / static_cast<float>(glyphs.Height); };

            const float margin = static_cast<float>(glyphs.Margin) / static_cast<float>(glyphs.Scale);
            const float top = position.y - face->Metrics.ascent - margin;
            float lineLeft = position.x - margin;

            for (const uint8_t character : characters)
            {
                const MCState::MCGlyph& glyph = glyphs.Glyphs[character];

                // The recorder places a line by its first drawn glyph (Whole): spaces before it are as wide as the
                // letters are drawn, as WidthShown counts them.
                if (!glyph.Layers.empty() && !mesh)
                {
                    lineLeft += static_cast<float>(advance) * (lettering.Share - 1.0f);
                }

                const float left = lineLeft + static_cast<float>(advance);

                // Back to front, each over the one before, as release 12 drew a two-tone glyph's layers.
                for (const MCState::MCLayerPlace& layer : glyph.Layers)
                {
                    const auto first = static_cast<int>(mesh.vertices.size());
                    const float right = left + static_cast<float>(glyph.Columns) + margin * 2;
                    const float bottom = top + static_cast<float>(glyph.Rows) + margin * 2;
                    const int32_t start = layer.X - glyphs.Margin;
                    const int32_t high = layer.Y - glyphs.Margin;
                    const int32_t far = layer.X + glyph.Columns * glyphs.Scale + glyphs.Margin;
                    const int32_t low = layer.Y + glyph.Rows * glyphs.Scale + glyphs.Margin;
                    mesh.vertices.push_back({{left, top}, colour, {u(start), v(high)}});
                    mesh.vertices.push_back({{right, top}, colour, {u(far), v(high)}});
                    mesh.vertices.push_back({{right, bottom}, colour, {u(far), v(low)}});
                    mesh.vertices.push_back({{left, bottom}, colour, {u(start), v(low)}});
                    mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
                }

                advance += VfxCharacterWidth(face->Bytes, character);
            }

            if (mesh)
            {
                meshes.push_back({std::move(mesh), render.LoadTexture(source)});
            }

            return MCRmlGameFonts::WidthShown(advance, face->Part);
        }

        int GetVersion(Rml::FontFaceHandle handle) override
        {
            if (const MCOptionalRef<MCStageFace> found = Stage(handle); found.has_value())
            {
                MCStageFace& stage = found->get();
                const Rml::FontFaceHandle letters = ShownLetters(stage);
                const int version = FontEngineInterfaceDefault::GetVersion(letters);

                if (letters != stage.Letters || version != stage.LettersVersion)
                {
                    stage.Letters = letters;
                    stage.LettersVersion = version;
                    ++stage.Version;
                }

                return stage.Version;
            }

            return Ours(handle) != nullptr ? State().Version : FontEngineInterfaceDefault::GetVersion(handle);
        }

    private:
        /// <summary>The stage's own handle for <paramref name="family"/>; 0 where the family isn't loaded.</summary>
        Rml::FontFaceHandle OnStage(Rml::String family, Rml::Style::FontStyle style, Rml::Style::FontWeight weight,
                                    int size)
        {
            if (FontEngineInterfaceDefault::GetFontFaceHandle(family, style, weight, size) == 0)
            {
                return 0;
            }

            std::unique_ptr<MCStageFace>& face = _OnStage[{family, style, weight, size}];

            if (face == nullptr)
            {
                face = std::make_unique<MCStageFace>(
                    MCStageFace{.Family = std::move(family), .Style = style, .Weight = weight, .Size = size});
                _StageFaces.emplace(reinterpret_cast<Rml::FontFaceHandle>(face.get()), *face);
            }

            return reinterpret_cast<Rml::FontFaceHandle>(face.get());
        }

        MCOptionalRef<MCStageFace> Stage(Rml::FontFaceHandle handle) const
        {
            const auto found = _StageFaces.find(handle);
            return found != _StageFaces.end() ? MCOptionalRef<MCStageFace>(found->second) : std::nullopt;
        }

        Rml::FontFaceHandle LettersOf(const MCStageFace& face, int size)
        {
            return FontEngineInterfaceDefault::GetFontFaceHandle(face.Family, face.Style, face.Weight, size);
        }

        /// <summary>The letters <paramref name="face"/> is drawn by: its size as the window shows it.</summary>
        Rml::FontFaceHandle ShownLetters(const MCStageFace& face)
        {
            return LettersOf(
                face, std::max(static_cast<int>(std::lround(static_cast<float>(face.Size) * State().StageScale)), 1));
        }

        /// <summary><paramref name="shaping"/> of letters at the window's size: its spacing in the window's pixels.</summary>
        static Rml::TextShapingContext Shown(const Rml::TextShapingContext& shaping)
        {
            Rml::TextShapingContext shown = shaping;
            shown.letter_spacing *= State().StageScale;
            return shown;
        }

        /// <summary>The window's pixels <paramref name="width"/> in the stage's.</summary>
        static int OnStagePixels(int width)
        {
            return static_cast<int>(std::lround(static_cast<float>(width) / State().StageScale));
        }

        static Rml::FontFaceHandle Handle(const MCFace& face) { return reinterpret_cast<Rml::FontFaceHandle>(&face); }

        const MCFace* Ours(Rml::FontFaceHandle handle) const
        {
            const auto found = _Faces.find(handle);
            return found != _Faces.end() ? found->second : nullptr;
        }

        std::map<Rml::String, std::unique_ptr<MCFace>, std::less<>> _ByFamily;
        std::unordered_map<Rml::FontFaceHandle, const MCFace*> _Faces;
        std::map<std::tuple<Rml::String, Rml::Style::FontStyle, Rml::Style::FontWeight, int>,
                 std::unique_ptr<MCStageFace>>
            _OnStage;
        std::unordered_map<Rml::FontFaceHandle, std::reference_wrapper<MCStageFace>> _StageFaces;
    };
}

std::unique_ptr<Rml::FontEngineInterface> MCRmlGameFonts::MakeEngine()
{
    return std::make_unique<MCEngine>();
}

std::string MCRmlGameFonts::FamilyOf(const MCGuiFont& font, MCPart part)
{
    const auto& fonts = NamedFonts();
    const auto named =
        std::ranges::find_if(fonts, [&font](const MCNamedFont& named) { return named.Font.get().get() == &font; });
    return named != fonts.end() ? std::format("{}{}{}", FamilyPrefix, named->Stem,
                                              part == MCPart::Pane ? PaneSuffix : std::string_view())
                                : std::string();
}

bool MCRmlGameFonts::Names(std::string_view source)
{
    return source.starts_with(Scheme);
}

std::expected<MCRmlRecorder::MCLoaded, std::string> MCRmlGameFonts::Load(std::string_view source)
{
    const auto picture = PictureOf(source);

    if (!picture)
    {
        return std::unexpected(picture.error());
    }

    return MCRmlRecorder::MCLoaded{picture->get().Texture, picture->get().Width, picture->get().Height,
                                   picture->get().Whole};
}

void MCRmlGameFonts::Refresh(const MCLettering& stage, const MCLettering& pane)
{
    MCState& state = State();
    const std::array letterings = {stage, pane};
    const uint64_t palette = PaletteKey(PaletteNow());

    if (letterings != state.Letterings || palette != state.Palette)
    {
        state.Letterings = letterings;
        state.Palette = palette;
        ++state.Version;
    }
}

void MCRmlGameFonts::Refresh(const MCLettering& lettering)
{
    Refresh(lettering, lettering);
}

void MCRmlGameFonts::SetStageScale(float scale)
{
    // (The words are made again by their letters' own version: MCEngine::GetVersion.)
    State().StageScale = scale > 0.0f ? scale : 1.0f;
}

float MCRmlGameFonts::StageScale()
{
    return State().StageScale;
}

const MCRmlGameFonts::MCLettering& MCRmlGameFonts::Lettering(MCPart part)
{
    return State().Letterings[static_cast<size_t>(part)];
}

int MCRmlGameFonts::WidthShown(int width, MCPart part)
{
    return static_cast<int>(std::lround(static_cast<float>(width) * Lettering(part).Share));
}

int MCRmlGameFonts::WidthShown(const MCGuiFont& font, std::string_view text)
{
    return WidthShown(font.Width(text));
}

void MCRmlGameFonts::Forget()
{
    State().Pictures.clear();
}

std::vector<uint8_t> MCRmlGameFonts::Characters(std::string_view utf8)
{
    const std::string text = MCFontGlyphs::TextOf(utf8);
    return {text.begin(), text.end()};
}

std::array<MCVfxRgb, 256> MCRmlGameFonts::PaletteNow()
{
    std::array<MCVfxRgb, 256> palette{};

    if (HasGuiSystem() && GuiSystem().Display() != nullptr)
    {
        GuiSystem().Display()->GetPalette(0, palette);
        GuiSystem().BeforeGamma(palette);
    }

    return palette;
}
