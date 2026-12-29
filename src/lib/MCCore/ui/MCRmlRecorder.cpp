#include "stdafx.h"
#include "ui/MCRmlRecorder.h"
#include "lib/MCFirstUse.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlGameFonts.h"

#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/Vertex.h>

namespace
{
    /// <summary>The bytes of an RGBA8 pixel.</summary>
    constexpr size_t PixelBytes = 4;
    /// <summary>A rectangle's corners in a line of words, from its top left clockwise.</summary>
    constexpr size_t Corners = 4;
    constexpr size_t BottomRight = 2;
    constexpr size_t BottomLeft = 3;
    /// <summary>How far a picture's size may be from its own (1), or its width's from its height's, and count as that.</summary>
    constexpr float MostStretch = 0.01f;
    /// <summary>
    /// The least a picture's pixel is, in the window's, for one shown enlarged (the operation's card) to have its labels
    /// written, each pixel its true size; below, they stay as painted.
    /// </summary>
    constexpr float LeastEnlarged = 3.0f;
    /// <summary>
    /// The rows of the labels' font (WHITE.FNT's height): a label stands in a row of the stage as a word of it does, so
    /// it's level with the value written beside it.
    /// </summary>
    constexpr float LabelRows = 8.0f;

    /// <summary>
    /// How many times its own size a picture's part <paramref name="part"/> is shown at in <paramref name="shown"/>, each
    /// way: 1 exactly when it's as good as that; none when it's smaller, or stretched one way more than the other.
    /// </summary>
    std::optional<Rml::Vector2f> Enlarged(Rml::Vector2f shown, Rml::Vector2f part)
    {
        if (part.x <= 0.0f || part.y <= 0.0f)
        {
            return std::nullopt;
        }

        const Rml::Vector2f times = shown / part;

        if (std::abs(times.x - 1.0f) <= MostStretch && std::abs(times.y - 1.0f) <= MostStretch)
        {
            return Rml::Vector2f(1.0f, 1.0f);
        }

        return times.x > 1.0f && std::abs(times.x - times.y) <= MostStretch * times.x ? std::optional(times)
                                                                                      : std::nullopt;
    }

    /// <summary>A rectangle from <paramref name="from"/> to <paramref name="to"/> showing its texture's part between two places.</summary>
    void AddRectangle(MCUiGeometry& geometry, Rml::Vector2f from, Rml::Vector2f to, Rml::Vector2f textureFrom,
                      Rml::Vector2f textureTo, const std::array<uint8_t, 4>& colour)
    {
        const auto first = static_cast<int32_t>(geometry.Vertices.size());
        geometry.Vertices.push_back({from.x, from.y, colour, textureFrom.x, textureFrom.y});
        geometry.Vertices.push_back({to.x, from.y, colour, textureTo.x, textureFrom.y});
        geometry.Vertices.push_back({to.x, to.y, colour, textureTo.x, textureTo.y});
        geometry.Vertices.push_back({from.x, to.y, colour, textureFrom.x, textureTo.y});
        geometry.Indices.insert(geometry.Indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
    }
}

MCRmlRecorder::MCRmlRecorder(MCLoader loader) : _Loader(std::move(loader))
{
}

MCRmlRecorder::~MCRmlRecorder() = default;

void MCRmlRecorder::Begin(int32_t width, int32_t height)
{
    _Frame = std::make_shared<MCUiDraws>();
    _Frame->Width = width;
    _Frame->Height = height;
    _ScissorOn = false;
    _Transform.reset();
    _ClipOn = false;
}

std::shared_ptr<const MCUiDraws> MCRmlRecorder::Finish()
{
    return std::exchange(_Frame, nullptr);
}

std::shared_ptr<const MCUiTexture> MCRmlRecorder::MakeTexture(int32_t width, int32_t height,
                                                              std::vector<uint8_t> pixels, bool smooth, uint64_t live)
{
    return MCUiMakeTexture(width, height, std::move(pixels), smooth, live);
}

Rml::CompiledGeometryHandle MCRmlRecorder::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                           Rml::Span<const int> indices)
{
    auto geometry = std::make_shared<MCUiGeometry>();
    geometry->Vertices.reserve(vertices.size());

    for (const Rml::Vertex& vertex : vertices)
    {
        geometry->Vertices.push_back(MCUiVertex{
            .X = vertex.position.x,
            .Y = vertex.position.y,
            .Color = {vertex.colour.red, vertex.colour.green, vertex.colour.blue, vertex.colour.alpha},
            .U = vertex.tex_coord.x,
            .V = vertex.tex_coord.y,
        });
    }

    geometry->Indices.assign(indices.begin(), indices.end());
    const Rml::CompiledGeometryHandle handle = _NextHandle++;
    _Geometry.emplace(handle, std::move(geometry));
    return handle;
}

