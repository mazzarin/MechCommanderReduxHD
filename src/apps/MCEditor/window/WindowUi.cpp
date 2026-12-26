#include "stdafx.h"
#include "window/WindowUi.h"
#include "IconPaths.h"
#include "ThemeColors.h"
#include "platform/MCWindows1252.h"
#include "window/IconPicture.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/StringUtilities.h>

#include <format>
#include <fstream>
#include <iterator>

namespace
{
    /// <summary>The documents' folder beside the program, or in the app's resources.</summary>
    constexpr std::string_view DOCUMENTS_FOLDER = "editor";
    constexpr char CONTEXT[] = "editor";
    /// <summary>The attributes an element's event is known by.</summary>
    constexpr char ACT[] = "act";
    constexpr char VALUE[] = "value";
    /// <summary>The class of one that can't be used now.</summary>
    constexpr char OFF_CLASS[] = "off";
    /// <summary>A field of several lines, whose Enter starts another.</summary>
    constexpr std::string_view MANY_LINES_TAG = "textarea";
    /// <summary>A command's icon ("icon:" and its number), and one that stands for none ("sign:" and EditorIcon's).</summary>
    constexpr std::string_view ICON_PICTURE = "icon:";
    constexpr std::string_view SIGN_PICTURE = "sign:";
    constexpr std::string_view MISSION_PICTURE = "mission:";
    /// <summary>An icon's side in points: twice what it's shown at, for a large scale's sake.</summary>
    constexpr int32_t ICON_PIXELS = 40;

    /// <summary>
    /// The systems' own faces for their windows' text, the first there is used, and the family the sheets name. The
    /// menus' face, which comes with the game, stands in for a system without any of them.
    /// </summary>
    constexpr char FAMILY[] = "Editor";
    struct FaceFile
    {
        const char* regular;
        /// <summary>Null where the one file has every weight.</summary>
        const char* bold;
    };

