#include "stdafx.h"
#include "platform/MCUiSdl.h"

#include "platform/MCUiGpu.h"

namespace
{
    constexpr float ByteMax = 255.0f;
    constexpr int PixelBytes = 4;

    std::string SdlError(std::string_view what)
    {
        return std::format("the menus' drawing on the graphics chip, {}: {}", what, SDL_GetError());
    }

    /// <summary>The renderer's settings the menus change, put back as they were when this goes.</summary>
    class MCRendererState
    {
    public:
        explicit MCRendererState(SDL_Renderer& renderer) : _Renderer(renderer)
        {
            _Clipped = SDL_RenderClipEnabled(&renderer);

            if (_Clipped)
            {
                SDL_GetRenderClipRect(&renderer, &_Clip);
            }

            SDL_GetRenderDrawBlendMode(&renderer, &_Blend);

            if (!SDL_GetRenderColorScale(&renderer, &_Scale))
            {
                _Scale = 1.0f;
            }
        }

        ~MCRendererState()
        {
            SDL_SetRenderClipRect(&_Renderer, _Clipped ? &_Clip : nullptr);
            SDL_SetRenderDrawBlendMode(&_Renderer, _Blend);
            SDL_SetRenderColorScale(&_Renderer, _Scale);
        }

        MCRendererState(const MCRendererState&) = delete;
        MCRendererState& operator=(const MCRendererState&) = delete;

    private:
        SDL_Renderer& _Renderer;
        bool _Clipped = false;
        SDL_Rect _Clip{};
        SDL_BlendMode _Blend = SDL_BLENDMODE_NONE;
        float _Scale = 1.0f;
    };
}

MCUiSdl::MCUiSdl(SDL_Renderer& renderer) : _Renderer(renderer)
{
    if (SDL_Window* window = SDL_GetRenderWindow(&renderer); window != nullptr)
    {
        _WindowId = SDL_GetWindowID(window);
    }

    _Watching = SDL_AddEventWatch(Watch, this);

    if (!_Watching)
    {
        SDL_Log("Menus: the graphics chip's resets can't be watched (%s): a reset leaves the menus undrawn",
                SDL_GetError());
    }
}

MCUiSdl::~MCUiSdl()
{
    if (_Watching)
    {
        SDL_RemoveEventWatch(Watch, this);
    }
}

bool SDLCALL MCUiSdl::Watch(void* self, SDL_Event* event)
{
    auto& ui = *static_cast<MCUiSdl*>(self);

    if (event->type == SDL_EVENT_RENDER_DEVICE_RESET && event->render.windowID == ui._WindowId)
    {
        ui._Reset.store(true, std::memory_order_relaxed);
    }

    return true;
}

bool MCUiSdl::DrawsOnChip(SDL_Renderer& renderer)
{
    const char* name = SDL_GetRendererName(&renderer);
    return name != nullptr && std::string_view(name) != SDL_SOFTWARE_RENDERER;
}

void MCUiSdl::Forget()
{
    _Textures.clear();
    _ConvertedDraws.reset();
    _Kept.clear();
    _Starts.clear();
    _Vertices.clear();
    _Indices.clear();
    _Runs.clear();
}

std::expected<void, MCUiSdl::MCFailure> MCUiSdl::Draw(const std::shared_ptr<const MCUiDraws>& draws, float shown)
{
    if (draws == nullptr)
    {
        return {};
    }

    // The chip reset: its textures hold nothing, so everything is made again.
    if (_Reset.exchange(false, std::memory_order_relaxed))
    {
        SDL_Log("Menus: the graphics chip was reset: its pictures are uploaded again");
        Forget();
    }

    if (draws != _ConvertedDraws)
    {
        if (auto converted = Convert(*draws); !converted)
        {
            // Half converted: made again in full next time.
            Forget();
            return std::unexpected(MCFailure{.What = converted.error()});
        }

        _ConvertedDraws = draws;
        // Pictures no longer drawn are let go of with their last draws (a live picture's texture with its last frame).
        std::erase_if(_Textures, [](const auto& entry) { return entry.second.Picture.expired(); });
    }

    // Every run's texture found before any is drawn: none missing part way.
    _RunTextures.clear();

    for (const MCRun& run : _Runs)
    {
        SDL_Texture* texture = nullptr;

        if (run.Texture.has_value())
        {
            const auto found = _Textures.find(*run.Texture);

            if (found == _Textures.end())
            {
                Forget();
                return std::unexpected(MCFailure{
                    .What = std::format("the menus' drawing on the graphics chip: texture {} is gone", *run.Texture)});
            }

            texture = found->second.Texture.get();
        }

        _RunTextures.push_back(texture);
    }

    const MCRendererState kept(_Renderer);
    // The fade: SDL scales a draw's colour, not its coverage, on every renderer (premultiplied: as the CPU's menus fade).
    SDL_SetRenderColorScale(&_Renderer, std::clamp(shown, 0.0f, 1.0f));
    SDL_SetRenderDrawBlendMode(&_Renderer, SDL_BLENDMODE_BLEND_PREMULTIPLIED);

    for (size_t at = 0; at < _Runs.size(); ++at)
    {
        const MCRun& run = _Runs[at];
        SDL_Texture* texture = _RunTextures[at];

        if (texture != nullptr)
        {
            SDL_SetTextureScaleMode(texture, run.Scale);
        }

        if (!SDL_SetRenderClipRect(&_Renderer, run.Clip.has_value() ? &*run.Clip : nullptr))
        {
            return std::unexpected(MCFailure{.What = SdlError("SDL_SetRenderClipRect"), .PartlyDrawn = at > 0});
        }

        if (!SDL_RenderGeometry(&_Renderer, texture, _Vertices.data() + run.FirstVertex, run.VertexCount,
                                _Indices.data() + run.FirstIndex, run.IndexCount))
        {
            return std::unexpected(MCFailure{.What = SdlError("SDL_RenderGeometry"), .PartlyDrawn = at > 0});
        }
    }

    return {};
}