void MCRmlRecorder::RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                                   Rml::TextureHandle texture)
{
    const auto found = _Geometry.find(geometry);

    if (_Frame == nullptr || found == _Geometry.end())
    {
        return;
    }

    MCUiDraw draw{.Geometry = found->second, .X = translation.x, .Y = translation.y};

    if (_Transform.has_value())
    {
        const auto whole = _WholeTimes.find(texture);
        draw = MCUiDraw{.Geometry = Transformed(geometry, *found->second, translation,
                                                whole != _WholeTimes.end() ? whole->second : 0),
                        .Exact = true};
    }

    if (const auto live = _LiveOf.find(texture); live != _LiveOf.end())
    {
        const auto shown = _Live.find(live->second);

        // A live picture not given one yet draws nothing.
        if (shown == _Live.end() || shown->second == nullptr)
        {
            return;
        }

        draw.Texture = shown->second;
    }
    else if (texture != 0)
    {
        const auto picture = _Textures.find(texture);

        // A picture that couldn't be read (LoadTexture logged why) draws nothing, as RmlUi's own back ends do.
        if (picture == _Textures.end())
        {
            return;
        }

        // A picture read keeps the sampling it was read with: only the letters RmlUi makes are drawn 1:1.
        draw.Texture = !_Read.contains(texture) && Leans() ? Leaning(texture, *picture->second) : picture->second;
    }

    if (_ScissorOn)
    {
        draw.Scissor = _Scissor;
    }

    if (_ClipOn)
    {
        SDL_Rect clipped{};
        draw.Scissor = draw.Scissor.has_value() && SDL_GetRectIntersection(&*draw.Scissor, &_Clip, &clipped)
                           ? clipped
                           : (draw.Scissor.has_value() ? SDL_Rect{} : _Clip);
    }

    const std::optional<SDL_Rect> scissor = draw.Scissor;
    _Frame->Draws.push_back(std::move(draw));

    for (MCUiDraw label : LabelsOf(geometry, *found->second, translation, texture, scissor))
    {
        label.Scissor = scissor;
        _Frame->Draws.push_back(std::move(label));
    }
}

void MCRmlRecorder::ReleaseGeometry(Rml::CompiledGeometryHandle geometry)
{
    _Geometry.erase(geometry);
    _TransformedOf.erase(geometry);
    _LabelsOf.erase(geometry);
}

Rml::TextureHandle MCRmlRecorder::Keep(std::shared_ptr<const MCUiTexture> texture)
{
    const Rml::TextureHandle handle = _NextHandle++;
    _Textures.emplace(handle, std::move(texture));
    return handle;
}

