#pragma once

#include "MCFirstStartLook.h"
#include "gui/MCGuiRef.h"
#include "platform/MCUiPainter.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlScreen.h"

/// <summary>
/// Port-only (Redux HD): the first start's window in the shared installer's look (apps/MCInstaller/
/// MCInstallerWindow.cpp): the main menu's painting over a dark foot, in the menus' letters and colours. For Linux, which
/// has no installer. Its words and boxes are a document of the menus' (res/ui/first_start.rml), laid out and drawn as
/// theirs are, its letters made at the window's own pixels at any scale.
/// </summary>
/// <remarks>
/// It holds the menus' RmlUi (MCRmlMenus, one per program) while it lives, so it goes before the game's menus start.
/// </remarks>
class MCFirstStartPainting final : public MCFirstStartLook
{
    struct Key
    {
        explicit Key() = default;
    };

public:
    /// <summary>The window in units: pixels at a scale of 1. A question that needs more is taller.</summary>
    static constexpr int Width = 640;
    static constexpr int Height = 400;
    /// <summary>The painting's height over the progress, and the least a question's foot leaves of it.</summary>
    static constexpr int PaintingHeight = 296;
    static constexpr int LeastPainting = 148;

    /// <summary>
    /// The look on <paramref name="window"/>, made without showing (it shows once laid out, unless
    /// <paramref name="hidden"/>), and its <paramref name="renderer"/>, both of which outlive it; at
    /// <paramref name="scale"/> pixels a unit (the tests'), or the screen's. Or why it can't be.
    /// </summary>
    static std::expected<std::unique_ptr<MCFirstStartPainting>, std::string> Make(SDL_Window& window,
                                                                                  SDL_Renderer& renderer, bool hidden,
                                                                                  std::optional<float> scale);

    MCFirstStartPainting(Key, SDL_Window& window, SDL_Renderer& renderer, bool hidden, std::optional<float> scale);
    MCFirstStartPainting(const MCFirstStartPainting&) = delete;
    MCFirstStartPainting& operator=(const MCFirstStartPainting&) = delete;

    void Ask(std::string_view text, std::span<const std::string_view> buttons, size_t mostLines) override;
    void DrawQuestion(std::string_view heading, size_t lit) override;
    std::vector<SDL_FRect> Buttons() const override;
    void ShowProgress() override;
    void DrawProgress(const MCProgressShown& shown) override;

    /// <summary>Where part <paramref name="id"/> of the document is, in the window's points (the tests').</summary>
    SDL_FRect PlaceOf(const std::string& id) const;

private:
    /// <summary>The menus' RmlUi started and the document and the painting read; or why not.</summary>
    std::expected<void, std::string> Start();
    /// <summary>The document's part <paramref name="id"/>, there since <see cref="Start"/> looked.</summary>
    Rml::Element& Part(const std::string& id) const;
    /// <summary>Puts <paramref name="text"/> in part <paramref name="id"/>.</summary>
    void Say(const std::string& id, std::string_view text) const;
    void SayHeading(std::string_view heading) const;
    SDL_FRect PlaceOf(Rml::Element& element) const;

    /// <summary>The pixels a unit is on the window's screen.</summary>
    float ScreenScale() const;
    /// <summary>The pixels a unit is in a window of <paramref name="width"/> x <paramref name="height"/> pixels.</summary>
    float UnitIn(int32_t width, int32_t height) const;
    /// <summary>Makes the window as tall as what it shows needs, and shows it.</summary>
    void Fit();
    /// <summary>The window's size, for <paramref name="scale"/> pixels a unit.</summary>
    void SetSize(float scale) const;
    /// <summary>Lays the document out for the window as it is, and says how many pixels wide it is.</summary>
    int32_t LayOut();
    /// <summary>The painting for a window <paramref name="width"/> pixels wide, drawn from now on.</summary>
    void TakePainting(int32_t width);
    /// <summary>Draws the document as it is, for the window as it is.</summary>
    void Draw();

    SDL_Window& _Window;
    SDL_Renderer& _Renderer;
    bool _Hidden = false;
    std::optional<float> _Scale;
    /// <summary>The menus' RmlUi, and the document's screen on it.</summary>
    std::unique_ptr<MCRmlMenus> _Menus;
    MCGuiHandle<MCRmlScreen> _Screen;
    MCUiPainter _Painter;
    /// <summary>The painting, about as large as a window shows it, and the width it was last made for.</summary>
    MCSdlHandle<SDL_Surface> _Painting;
    int32_t _PaintedWidth = 0;
    /// <summary>The window's height in units now, and the screen's scale it was sized at.</summary>
    int _Units = Height;
    float _SizedAt = 0;
    bool _Shown = false;
};