std::expected<void, std::string> MCUiSdl::Convert(const MCUiDraws& draws)
{
    // The draws the last converted began with are kept as converted (their textures too); the rest converted anew.
    size_t same = 0;

    if (_Window.x == draws.Width && _Window.y == draws.Height)
    {
        while (same < _Kept.size() && same < draws.Draws.size() && MCUiSameDraw(_Kept[same], draws.Draws[same]))
        {
            ++same;
        }
    }

    const MCStart from =
        same < _Starts.size() ? _Starts[same] : MCStart{_Runs.size(), _Vertices.size(), _Indices.size()};
    _Runs.resize(from.Runs);
    _Vertices.resize(from.Vertices);
    _Indices.resize(from.Indices);
    _Kept.resize(same);
    _Starts.resize(same);
    _Window = SDL_Point{draws.Width, draws.Height};
    const SDL_Rect window{0, 0, draws.Width, draws.Height};

    for (size_t at = same; at < draws.Draws.size(); ++at)
    {
        const MCUiDraw& draw = draws.Draws[at];
        _Starts.push_back(MCStart{_Runs.size(), _Vertices.size(), _Indices.size()});
        _Kept.push_back(draw);

        if (auto converted = ConvertOne(draw, window); !converted)
        {
            return converted;
        }

        ++_Converted;
    }

    return {};
}

std::expected<void, std::string> MCUiSdl::ConvertOne(const MCUiDraw& draw, const SDL_Rect& window)
{
    if (draw.Geometry == nullptr || draw.Geometry->Indices.empty() ||
        (draw.Texture != nullptr && draw.Texture->Movie != nullptr))
    {
        return {};
    }

    // A scissor cut to the window; one that leaves nothing draws nothing.
    std::optional<SDL_Rect> clip;

    if (draw.Scissor.has_value())
    {
        SDL_Rect inside{};

        if (!SDL_GetRectIntersection(&*draw.Scissor, &window, &inside))
        {
            return {};
        }

        clip = inside;
    }

    std::optional<uint64_t> texture;
    SDL_ScaleMode scale = SDL_SCALEMODE_NEAREST;

    if (draw.Texture != nullptr)
    {
        auto found = TextureOf(draw.Texture);

        if (!found)
        {
            return std::unexpected(found.error());
        }

        texture = *found;
        scale = draw.Texture->Smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST;
    }

    const MCUiGeometry& geometry = *draw.Geometry;
    const size_t firstVertex = _Vertices.size();

    for (const MCUiVertex& vertex : geometry.Vertices)
    {
        // On a whole window pixel, CLASSIC's draws too (MCUiDraw::Exact): as the CPU draws them (MCUiSoftware), so a
        // picture read back (ReadOverlay) is the one shown.
        _Vertices.push_back(SDL_Vertex{
            .position = {static_cast<float>(MCUiPlace(vertex.X, draw.X)),
                         static_cast<float>(MCUiPlace(vertex.Y, draw.Y))},
            .color = {vertex.Color[0] / ByteMax, vertex.Color[1] / ByteMax, vertex.Color[2] / ByteMax,
                      vertex.Color[3] / ByteMax},
            .tex_coord = {vertex.U, vertex.V},
        });
    }

    const size_t firstIndex = _Indices.size();

    for (const int32_t index : geometry.Indices)
    {
        if (index < 0 || static_cast<size_t>(index) >= geometry.Vertices.size())
        {
            return std::unexpected(std::format("a menus' draw names vertex {} of {}", index, geometry.Vertices.size()));
        }

        _Indices.push_back(index);
    }

    _Runs.push_back(MCRun{.FirstVertex = firstVertex,
                          .VertexCount = static_cast<int>(geometry.Vertices.size()),
                          .FirstIndex = firstIndex,
                          .IndexCount = static_cast<int>(geometry.Indices.size()),
                          .Texture = texture,
                          .Scale = scale,
                          .Clip = clip});
    return {};
}