Rml::TextureHandle MCRmlRecorder::LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source)
{
    if (source.starts_with(LiveScheme))
    {
        // Its size as it shows now, else a pixel's (its box is sized by the style sheet).
        const auto shown = _Live.find(source);
        const bool has = shown != _Live.end() && shown->second != nullptr;
        textureDimensions = has ? Rml::Vector2i(shown->second->Width, shown->second->Height) : Rml::Vector2i(1, 1);
        const Rml::TextureHandle handle = _NextHandle++;
        _LiveOf.emplace(handle, source);
        return handle;
    }

    std::expected<MCLoaded, std::string> loaded = _Loader ? _Loader(source) : std::unexpected("no picture loader");

    if (!loaded)
    {
        Rml::Log::Message(Rml::Log::LT_WARNING, "Can't load the picture '%s': %s", source.c_str(),
                          loaded.error().c_str());
        return 0;
    }

    textureDimensions = Rml::Vector2i(loaded->Width, loaded->Height);
    const Rml::TextureHandle handle = Keep(std::move(loaded->Texture));
    _Read.insert(handle);

    if (loaded->WholeTimes > 0)
    {
        _WholeTimes.emplace(handle, loaded->WholeTimes);
    }

    if (loaded->Labels != nullptr)
    {
        _Labelled.emplace(handle, MCLabelled{std::move(loaded->Labels), Rml::Vector2f(textureDimensions)});
    }

    return handle;
}

Rml::TextureHandle MCRmlRecorder::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions)
{
    const size_t bytes = static_cast<size_t>(std::max(sourceDimensions.x, 0)) *
                         static_cast<size_t>(std::max(sourceDimensions.y, 0)) * PixelBytes;

    if (bytes == 0 || source.size() < bytes)
    {
        Rml::Log::Message(Rml::Log::LT_WARNING, "A %dx%d picture made of %zu bytes", sourceDimensions.x,
                          sourceDimensions.y, source.size());
        return 0;
    }

    // Port-only (SPEC-first-use.md): a font's letters at a size are made as text in it is first drawn (its letters
    // drawn by FreeType as the size is first styled, a letter past them as it's first laid out): in play, a first use.
    const MCFirstUseScope use(
        MCFirstUseKind::Build,
        [&] { return std::format("{} {}x{}", LettersUse, sourceDimensions.x, sourceDimensions.y); }, bytes);

    // RmlUi's pictures are made premultiplied (a font's letters, here): drawn 1:1, so their nearest pixel.
    return Keep(MakeTexture(sourceDimensions.x, sourceDimensions.y,
                            std::vector<uint8_t>(source.begin(), source.begin() + bytes), false));
}

void MCRmlRecorder::ReleaseTexture(Rml::TextureHandle texture)
{
    _Textures.erase(texture);
    _Read.erase(texture);
    _WholeTimes.erase(texture);
    _Labelled.erase(texture);
    _LiveOf.erase(texture);
    _Leaning.erase(texture);
}

void MCRmlRecorder::ShowLive(const std::string& source, std::shared_ptr<const MCUiTexture> picture)
{
    if (picture == nullptr)
    {
        _Live.erase(source);
        return;
    }

    _Live.insert_or_assign(source, std::move(picture));
}

void MCRmlRecorder::EnableScissorRegion(bool enable)
{
    _ScissorOn = enable;
}

void MCRmlRecorder::SetScissorRegion(Rml::Rectanglei region)
{
    _Scissor = SDL_Rect{region.Left(), region.Top(), region.Width(), region.Height()};
}

void MCRmlRecorder::SetTransform(const Rml::Matrix4f* transform)
{
    if (transform == nullptr)
    {
        _Transform.reset();
        return;
    }

    // RmlUi asks for the window's own pixels by an identity too; any other is CLASSIC's stage, or lies on it.
    const float on =
        *transform == Rml::Matrix4f::Identity() ? 0.0f : MCRmlClassic::DrawnOn(MCRmlGameFonts::StageScale());
    _Transform = Rml::Matrix4f::Translate(on, on, 0.0f) * *transform;
}

namespace
{
    /// <summary>Where window place (<paramref name="x"/>, <paramref name="y"/>) goes through <paramref name="transform"/>.</summary>
    Rml::Vector2f Through(const Rml::Matrix4f& transform, float x, float y)
    {
        const Rml::Vector4f place = transform * Rml::Vector4f(x, y, 0.0f, 1.0f);
        return place.w != 0.0f ? Rml::Vector2f(place.x / place.w, place.y / place.w) : Rml::Vector2f(place.x, place.y);
    }

