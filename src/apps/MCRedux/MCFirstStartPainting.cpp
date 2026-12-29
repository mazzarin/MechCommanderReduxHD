#include "stdafx.h"
#include "MCFirstStartPainting.h"
#include "platform/MCUiDraws.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlRecorder.h"
#include "ui/MCRmlSystem.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>

namespace
{
    /// <summary>The document, its parts and its classes (res/ui/first_start.rml, first_start.rcss).</summary>
    constexpr const char* Document = "first_start.rml";
    constexpr const char* FootPart = "foot";
    constexpr const char* HeadingPart = "heading";
    constexpr const char* AmountPart = "amount";
    constexpr const char* SayPart = "say";
    constexpr const char* AnswersPart = "answers";
    constexpr const char* BarPart = "bar";
    constexpr const char* DonePart = "done";
    constexpr const char* UnderPart = "under";
    constexpr const char* PicturePart = "picture";
    constexpr std::array Parts = {FootPart, HeadingPart, AmountPart, SayPart,    AnswersPart,
                                  BarPart,  DonePart,    UnderPart,  PicturePart};
    constexpr const char* AsksClass = "asks";
    constexpr const char* LitClass = "lit";

    /// <summary>
    /// The main menu's HD painting, its part the installer shows (MCInstaller.rc: its top, clear of the legal lines), and
    /// the picture the document draws it by.
    /// </summary>
    constexpr std::string_view PaintingFile = "art/hd/main_menu.png";
    constexpr SDL_Rect PaintingPart{595, 0, 3413, 1578};
    constexpr const char* PaintingSource = "live:first-start";
    /// <summary>What it's kept at: enough for a window at any usual scale.</summary>
    constexpr int KeptPart = 2;

    /// <summary>What a window's size may lose as it's rounded to its points, in pixels.</summary>
    constexpr int SizeRounding = 2;
    constexpr float Percent = 100.0f;

    /// <summary>
    /// <paramref name="picture"/> at <paramref name="width"/> x <paramref name="height"/>: halved while it's twice that or
    /// more, as SDL's smooth scaling reads only the nearest pixels.
    /// </summary>
    std::expected<MCSdlHandle<SDL_Surface>, std::string> ScaledDown(const SDL_Surface& picture, int width, int height)
    {
        MCSdlHandle<SDL_Surface> made;
        const SDL_Surface* from = &picture;

        while (made == nullptr || from->w != width || from->h != height)
        {
            const bool halves = from->w >= width * 2 && from->h >= height * 2;
            // SDL takes the surface as changeable; it only reads it.
            made.reset(SDL_ScaleSurface(const_cast<SDL_Surface*>(from), halves ? from->w / 2 : width,
                                        halves ? from->h / 2 : height, SDL_SCALEMODE_LINEAR));

            if (made == nullptr)
            {
                return std::unexpected(std::format("{}x{} not made: {}", width, height, SDL_GetError()));
            }

            from = made.get();
        }

        return made;
    }

    /// <summary>The painting's part from the menus' files, at a <see cref="KeptPart"/>th of its size.</summary>
    std::expected<MCSdlHandle<SDL_Surface>, std::string> ReadPainting(const MCRmlFiles& files)
    {
        const auto loaded = MCRmlArt::Load(PaintingFile, false, files);

        if (!loaded)
        {
            return std::unexpected(loaded.error());
        }

        return MCUiScaled(*loaded->Texture, PaintingPart, PaintingPart.w / KeptPart, PaintingPart.h / KeptPart);
    }

    /// <summary>A surface's pixels (RGBA32), row after row, as the menus' pictures have them.</summary>
    std::vector<uint8_t> PixelsOf(const SDL_Surface& surface)
    {
        const size_t row = static_cast<size_t>(surface.w) * SDL_BYTESPERPIXEL(SDL_PIXELFORMAT_RGBA32);
        std::vector<uint8_t> pixels(row * static_cast<size_t>(surface.h));

        for (int y = 0; y < surface.h; ++y)
        {
            std::memcpy(pixels.data() + static_cast<size_t>(y) * row,
                        static_cast<const uint8_t*>(surface.pixels) + static_cast<ptrdiff_t>(y) * surface.pitch, row);
        }

        return pixels;
    }

    /// <summary>A scale of SDL's, which says 0 when it can't tell: then 1.</summary>
    float Known(float scale)
    {
        return scale > 0 ? scale : 1.0f;
    }

    /// <summary>
    /// A line naming a folder as the document has it: it may go on in the next line after a space or a slash, and breaks
    /// a name only where that alone is longer than a line. Each piece is a box of its own (first_start.rcss's
    /// <c>span</c>), as RmlUi breaks lines at spaces alone.
    /// </summary>
    std::string WithFolder(std::string_view line)
    {
        constexpr std::string_view Breaks = " /";
        std::string made;

        while (!line.empty())
        {
            const size_t end = std::min(line.find_first_of(Breaks), line.size() - 1) + 1;
            made += std::format("<span>{}</span>", Rml::StringUtilities::EncodeRml(std::string(line.substr(0, end))));
            line.remove_prefix(end);
        }

        return made;
    }