    constexpr FaceFile FACES[] = {
        {"/System/Library/Fonts/SFNS.ttf", nullptr},
        {"/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf"},
        {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"},
    };

    /// <summary>
    /// The narrow face of the match map's description, whose lines are kept as they show (Windows' box has it too), and its
    /// family. The windows' own stands in for it.
    /// </summary>
    constexpr char NARROW_FAMILY[] = "Narrow";
    constexpr char NARROW_FACE[] = "/System/Library/Fonts/Supplemental/Arial Narrow.ttf";
    /// <summary>In the menus' fonts folder.</summary>
    constexpr FaceFile OWN_FACE = {"fonts/SairaSemiCondensed-Medium.ttf", "fonts/SairaSemiCondensed-SemiBold.ttf"};
    constexpr auto REGULAR = static_cast<Rml::Style::FontWeight>(400);
    constexpr auto BOLD = static_cast<Rml::Style::FontWeight>(600);

    std::string hexOf(COLORREF color)
    {
        return std::format("#{:02x}{:02x}{:02x}", GetRValue(color), GetGValue(color), GetBValue(color));
    }

    MCRmlFiles::MCTokens tokensOf(const ThemeColors& colors)
    {
        return {
            {"--title", hexOf(colors.title)},     {"--bar", hexOf(colors.bar)},
            {"--pane", hexOf(colors.pane)},       {"--text", hexOf(colors.text)},
            {"--dim", hexOf(colors.dimText)},     {"--disabled", hexOf(colors.disabledText)},
            {"--line", hexOf(colors.line)},       {"--field", hexOf(colors.field)},
            {"--edge", hexOf(colors.edge)},       {"--under-edge", hexOf(colors.underEdge)},
            {"--hover", hexOf(colors.hover)},     {"--on", hexOf(colors.on)},
            {"--accent", hexOf(colors.accent)},   {"--on-accent", hexOf(colors.onAccent)},
            {"--tile", hexOf(colors.tile)},       {"--stop", hexOf(colors.stop)},
            {"--warning", hexOf(colors.warning)},
        };
    }

    /// <summary>The number after <paramref name="kind"/> in <paramref name="name"/>; none when it isn't one of them.</summary>
    std::optional<uint32_t> numberAfter(std::string_view name, std::string_view kind)
    {
        return name.starts_with(kind) ? wholeNumberOf<uint32_t>(name.substr(kind.size())) : std::nullopt;
    }

    /// <summary>The lines of the icon <paramref name="name"/>; no path for a name that is no icon's.</summary>
    IconLines iconOf(std::string_view name)
    {
        if (const auto command = numberAfter(name, ICON_PICTURE); command.has_value())
        {
            return {.path = commandIconLines(*command)};
        }

        if (const auto sign = numberAfter(name, SIGN_PICTURE);
            sign.has_value() && *sign <= static_cast<uint32_t>(EditorIcon::Check))
        {
            return plainIconLines(static_cast<EditorIcon>(*sign));
        }

        if (const auto mission = numberAfter(name, MISSION_PICTURE);
            mission.has_value() && *mission < std::size(MISSION_ICON_LINES))
        {
            return {.path = MISSION_ICON_LINES[*mission]};
        }

        return {};
    }
}

std::string uiText(const CString& text)
{
    return uiText(std::string_view(MCWindows1252::Utf8Of(text.GetString())));
}

std::string uiText(std::string_view text)
{
    return Rml::StringUtilities::EncodeRml(std::string(text));
}

std::string signRml(FindingTone tone)
{
    const bool isMistake = tone == FindingTone::Mistake;
    return tone == FindingTone::Plain
               ? std::string()
               : std::format("<img class=\"{}\" src=\"{}{}\"/>", isMistake ? "stop" : "warning", SIGN_PICTURE,
                             static_cast<int>(isMistake ? EditorIcon::Stop : EditorIcon::Warning));
}

void pickTextOf(Rml::Element& field)
{
    if (auto* input = rmlui_dynamic_cast<Rml::ElementFormControlInput*>(&field); input != nullptr)
    {
        input->Select();
    }
}

void giveKeysTo(Rml::Element& field)
{
    // RmlUi asks the style of the last frame whether it can.
    field.GetOwnerDocument()->UpdateDocument();
    field.Focus();
    pickTextOf(field);
}

void UiListener::listenTo(Rml::ElementDocument& document)
{
    for (const Rml::EventId id : {Rml::EventId::Click, Rml::EventId::Dblclick, Rml::EventId::Change,
                                  Rml::EventId::Mousedown, Rml::EventId::Blur})
    {
        document.AddEventListener(id, this, true);
    }
}

std::vector<UiAct> UiListener::take()
{
    if (auto* const list = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(_openList.get());
        list != nullptr && !list->IsSelectBoxVisible())
    {
        _openList.reset();
        // Before the click elsewhere that closed it.
        _acts.insert(_acts.begin(), {.name = list->GetAttribute<Rml::String>(ACT, ""),
                                     .kind = Rml::EventId::Change,
                                     .typed = list->GetValue()});
    }

    return std::exchange(_acts, {});
}

namespace
{
    /// <summary><paramref name="element"/> or the nearest it's in that has an event's name; null without one.</summary>
    template <typename ElementType> ElementType* actingOf(ElementType* element)
    {
        while (element != nullptr && !element->HasAttribute(ACT))
        {
            element = element->GetParentNode();
        }

        return element;
    }
}

bool isOff(const Rml::Element* element)
{
    const Rml::Element* const acting = actingOf(element);
    return acting != nullptr && acting->IsClassSet(OFF_CLASS);
}

void UiListener::ProcessEvent(Rml::Event& event)
{
    if (auto* const list = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(event.GetTargetElement());
        list != nullptr && event == Rml::EventId::Change && list->IsSelectBoxVisible())
    {
        _openList = event.GetTargetElement()->GetObserverPtr();
        return;
    }

    if (const Rml::Element* const acting = actingOf(event.GetTargetElement());
        acting != nullptr && !acting->IsClassSet(OFF_CLASS))
    {
        _acts.push_back({.name = acting->GetAttribute<Rml::String>(ACT, ""),
                         .value = acting->GetAttribute<Rml::String>(VALUE, ""),
                         .kind = event.GetId(),
                         .typed = event.GetParameter<Rml::String>("value", ""),
                         .button = event.GetParameter<int>("button", UiAct::LEFT_BUTTON)});
    }
}

WindowUi::WindowUi(SDL_Window& window, SDL_Renderer& renderer, PictureSource pictures)
    : _renderer(renderer)
    , _pictures(std::move(pictures))
    , _system(window)
    , _files(folder())
    , _recorder(
          [this](std::string_view name) -> std::expected<MCRmlRecorder::MCLoaded, std::string>
          {
              Picture picture;

              if (const IconLines icon = iconOf(name); icon.path != nullptr)
              {
                  picture = {.width = ICON_PIXELS,
                             .height = ICON_PIXELS,
                             .pixels = iconPicture(icon.path, icon.width, ICON_PIXELS),
                             .isSmooth = true};
              }
              else if (std::optional<Picture> found = _pictures(name); found.has_value())
              {
                  picture = std::move(*found);
              }
              else
              {
                  return std::unexpected("the editor has none of that name");
              }

              MCRmlRecorder::MCLoaded loaded;
              loaded.Width = picture.width;
              loaded.Height = picture.height;
              loaded.Texture = MCRmlRecorder::MakeTexture(picture.width, picture.height, std::move(picture.pixels),
                                                          picture.isSmooth);
              return loaded;
          })
    , _painter(MCUiSdl::DrawsOnChip(renderer) ? std::make_unique<MCUiSdl>(renderer) : nullptr)
{
}

WindowUi::~WindowUi()
{
    if (_context != nullptr)
    {
        Rml::Shutdown();
    }
}

std::expected<std::unique_ptr<WindowUi>, std::string> WindowUi::make(SDL_Window& window, SDL_Renderer& renderer,
                                                                     PictureSource pictures)
{
    std::unique_ptr<WindowUi> made(new WindowUi(window, renderer, std::move(pictures)));

    if (auto started = made->start(); !started)
    {
        return std::unexpected(started.error());
    }

    return made;
}

std::expected<void, std::string> WindowUi::start()
{
    // An update of the game's app, which this one is in, puts another version's documents there while the editor is open.
    MCRmlFiles::KeepTexts(folder());
    Rml::SetSystemInterface(&_system);
    Rml::SetFileInterface(&_files);
    Rml::SetRenderInterface(&_recorder);

    if (!Rml::Initialise())
    {
        return std::unexpected("RmlUi didn't start (its log says why)");
    }

    _context = Rml::CreateContext(CONTEXT, Rml::Vector2i(_width, _height));

    if (_context == nullptr)
    {
        Rml::Shutdown();
        return std::unexpected("RmlUi made no context for the window (its log says why)");
    }

    const auto* face = std::ranges::find_if(FACES,
                                            [](const FaceFile& file)
                                            {
                                                std::error_code error;
                                                return std::filesystem::exists(file.regular, error);
                                            });
    const FaceFile& used = face != std::end(FACES) ? *face : OWN_FACE;
    // A system's own has its whole path, which this keeps.
    const std::filesystem::path folder = MCRmlFiles::AppFolder();

    if (!loadFace(folder / used.regular, used.bold == nullptr ? Rml::Style::FontWeight::Auto : REGULAR, FAMILY) ||
        (used.bold != nullptr && !loadFace(folder / used.bold, BOLD, FAMILY)) ||
        (!loadFace(NARROW_FACE, REGULAR, NARROW_FAMILY) && !loadFace(folder / used.regular, REGULAR, NARROW_FAMILY)))
    {
        return std::unexpected(std::format("the windows' face {} can't be read (the log says why)", used.regular));
    }

    _files.SetTokens(tokensOf(LIGHT_COLORS));
    return {};
}

bool WindowUi::loadFace(const std::filesystem::path& file, Rml::Style::FontWeight weight, const char* family)
{
    // By the file's bytes: RmlUi's files are the documents' folder's alone (MCRmlFiles).
    std::ifstream stream(file, std::ios::binary);
    std::vector<Rml::byte> bytes{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};

    if (!stream || bytes.empty())
    {
        return false;
    }

    _faces.push_back(std::move(bytes));
    return Rml::LoadFontFace(_faces.back(), family, Rml::Style::FontStyle::Normal, weight);
}

void WindowUi::setSize(int32_t width, int32_t height, float scale)
{
    _width = (std::max)(width, 1);
    _height = (std::max)(height, 1);
    _scale = scale;
    _context->SetDimensions(Rml::Vector2i(_width, _height));
    _context->SetDensityIndependentPixelRatio(scale);
}

void WindowUi::setDark(bool dark)
{
    if (dark == _isDark)
    {
        return;
    }

    _isDark = dark;
    _files.SetTokens(tokensOf(dark ? DARK_COLORS : LIGHT_COLORS));
    Rml::Factory::ClearStyleSheetCache();

    for (int32_t i = 0; i < _context->GetNumDocuments(); i++)
    {
        _context->GetDocument(i)->ReloadStyleSheet();
    }
}

std::expected<std::reference_wrapper<Rml::ElementDocument>, std::string> WindowUi::load(const std::string& file)
{
    Rml::ElementDocument* document = _context->LoadDocument(file);

    if (document == nullptr)
    {
        return std::unexpected(std::format("the window's {} can't be read (the log says why)", file));
    }

    return *document;
}

std::filesystem::path WindowUi::folder()
{
    return MCRmlFiles::AppFolder().parent_path() / DOCUMENTS_FOLDER;
}

void WindowUi::forgetPicture(const std::string& name)
{
    Rml::ReleaseTexture(name);
}

bool WindowUi::isTyping() const
{
    const Rml::Element* focus = _context->GetFocusElement();
    return focus != nullptr &&
           (focus->GetTagName() == MANY_LINES_TAG ||
            (focus->GetTagName() == "input" && focus->GetAttribute<Rml::String>("type", "text") == "text"));
}

void WindowUi::typeInField(const std::function<void()>& type)
{
    auto* const field = rmlui_dynamic_cast<Rml::ElementFormControl*>(_context->GetFocusElement());
    const Rml::String before = field != nullptr ? field->GetValue() : Rml::String();
    type();

    if (field == nullptr || field != _context->GetFocusElement())
    {
        return;
    }

    if (const Rml::String after = field->GetValue(); after.size() < before.size())
    {
        field->DispatchEvent(Rml::EventId::Change, {{"value", Rml::Variant(after)}});
    }
}

bool WindowUi::isTypingLines() const
{
    const Rml::Element* focus = _context->GetFocusElement();
    return focus != nullptr && focus->GetTagName() == MANY_LINES_TAG;
}

void WindowUi::update()
{
    _context->Update();
}

std::expected<void, std::string> WindowUi::draw()
{
    _recorder.Begin(_width, _height);
    _context->Render();

    const std::shared_ptr<const MCUiDraws> draws = _recorder.Finish();

    if (_painter == nullptr)
    {
        return drawWithoutChip(*draws);
    }

    if (auto drawn = _painter->Draw(draws, 1.0f); !drawn)
    {
        // The next picture is drawn without it.
        SDL_Log("The map editor's window: %s", drawn.error().What.c_str());
        _painter.reset();
    }

    return {};
}

std::expected<void, std::string> WindowUi::drawWithoutChip(const MCUiDraws& draws)
{
    // SDL draws small triangles with gaps between them: the menus' own drawing has none.
    if (auto drawn = _software.Draw(draws); !drawn)
    {
        return drawn;
    }

    const SDL_Surface& picture = *_software.Picture();

    if (_softwarePicture == nullptr || _softwarePicture->w != picture.w || _softwarePicture->h != picture.h)
    {
        _softwarePicture.reset(
            SDL_CreateTexture(&_renderer, picture.format, SDL_TEXTUREACCESS_STREAMING, picture.w, picture.h));
    }

    if (_softwarePicture == nullptr ||
        !SDL_SetTextureBlendMode(_softwarePicture.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED) ||
        !SDL_UpdateTexture(_softwarePicture.get(), nullptr, picture.pixels, picture.pitch) ||
        !SDL_RenderTexture(&_renderer, _softwarePicture.get(), nullptr, nullptr))
    {
        return std::unexpected(SDL_GetError());
    }

    return {};
}