    /// <summary>The whole pixels geometry placed in the window reaches over, every one it touches.</summary>
    SDL_Rect Reach(const MCUiGeometry& placed)
    {
        if (placed.Vertices.empty())
        {
            return {};
        }

        const auto [left, right] = std::ranges::minmax(placed.Vertices, {}, &MCUiVertex::X);
        const auto [top, bottom] = std::ranges::minmax(placed.Vertices, {}, &MCUiVertex::Y);
        const int x = static_cast<int>(std::floor(left.X));
        const int y = static_cast<int>(std::floor(top.Y));
        return {x, y, static_cast<int>(std::ceil(right.X)) - x, static_cast<int>(std::ceil(bottom.Y)) - y};
    }
}

bool MCRmlRecorder::Leans() const
{
    return _Transform.has_value() && Through(*_Transform, 0.0f, 1.0f).x != Through(*_Transform, 0.0f, 0.0f).x;
}

std::shared_ptr<const MCUiTexture> MCRmlRecorder::Leaning(Rml::TextureHandle handle, const MCUiTexture& letters)
{
    std::shared_ptr<const MCUiTexture>& kept = _Leaning[handle];

    if (kept == nullptr)
    {
        kept = MakeTexture(letters.Width, letters.Height, letters.Pixels, true);
    }

    return kept;
}

std::shared_ptr<const MCUiGeometry> MCRmlRecorder::Transformed(Rml::CompiledGeometryHandle geometry,
                                                               const MCUiGeometry& source, Rml::Vector2f translation,
                                                               int32_t wholeTimes)
{
    const Rml::Matrix4f& transform = *_Transform;

    if (const auto kept = _TransformedOf.find(geometry);
        kept != _TransformedOf.end() && kept->second.Translation == translation &&
        kept->second.Transform == transform && kept->second.WholeTimes == wholeTimes)
    {
        return kept->second.Geometry;
    }

    std::shared_ptr<MCUiGeometry> moved;

    if (wholeTimes > 0)
    {
        moved = Whole(source, translation, wholeTimes);
    }
    else
    {
        moved = std::make_shared<MCUiGeometry>(source);

        for (MCUiVertex& vertex : moved->Vertices)
        {
            const Rml::Vector2f place = Through(transform, vertex.X + translation.x, vertex.Y + translation.y);
            vertex.X = place.x;
            vertex.Y = place.y;
        }
    }

    _TransformedOf.insert_or_assign(geometry, MCTransformed{translation, transform, wholeTimes, moved});
    return moved;
}

std::shared_ptr<MCUiGeometry> MCRmlRecorder::Whole(const MCUiGeometry& source, Rml::Vector2f translation,
                                                   int32_t times) const
{
    auto moved = std::make_shared<MCUiGeometry>(source);
    const auto scaled = static_cast<float>(times);
    // The line the rectangles are on: its first one's top left, on the stage and in the window.
    Rml::Vector2f line;
    Rml::Vector2f start;

    for (size_t first = 0; first + Corners <= source.Vertices.size(); first += Corners)
    {
        const MCUiVertex& corner = source.Vertices[first];

        if (first == 0 || corner.Y != line.y)
        {
            line = {corner.X, corner.Y};
            const float tall = source.Vertices[first + BottomLeft].Y - corner.Y;
            const Rml::Vector2f top = Through(*_Transform, line.x + translation.x, line.y + translation.y);
            const Rml::Vector2f low = Through(*_Transform, line.x + translation.x, line.y + tall + translation.y);
            start = {std::round(top.x), std::round((top.y + low.y - tall * scaled) / 2.0f)};
        }

        for (size_t at = first; at < first + Corners; ++at)
        {
            MCUiVertex& vertex = moved->Vertices[at];
            vertex.X = start.x + std::round((vertex.X - line.x) * scaled);
            vertex.Y = start.y + std::round((vertex.Y - line.y) * scaled);
        }
    }

    return moved;
}