    /// <summary>
    /// A question's <paramref name="text"/> as the document has it: each line a paragraph, an empty one the space between
    /// two.
    /// </summary>
    std::string Paragraphs(std::string_view text)
    {
        std::string made;

        for (const auto part : std::views::split(text, '\n'))
        {
            const std::string_view line(part);
            made += line.empty()         ? "<p class=\"gap\"></p>"
                    : line.contains('/') ? std::format("<p>{}</p>", WithFolder(line))
                                         : std::format("<p>{}</p>", Rml::StringUtilities::EncodeRml(std::string(line)));
        }

        return made;
    }

    int Pixels(float units, float scale)
    {
        return static_cast<int>(std::lround(units * scale));
    }
}

std::expected<std::unique_ptr<MCFirstStartPainting>, std::string> MCFirstStartPainting::Make(SDL_Window& window,
                                                                                             SDL_Renderer& renderer,
                                                                                             bool hidden,
                                                                                             std::optional<float> scale)
{
    auto made = std::make_unique<MCFirstStartPainting>(Key{}, window, renderer, hidden, scale);

    if (auto started = made->Start(); !started)
    {
        return std::unexpected(std::move(started.error()));
    }

    return made;
}

MCFirstStartPainting::MCFirstStartPainting(Key, SDL_Window& window, SDL_Renderer& renderer, bool hidden,
                                           std::optional<float> scale)
    : _Window(window), _Renderer(renderer), _Hidden(hidden), _Scale(scale), _Painter(renderer)
{
}

std::expected<void, std::string> MCFirstStartPainting::Start()
{
    auto menus =
        MCRmlMenus::Create({.Width = Width,
                            .Height = Height,
                            .MissionUnit = [this](int32_t width, int32_t height) { return UnitIn(width, height); },
                            .Window = _Window});

    if (!menus)
    {
        return std::unexpected(std::move(menus.error()));
    }

    _Menus = std::move(*menus);
    _Screen = _Menus->Mission().CreateChild<MCRmlScreen>([](MCRmlScreen& screen) { screen.SetDocument(Document); });

    if (auto opened = _Screen->Open(); !opened)
    {
        return opened;
    }

    for (const char* const part : Parts)
    {
        if (!_Screen->ElementById(part))
        {
            return std::unexpected(std::format("{} has no {}", Document, part));
        }
    }

    if (auto painting = ReadPainting(_Menus->Files()))
    {
        _Painting = std::move(*painting);
    }
    else
    {
        // As the installer's: the ground stays plain.
        SDL_Log("First start: the window has no painting: %s", painting.error().c_str());
    }

    return {};
}

Rml::Element& MCFirstStartPainting::Part(const std::string& id) const
{
    return _Screen->ElementById(id)->get();
}

void MCFirstStartPainting::Say(const std::string& id, std::string_view text) const
{
    Part(id).SetInnerRML(Rml::StringUtilities::EncodeRml(std::string(text)));
}

void MCFirstStartPainting::SayHeading(std::string_view heading) const
{
    // The plain window's headings end as its sentences do.
    Say(HeadingPart, heading.substr(0, heading.size() - (heading.ends_with('.') ? 1 : 0)));
}

float MCFirstStartPainting::ScreenScale() const
{
    return _Scale.value_or(Known(SDL_GetWindowDisplayScale(&_Window)));
}

float MCFirstStartPainting::UnitIn(int32_t width, int32_t height) const
{
    return std::min(static_cast<float>(width) / static_cast<float>(Width),
                    static_cast<float>(height + SizeRounding) / static_cast<float>(_Units));
}

void MCFirstStartPainting::SetSize(float scale) const
{
    const float density = Known(SDL_GetWindowPixelDensity(&_Window));
    SDL_Rect area{};

    // Smaller than the screen's scale asks where the window would be larger than the screen, its buttons out of reach.
    if (!_Scale && SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(&_Window), &area))
    {
        scale = std::min({scale, static_cast<float>(area.w) * density / static_cast<float>(Width),
                          static_cast<float>(area.h) * density / static_cast<float>(_Units)});
    }

    const int width = Pixels(Width, scale / density);
    const int height = Pixels(static_cast<float>(_Units), scale / density);

    if (!SDL_SetWindowSize(&_Window, width, height))
    {
        SDL_Log("First start: the window can't be made %d x %d: %s", width, height, SDL_GetError());
    }

    // (One the desktop sizes itself is drawn as it is.)
    SDL_SyncWindow(&_Window);
}

