#include "stdafx.h"
#include "ui/MCRmlRecorder.h"
#include "lib/MCFirstUse.h"

#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/Vertex.h>

namespace
{
    /// <summary>The bytes of an RGBA8 pixel.</summary>
    constexpr size_t PixelBytes = 4;
    /// <summary>A rectangle's corners in a line of words, from its top left clockwise.</summary>
    constexpr size_t Corners = 4;
    constexpr size_t BottomLeft = 3;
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

        draw.Texture = picture->second;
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

    _Frame->Draws.push_back(std::move(draw));
}

void MCRmlRecorder::ReleaseGeometry(Rml::CompiledGeometryHandle geometry)
{
    _Geometry.erase(geometry);
    _TransformedOf.erase(geometry);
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
    _LiveOf.erase(texture);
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
    _Transform = transform != nullptr ? std::optional<Rml::Matrix4f>(*transform) : std::nullopt;
}

namespace
{
    /// <summary>Where window place (<paramref name="x"/>, <paramref name="y"/>) goes through <paramref name="transform"/>.</summary>
    Rml::Vector2f Through(const Rml::Matrix4f& transform, float x, float y)
    {
        const Rml::Vector4f place = transform * Rml::Vector4f(x, y, 0.0f, 1.0f);
        return place.w != 0.0f ? Rml::Vector2f(place.x / place.w, place.y / place.w) : Rml::Vector2f(place.x, place.y);
    }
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