std::span<const MCUiDraw> MCRmlRecorder::LabelsOf(Rml::CompiledGeometryHandle geometry, const MCUiGeometry& source,
                                                  Rml::Vector2f translation, Rml::TextureHandle texture,
                                                  const std::optional<SDL_Rect>& scissor)
{
    using MCWay = MCRmlGameFonts::MCLettering::MCWay;
    const auto picture = _Labelled.find(texture);

    if (picture == _Labelled.end() || !_Transform.has_value() || MCRmlGameFonts::Lettering().Way == MCWay::Pixels)
    {
        return {};
    }

    // The stage's lettering, or its enlarged part's: by the size the picture is drawn at.
    const MCRmlGameFonts::MCLettering lettering =
        MCRmlClassic::LetteringAt((Through(*_Transform, 0.0f, 1.0f) - Through(*_Transform, 0.0f, 0.0f)).y);

    if (lettering.Way != MCWay::Whole && lettering.Way != MCWay::Shapes)
    {
        return {};
    }

    auto kept = _LabelsOf.find(geometry);

    if (kept == _LabelsOf.end() || kept->second.Texture != texture || kept->second.Translation != translation ||
        kept->second.Transform != *_Transform || kept->second.Lettering != lettering)
    {
        MCLabelsDrawn made{translation, *_Transform, texture, lettering,
                           DrawLabels(source, translation, picture->second, lettering)};

        for (const MCUiDraw& draw : made.Draws)
        {
            const SDL_Rect over = Reach(*draw.Geometry);
            SDL_GetRectUnion(&made.Over, &over, &made.Over);
        }

        kept = _LabelsOf.insert_or_assign(geometry, std::move(made)).first;
    }

    if (scissor.has_value() && !SDL_HasRectIntersection(&*scissor, &kept->second.Over))
    {
        return {};
    }

    return kept->second.Draws;
}