void MCFirstStartPainting::Fit()
{
    // Laid out in the least window first: its foot then says how tall it is.
    _SizedAt = ScreenScale();
    _Units = Height;
    _Menus->SetWindow(Pixels(Width, _SizedAt), Pixels(Height, _SizedAt));
    _Menus->Mission().Update();
    const float foot = Part(FootPart).GetBox().GetSize(Rml::BoxArea::Border).y / _SizedAt;
    _Units = std::max(Height, LeastPainting + static_cast<int>(std::ceil(foot)));
    SetSize(_SizedAt);
    LayOut();

    if (_Shown || _Hidden)
    {
        return;
    }

    _Shown = true;
    SDL_SetWindowPosition(&_Window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);

    if (!SDL_ShowWindow(&_Window))
    {
        SDL_Log("First start: the window can't be shown: %s", SDL_GetError());
    }
}

int32_t MCFirstStartPainting::LayOut()
{
    int width = 0;
    int height = 0;

    if (!SDL_GetWindowSizeInPixels(&_Window, &width, &height))
    {
        SDL_Log("First start: the window's size can't be told: %s", SDL_GetError());
        return _PaintedWidth;
    }

    _Menus->SetWindow(width, height);
    _Menus->Mission().Update();
    return width;
}

void MCFirstStartPainting::TakePainting(int32_t width)
{
    if (_Painting == nullptr || width == _PaintedWidth)
    {
        return;
    }

    _PaintedWidth = width;
    const int32_t height = Pixels(PaintingHeight, static_cast<float>(width) / static_cast<float>(Width));
    const auto scaled = ScaledDown(*_Painting, width, height);

    if (!scaled)
    {
        SDL_Log("First start: the painting isn't drawn: %s", scaled.error().c_str());
        return;
    }

    // At its own pixels, in its own shape, whatever the window's.
    Part(PicturePart).SetProperty(Rml::PropertyId::Height, Rml::Property(static_cast<float>(height), Rml::Unit::PX));
    _Menus->ShowLive(PaintingSource, MCUiMakeTexture(width, height, PixelsOf(**scaled), true));
}

void MCFirstStartPainting::Draw()
{
    // Moved to a screen of another scale, or told its own late (Wayland's, once the window shows).
    if (ScreenScale() != _SizedAt)
    {
        Fit();
    }

    TakePainting(LayOut());
    SDL_SetRenderDrawColor(&_Renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
    SDL_RenderClear(&_Renderer);

    if (const auto drawn = _Painter.Draw(_Menus->Frame()); !drawn)
    {
        SDL_Log("First start: the window isn't drawn: %s", drawn.error().c_str());
    }
}

void MCFirstStartPainting::Ask(std::string_view text, std::span<const std::string_view> buttons, size_t /*mostLines*/)
{
    std::string answers;

    for (const std::string_view button : buttons)
    {
        answers += std::format("<div class=\"answer\">{}</div>", Rml::StringUtilities::EncodeRml(std::string(button)));
    }

    _Screen->Document()->get().SetClass(AsksClass, true);
    Part(SayPart).SetInnerRML(Paragraphs(text));
    Say(AmountPart, {});
    Part(AnswersPart).SetInnerRML(answers);
    Fit();
}

void MCFirstStartPainting::DrawQuestion(std::string_view heading, size_t lit)
{
    SayHeading(heading);
    Rml::Element& answers = Part(AnswersPart);

    for (int i = 0; i < answers.GetNumChildren(); ++i)
    {
        answers.GetChild(i)->SetClass(LitClass, static_cast<size_t>(i) == lit);
    }

    Draw();
}

SDL_FRect MCFirstStartPainting::PlaceOf(Rml::Element& element) const
{
    const float density = Known(SDL_GetWindowPixelDensity(&_Window));
    const Rml::Vector2f at = element.GetAbsoluteOffset(Rml::BoxArea::Border) / density;
    const Rml::Vector2f size = element.GetBox().GetSize(Rml::BoxArea::Border) / density;
    return {at.x, at.y, size.x, size.y};
}

SDL_FRect MCFirstStartPainting::PlaceOf(const std::string& id) const
{
    return PlaceOf(Part(id));
}

std::vector<SDL_FRect> MCFirstStartPainting::Buttons() const
{
    std::vector<SDL_FRect> places;
    Rml::Element& answers = Part(AnswersPart);

    for (int i = 0; i < answers.GetNumChildren(); ++i)
    {
        places.push_back(PlaceOf(*answers.GetChild(i)));
    }

    return places;
}

void MCFirstStartPainting::ShowProgress()
{
    _Screen->Document()->get().SetClass(AsksClass, false);
    Fit();
}

void MCFirstStartPainting::DrawProgress(const MCProgressShown& shown)
{
    SayHeading(shown.Heading);
    Say(AmountPart, shown.Amount);
    Say(UnderPart, shown.Under);
    Rml::Element& done = Part(DonePart);
    done.SetProperty(Rml::PropertyId::Left, Rml::Property(shown.From * Percent, Rml::Unit::PERCENT));
    done.SetProperty(Rml::PropertyId::Width, Rml::Property(shown.Share * Percent, Rml::Unit::PERCENT));
    Draw();
}