std::expected<uint64_t, std::string> MCUiSdl::TextureOf(const std::shared_ptr<const MCUiTexture>& picture)
{
    // A live picture's frames share one texture, each written over the last's when it's the same size (as the GPU
    // renderer's menus keep them).
    const uint64_t key = picture->Live != 0 ? picture->Live : picture->Id;
    auto found = _Textures.find(key);

    if (found != _Textures.end() && found->second.Shows != picture->Id)
    {
        // Only a live picture's texture is shown a new picture under its key, and it's made streaming.
        MCKept& kept = found->second;
        const size_t bytes = static_cast<size_t>(picture->Width) * static_cast<size_t>(picture->Height) * PixelBytes;

        if (kept.Width == picture->Width && kept.Height == picture->Height && kept.Texture->w == picture->Width &&
            kept.Texture->h == picture->Height && picture->Pixels.size() >= bytes)
        {
            if (!SDL_UpdateTexture(kept.Texture.get(), nullptr, picture->Pixels.data(), picture->Width * PixelBytes))
            {
                return std::unexpected(SdlError(std::format("SDL_UpdateTexture(live picture {})", picture->Live)));
            }

            kept.Shows = picture->Id;
            kept.Picture = picture;
            return key;
        }

        _Textures.erase(found);
        found = _Textures.end();
    }

    if (found == _Textures.end())
    {
        auto made = Upload(*picture, picture->Live != 0);

        if (!made)
        {
            return std::unexpected(made.error());
        }

        found = _Textures
                    .emplace(key, MCKept{.Picture = {},
                                         .Texture = std::move(*made),
                                         .Shows = picture->Id,
                                         .Width = picture->Width,
                                         .Height = picture->Height})
                    .first;
    }

    found->second.Picture = picture;
    return key;
}

std::expected<MCSdlHandle<SDL_Texture>, std::string> MCUiSdl::Upload(const MCUiTexture& picture, bool live)
{
    if (picture.Width <= 0 || picture.Height <= 0 ||
        picture.Pixels.size() < static_cast<size_t>(picture.Width) * static_cast<size_t>(picture.Height) * PixelBytes)
    {
        return std::unexpected(std::format("the menus' drawing on the graphics chip, picture {} ({}x{}) has {} bytes",
                                           picture.Id, picture.Width, picture.Height, picture.Pixels.size()));
    }

    if (_LargestSide == 0)
    {
        _LargestSide = static_cast<int>(
            SDL_GetNumberProperty(SDL_GetRendererProperties(&_Renderer), SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0));
    }

    // A picture larger than the renderer's largest texture is drawn from a copy scaled down to fit, its shape kept (as
    // the GPU renderer's menus draw one).
    const SDL_Point fitted = MCUiFittedSize(picture.Width, picture.Height, _LargestSide);
    MCSdlHandle<SDL_Surface> scaled;
    const void* pixels = picture.Pixels.data();
    int pitch = picture.Width * PixelBytes;

    if (fitted.x != picture.Width || fitted.y != picture.Height)
    {
        auto copy = MCUiScaled(picture, SDL_Rect{0, 0, picture.Width, picture.Height}, fitted.x, fitted.y);

        if (!copy)
        {
            return std::unexpected(std::format("the menus' drawing on the graphics chip, {}", copy.error()));
        }

        scaled = std::move(*copy);
        pixels = scaled->pixels;
        pitch = scaled->pitch;
        SDL_Log("Menus: picture %llu (%dx%d) is over the graphics chip's %d a side: drawn from a %dx%d copy",
                static_cast<unsigned long long>(picture.Id), picture.Width, picture.Height, _LargestSide, fitted.x,
                fitted.y);
    }

    MCSdlHandle<SDL_Texture> texture(SDL_CreateTexture(&_Renderer, SDL_PIXELFORMAT_RGBA32,
                                                       live ? SDL_TEXTUREACCESS_STREAMING : SDL_TEXTUREACCESS_STATIC,
                                                       fitted.x, fitted.y));

    if (texture == nullptr)
    {
        return std::unexpected(
            SdlError(std::format("SDL_CreateTexture(picture {}, {}x{})", picture.Id, fitted.x, fitted.y)));
    }

    SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    SDL_SetTextureScaleMode(texture.get(), picture.Smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);

    if (!SDL_UpdateTexture(texture.get(), nullptr, pixels, pitch))
    {
        return std::unexpected(SdlError(std::format("SDL_UpdateTexture(picture {})", picture.Id)));
    }

    return texture;
}