std::vector<MCUiDraw> MCRmlRecorder::DrawLabels(const MCUiGeometry& source, Rml::Vector2f translation,
                                                const MCLabelled& picture, const MCRmlGameFonts::MCLettering& lettering)
{
    const MCLabels& labels = *picture.Labels;
    const auto shownAt = [&](size_t first)
    {
        const MCUiVertex& corner = source.Vertices[first];
        const MCUiVertex& far = source.Vertices[first + BottomRight];
        return Enlarged({far.X - corner.X, far.Y - corner.Y},
                        {(far.U - corner.U) * picture.Size.x, (far.V - corner.V) * picture.Size.y});
    };

    std::optional<Rml::Vector2f> enlarged;

    for (size_t first = 0; first + Corners <= source.Vertices.size() && !enlarged.has_value(); first += Corners)
    {
        enlarged = shownAt(first);
    }

    if (!enlarged.has_value())
    {
        return {};
    }

    // At the picture's own size its labels are the stage's words; enlarged, each of their pixels is as large as the
    // picture's.
    const bool ownSize = enlarged->y == 1.0f;
    const float pixel = (Through(*_Transform, 0.0f, enlarged->y) - Through(*_Transform, 0.0f, 0.0f)).y;

    if (!ownSize && pixel < LeastEnlarged)
    {
        return {};
    }

    const bool whole = ownSize && lettering.Way == MCRmlGameFonts::MCLettering::MCWay::Whole;
    const int32_t texelsAPixel = ownSize ? lettering.Times : static_cast<int32_t>(std::lround(pixel));
    const auto times = static_cast<float>(texelsAPixel);
    const std::shared_ptr<const MCUiTexture> ink =
        whole ? labels.Letters : EnlargedLetters(labels.Letters, texelsAPixel);
    // The letters' texels a picture's pixel, and those round a label drawn with it, so its edges are blended both ways.
    const float texels = whole ? 1.0f : times;
    const float margin = whole ? 0.0f : 1.0f / times;
    const auto within = [](const MCUiTexture& texture, float x, float y)
    { return Rml::Vector2f(x / static_cast<float>(texture.Width), y / static_cast<float>(texture.Height)); };
    auto ground = std::make_shared<MCUiGeometry>();
    auto letters = std::make_shared<MCUiGeometry>();

    for (size_t first = 0; first + Corners <= source.Vertices.size(); first += Corners)
    {
        // The part of the picture this rectangle shows, in the picture's pixels.
        const MCUiVertex& corner = source.Vertices[first];
        const MCUiVertex& far = source.Vertices[first + BottomRight];
        const Rml::Vector2f from(corner.U * picture.Size.x, corner.V * picture.Size.y);
        const Rml::Vector2f to(far.U * picture.Size.x, far.V * picture.Size.y);

        // One drawn at another size (a page's band stretched to its width) keeps its labels as painted.
        if (shownAt(first) != enlarged)
        {
            continue;
        }

        const auto place = [&](float x, float y)
        {
            return Through(*_Transform, corner.X + (x - from.x) * enlarged->x + translation.x,
                           corner.Y + (y - from.y) * enlarged->y + translation.y);
        };

        for (const MCLabels::MCLabel& label : labels.Labels)
        {
            const Rml::Vector2f start(static_cast<float>(label.Box.x), static_cast<float>(label.Box.y));
            const Rml::Vector2f end(static_cast<float>(label.Box.x + label.Box.w),
                                    static_cast<float>(label.Box.y + label.Box.h));

            // One the rectangle cuts stays as painted.
            if (start.x < from.x - MostStretch || start.y < from.y - MostStretch || end.x > to.x + MostStretch ||
                end.y > to.y + MostStretch)
            {
                continue;
            }

            const Rml::Vector2f underStart(std::max(static_cast<float>(label.Under.x), from.x),
                                           std::max(static_cast<float>(label.Under.y), from.y));
            const Rml::Vector2f underEnd(std::min(static_cast<float>(label.Under.x + label.Under.w), to.x),
                                         std::min(static_cast<float>(label.Under.y + label.Under.h), to.y));
            const auto groundAt = [&](Rml::Vector2f at)
            {
                const auto scale = static_cast<float>(labels.Scale);
                return within(*labels.Ground,
                              static_cast<float>(label.GroundAt.x) + (at.x - static_cast<float>(label.Under.x)) * scale,
                              static_cast<float>(label.GroundAt.y) +
                                  (at.y - static_cast<float>(label.Under.y)) * scale);
            };

            AddRectangle(*ground, place(underStart.x, underStart.y), place(underEnd.x, underEnd.y),
                         groundAt(underStart), groundAt(underEnd), corner.Color);

            Rml::Vector2f shownStart = place(start.x - margin, start.y - margin);
            Rml::Vector2f shownEnd = place(end.x + margin, end.y + margin);

            if (whole)
            {
                const Rml::Vector2f size((end.x - start.x) * times, (end.y - start.y) * times);
                const float low = place(start.x, start.y + LabelRows).y;
                const float left = label.Right ? std::round(shownEnd.x) - size.x : std::round(shownStart.x);
                shownStart = {left, std::round((shownStart.y + low - LabelRows * times) / 2.0f)};
                shownEnd = shownStart + size;
            }

            const auto inkAt = [&](Rml::Vector2f at)
            {
                return within(*ink, (static_cast<float>(label.LettersAt.x) + at.x - start.x) * texels,
                              (static_cast<float>(label.LettersAt.y) + at.y - start.y) * texels);
            };

            AddRectangle(*letters, shownStart, shownEnd, inkAt(start - Rml::Vector2f(margin, margin)),
                         inkAt(end + Rml::Vector2f(margin, margin)), corner.Color);
        }
    }

    if (letters->Vertices.empty())
    {
        return {};
    }

    return {MCUiDraw{.Geometry = std::move(ground), .Texture = labels.Ground, .Exact = true},
            MCUiDraw{.Geometry = std::move(letters), .Texture = ink, .Exact = true}};
}

std::shared_ptr<const MCUiTexture> MCRmlRecorder::EnlargedLetters(const std::shared_ptr<const MCUiTexture>& letters,
                                                                  int32_t times)
{
    const std::pair key(letters->Id, times);

    if (const auto found = _Enlarged.find(key); found != _Enlarged.end())
    {
        return found->second;
    }

    if (_Enlarged.size() >= MostEnlarged)
    {
        _Enlarged.clear();
    }

    const int32_t width = letters->Width * times;
    const int32_t height = letters->Height * times;
    const size_t rowBytes = static_cast<size_t>(width) * PixelBytes;
    const MCFirstUseScope use(
        MCFirstUseKind::Build, [&] { return std::format("the pictures' labels at {}x", times); },
        rowBytes * static_cast<size_t>(height));
    std::vector<uint8_t> pixels(rowBytes * static_cast<size_t>(height));

    for (int32_t y = 0; y < letters->Height; ++y)
    {
        // A row of texels, then the same again under it.
        const std::span first = std::span(pixels).subspan(static_cast<size_t>(y * times) * rowBytes, rowBytes);

        for (int32_t x = 0; x < width; ++x)
        {
            const size_t from =
                (static_cast<size_t>(y) * static_cast<size_t>(letters->Width) + static_cast<size_t>(x / times)) *
                PixelBytes;
            std::copy_n(letters->Pixels.begin() + static_cast<ptrdiff_t>(from), PixelBytes,
                        first.begin() + static_cast<ptrdiff_t>(x) * static_cast<ptrdiff_t>(PixelBytes));
        }

        for (int32_t copy = 1; copy < times; ++copy)
        {
            std::ranges::copy(first, first.data() + static_cast<size_t>(copy) * rowBytes);
        }
    }

    return _Enlarged.emplace(key, MakeTexture(width, height, std::move(pixels), true)).first->second;
}

SDL_Rect MCRmlRecorder::Covered(const MCUiGeometry& source, Rml::Vector2f translation) const
{
    if (source.Vertices.empty())
    {
        return {};
    }

    float left = std::numeric_limits<float>::max();
    float top = std::numeric_limits<float>::max();
    float right = std::numeric_limits<float>::lowest();
    float bottom = std::numeric_limits<float>::lowest();

    for (const MCUiVertex& vertex : source.Vertices)
    {
        const Rml::Vector2f place = _Transform.has_value()
                                        ? Through(*_Transform, vertex.X + translation.x, vertex.Y + translation.y)
                                        : Rml::Vector2f(vertex.X + translation.x, vertex.Y + translation.y);
        left = std::min(left, place.x);
        top = std::min(top, place.y);
        right = std::max(right, place.x);
        bottom = std::max(bottom, place.y);
    }

    // The pixels whose centres lie in [left, right) x [top, bottom), as a rectangle's rasterisation takes them.
    const auto first = [](float edge) { return static_cast<int>(std::ceil(edge - 0.5f)); };
    const int x0 = first(left);
    const int y0 = first(top);
    return SDL_Rect{x0, y0, std::max(first(right) - x0, 0), std::max(first(bottom) - y0, 0)};
}

void MCRmlRecorder::EnableClipMask(bool enable)
{
    _ClipOn = enable;
}

void MCRmlRecorder::RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry,
                                     Rml::Vector2f translation)
{
    const auto found = _Geometry.find(geometry);

    if (found == _Geometry.end())
    {
        return;
    }

    const SDL_Rect covered = Covered(*found->second, translation);

    if (operation == Rml::ClipMaskOperation::Intersect)
    {
        SDL_Rect both{};
        _Clip = SDL_GetRectIntersection(&_Clip, &covered, &both) ? both : SDL_Rect{};
        return;
    }

    // Set, and an inverse mask (which no menu's sheet asks for), clip to the mask's bounds.
    _Clip = covered;
}
