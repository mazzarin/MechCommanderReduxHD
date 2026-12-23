#include "stdafx.h"
#include "ui/MCRmlScreen.h"
#include "ui/MCMenusStyle.h"
#include "lib/MCFirstUse.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlKit.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlSystem.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/FontEngineInterface.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/TextShapingContext.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/StringUtilities.h>

#include <cstdlib>
#include <functional>
#include <set>
#include <tuple>

namespace
{
    /// <summary>A document's head's end, and the body put after it for a document of its head alone.</summary>
    constexpr std::string_view HeadEnd = "</head>";
    constexpr std::string_view EmptyBody = "<body/></rml>";

    /// <summary>The design system's letter sizes' and weights' tokens (tokens.rcss), and a size's unit.</summary>
    constexpr std::string_view SizeTokens = "--font-";
    constexpr std::string_view WeightTokens = "--weight-";
    constexpr std::string_view DpUnit = "dp";

    /// <summary>The hint line's part for the screen's keys (ui/look.rcss).</summary>
    constexpr const char* KeysClass = "keys";
    /// <summary>
    /// The keys whose hints a hint line too short for all it says drops, the first first (round 16: ENTER, then SPACE),
    /// as named in lower case; the mouse's hints go next, the other keys' stay (MCRmlKit::Fit).
    /// </summary>
    constexpr std::array<std::string_view, 3> DroppedFirst = {"f7", "enter", "space"};
    /// <summary>An element the focus goes to first when the screen shows (the look's convention).</summary>
    constexpr const char* FirstFocusAttribute = "data-first";
    /// <summary>The arrow keys, which the hint line boxes one by one, narrower (the look's <c>.key.updown</c>).</summary>
    constexpr std::array<std::string_view, 4> ArrowKeys = {"↑", "↓", "←", "→"};
    constexpr char KeySeparator = ' ';
    /// <summary>A text box's text, as its attribute and its change event's parameter.</summary>
    constexpr const char* ValueAttribute = "value";

    /// <summary>
    /// The parameters RmlUi gives a key event for the modifiers held (Context::GenerateKeyModifierEventParameters'),
    /// each with its flag: the flags the layer pressed the key with (MCRmlLayer::HandleEvent), as OnKey takes them.
    /// </summary>
    constexpr std::array<std::pair<const char*, int>, 4> ModifierParameters = {{
        {"ctrl_key", Rml::Input::KM_CTRL},
        {"shift_key", Rml::Input::KM_SHIFT},
        {"alt_key", Rml::Input::KM_ALT},
        {"meta_key", Rml::Input::KM_META},
    }};

    /// <summary>The modifiers (RmlUi's flags) held for RmlUi's key event <paramref name="key"/>.</summary>
    int ModifiersOf(const Rml::Event& key)
    {
        int modifiers = 0;

        for (const auto& [parameter, flag] : ModifierParameters)
        {
            modifiers |= key.GetParameter<int>(parameter, 0) != 0 ? flag : 0;
        }

        return modifiers;
    }

    /// <summary>
    /// A hint's key boxed for the hint line: arrows each in a box of their own (<c>↑ ↓</c>), as the frames draw them;
    /// any other key in one (<c>Q E</c>).
    /// </summary>
    std::string KeyBoxes(std::string_view key)
    {
        std::string arrows;

        for (const auto part : std::views::split(key, KeySeparator))
        {
            const std::string_view arrow(part.begin(), part.end());

            if (std::ranges::find(ArrowKeys, arrow) == ArrowKeys.end())
            {
                return std::format("<span class=\"key\">{}</span>", key);
            }

            arrows += std::format("<span class=\"key updown\">{}</span>", arrow);
        }

        return arrows;
    }
}

/// <summary>
/// One of a screen's listeners: a function called with the event. A click can close its own screen (BACK, CANCEL):
/// the action and its screen are pinned while it runs, so the screen's Destroy (its listeners let go) frees them only
/// once the event is done with them.
/// </summary>
class MCRmlScreen::MCAction final
    : public Rml::EventListener
    , public std::enable_shared_from_this<MCAction>
{
public:
    MCAction(std::weak_ptr<MCRmlScreen> screen, std::function<void(Rml::Event&)> act)
        : _Screen(std::move(screen)), _Act(std::move(act))
    {
    }

    void ProcessEvent(Rml::Event& event) override
    {
        // Let go of in reverse: the screen first (which may free it), then the action.
        const std::shared_ptr<MCAction> action = shared_from_this();
        const std::shared_ptr<MCRmlScreen> screen = _Screen.lock();
        _Act(event);
    }

private:
    std::weak_ptr<MCRmlScreen> _Screen;
    std::function<void(Rml::Event&)> _Act;
};

// Out of line: the listeners' actions are only known here.
MCRmlScreen::MCRmlScreen() = default;

MCRmlScreen::~MCRmlScreen()
{
    Destroy();
}

MCRmlLayer& MCRmlScreen::Layer() const
{
    SDL_assert(_Layer.has_value());
    return _Layer->get();
}

MCOptionalRef<Rml::ElementDocument> MCRmlScreen::Document() const
{
    // Only a document is watched (Read).
    return MCOptionalOf(static_cast<Rml::ElementDocument*>(_Document.get()));
}

MCOptionalRef<Rml::Element> MCRmlScreen::ElementById(const std::string& id) const
{
    return _Document ? MCOptionalOf(_Document->GetElementById(id)) : std::nullopt;
}

void MCRmlScreen::ReadStyle()
{
    if (_Destroyed || _Document || !_Error.empty())
    {
        return;
    }

    // Port-only (lib/MCFirstUse.h): a document the game's thread reads in play (a screen over the battlefield).
    const MCFirstUseScope use(
        MCFirstUseKind::Build, [this] { return std::format("a menus' document styled: {}", _Path); }, 0);
    // The document read, and its style sheets into RmlUi's cache, which its read then finds: its head alone read as a
    // document of its own, closed at once (a quarter of a large screen's first read: the briefing's four sheets, 2.9 of
    // 12.3 ms on the M4 Pro).
    Rml::FileInterface* const files = Rml::GetFileInterface();
    const Rml::FileHandle file = files != nullptr ? files->Open(_Path) : 0;

    if (file == 0)
    {
        Unreadable();
        return;
    }

    _Text.assign(files->Length(file), '\0');
    _Text.resize(files->Read(_Text.data(), _Text.size(), file));
    files->Close(file);

    if (const size_t head = _Text.find(HeadEnd); head != std::string::npos)
    {
        std::string text = _Text.substr(0, head + HeadEnd.size());
        text += EmptyBody;

        if (Rml::ElementDocument* const style = Layer().Context().LoadDocumentFromMemory(text, _Path); style != nullptr)
        {
            style->Close();
            Layer().NoteChange();
        }
    }
}

void MCRmlScreen::Read()
{
    if (_Destroyed || _Document || !_Error.empty())
    {
        return;
    }

    const MCFirstUseScope use(
        MCFirstUseKind::Build, [this] { return std::format("a menus' document read: {}", _Path); }, 0);
    Rml::Context& context = Layer().Context();
    MakeModels(context);
    Rml::ElementDocument* const document =
        _Text.empty() ? context.LoadDocument(_Path) : context.LoadDocumentFromMemory(_Text, _Path);
    _Text.clear();
    _Text.shrink_to_fit();

    if (document == nullptr)
    {
        Unreadable();
        return;
    }

    // Hidden until shown: it is styled and laid out, and its first frame recorded, while the screen before shows.
    _Document = document->GetObserverPtr();
    document->Hide();
    Layer().NoteChange();
    Layer().Kit().Attach(*document);
    OnLoaded(*document);

    // Port-only (SPEC-menus.md's INTERFACE STYLE): the small button of a screen drawn in both styles, as the key.
    if (ElementById(MCMenusStyle::ButtonId).has_value())
    {
        OnClick(MCMenusStyle::ButtonId, [] { MCMenusStyle::Press(); });
    }
}

void MCRmlScreen::Unreadable()
{
    _Error = std::format("the menus' document {} can't be read (the log says why)", _Path);
}

// NOLINTNEXTLINE(readability-make-member-function-const): a step of Prepare, which takes non-const members
void MCRmlScreen::LayOut()
{
    if (const MCOptionalRef<Rml::ElementDocument> document = Document(); document.has_value())
    {
        document->get().UpdateDocument();
    }
}

void MCRmlScreen::ReadPictures()
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

    // Port-only (SPEC-menus.md: no late read): what its first frame draws, read and decoded on the menus' readers
    // while the screen before shows; those drawn already (RmlUi keeps them) left out. Then what it hides now (its other
    // tabs), not waited for: in before they show.
    if (!_Destroyed && document.has_value() && menus.has_value())
    {
        _Pictures.push_back(
            MCRmlArt::ReadAhead(MCRmlArt::SourcesOf(document->get()), menus->get().Hd(), menus->get().Files()));
        std::vector<std::string> hidden = MCRmlArt::HiddenSourcesOf(document->get());
        std::ranges::move(LaterPictures(), std::back_inserter(hidden));
        _Hidden.push_back(MCRmlArt::ReadAhead(hidden, menus->get().Hd(), menus->get().Files()));
    }
}

void MCRmlScreen::ReadLaterPictures()
{
    if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running(); !_Destroyed && _Document && menus.has_value())
    {
        _Hidden.push_back(MCRmlArt::ReadAhead(LaterPictures(), menus->get().Hd(), menus->get().Files()));
    }
}

void MCRmlScreen::ReadFilesAhead() const
{
    if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
        !_Destroyed && !_Document && _Error.empty() && menus.has_value())
    {
        menus->get().Files().ReadAhead(_Path);
    }
}

void MCRmlScreen::Record()
{
    // A hidden document draws nothing, so its first draw (its letters' textures and its pictures' reads) is made by
    // its first shown frame; here what can be made without showing it: its layout, done.
    _Recorded = static_cast<bool>(_Document);
}

std::vector<MCScreenChange::MCPiece> MCRmlScreen::Prepare(MCPrepared when)
{
    const std::weak_ptr<MCRmlScreen> self = weak_from_this();
    const auto step = [self](void (MCRmlScreen::*work)())
    {
        return [self, work]
        {
            if (const std::shared_ptr<MCRmlScreen> screen = self.lock(); screen != nullptr && !screen->_Destroyed)
            {
                ((*screen).*work)();
            }
        };
    };

    std::vector<MCScreenChange::MCPiece> pieces;

    // Port-only (SPEC-menus.md: no stutter): in the dark, the files read on the menus' readers from the press, and the
    // document's read waiting for the screen before to fade out whole (at once with no change fading: a change made at
    // once, or the job of one that fades out after it).
    if (when == MCPrepared::InTheDark)
    {
        pieces.push_back({.Part = "menus.files",
                          .Run = [self]
                          {
                              if (const std::shared_ptr<MCRmlScreen> screen = self.lock(); screen != nullptr)
                              {
                                  screen->ReadFilesAhead();
                              }
                          }});
        pieces.push_back(
            {.Part = "menus.dark", .Until = [] { return MCScreenChange::Phase() != MCScreenChange::MCPhase::Out; }});
    }

    pieces.push_back({.Part = "menus.style", .Run = step(&MCRmlScreen::ReadStyle)});
    pieces.push_back({.Part = "menus.read", .Run = step(&MCRmlScreen::Read)});
    pieces.push_back({.Part = "menus.layout", .Run = step(&MCRmlScreen::LayOut)});
    // Live, the pictures read ahead as the screen before fades out, waited for; in the dark, its Ready waits for them.
    MCScreenChange::MCPiece pictures{.Part = "menus.pictures", .Run = step(&MCRmlScreen::ReadPictures)};

    if (when == MCPrepared::Live)
    {
        pictures.Until = [self]
        {
            const std::shared_ptr<MCRmlScreen> screen = self.lock();
            return screen == nullptr || screen->PicturesIn();
        };
    }

    pieces.push_back(std::move(pictures));
    pieces.push_back({.Part = "menus.record", .Run = step(&MCRmlScreen::Record)});
    return pieces;
}

std::expected<void, std::string> MCRmlScreen::Open()
{
    for (const MCScreenChange::MCPiece& piece : Prepare())
    {
        piece.Run();
    }

    if (!_Error.empty())
    {
        return std::unexpected(_Error);
    }

    Show();
    return {};
}

void MCRmlScreen::MakeLetters() const
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();
    Rml::FontEngineInterface* const fonts = Rml::GetFontEngineInterface();

    if (!document.has_value() || fonts == nullptr || document->get().GetRenderManager() == nullptr)
    {
        return;
    }

    // Styled at its layer's unit as it is now.
    document->get().UpdateDocument();

    // Its faces' families and styles, and the sizes and weights it uses: of every element, shown or not.
    using MCFace = std::tuple<std::string, Rml::Style::FontStyle>;
    std::set<MCFace> faces;
    std::set<int> sizes;
    std::set<Rml::Style::FontWeight> weights;
    std::set<Rml::Character> letters;
    const auto walk = [&letters](Rml::Element& root, const std::function<void(Rml::Element&)>& each)
    {
        std::vector<Rml::Element*> left = {&root};

        while (!left.empty())
        {
            Rml::Element* const element = left.back();
            left.pop_back();
            each(*element);

            if (const auto* const words = dynamic_cast<const Rml::ElementText*>(element); words != nullptr)
            {
                for (Rml::StringIteratorU8 letter(words->GetText()); letter; ++letter)
                {
                    letters.insert(*letter);
                }
            }

            for (int child = 0; child < element->GetNumChildren(true); ++child)
            {
                left.push_back(element->GetChild(child));
            }
        }
    };

    walk(document->get(),
         [&faces, &sizes, &weights](Rml::Element& element)
         {
             const Rml::ComputedValues& values = element.GetComputedValues();
             faces.emplace(values.font_family(), values.font_style());
             // As RmlUi asks for a face (ElementStyle): its size in whole pixels.
             sizes.insert(static_cast<int>(values.font_size()));
             weights.insert(values.font_weight());
         });

    // And every size and weight the design system has (tokens.rcss's --font-* in dp, --weight-*), at the layer's unit:
    // a list's rows, made only as its model fills them (in play), are styled in them too.
    if (const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running(); menus.has_value())
    {
        const float unit = document->get().GetContext()->GetDensityIndependentPixelRatio();

        for (const auto& [name, value] : menus->get().Files().Tokens())
        {
            char* end = nullptr;
            const float number = std::strtof(value.c_str(), &end);
            const std::string_view rest(end, value.c_str() + value.size());

            if (end == value.c_str())
            {
                continue;
            }

            if (name.starts_with(SizeTokens) && rest == DpUnit)
            {
                sizes.insert(static_cast<int>(number * unit));
            }
            else if (name.starts_with(WeightTokens) && rest.empty())
            {
                weights.insert(static_cast<Rml::Style::FontWeight>(static_cast<int>(number)));
            }
        }
    }

    // The letters: every printable ASCII one (a face starts with them), those the menus write past them, and those of
    // every document on every layer. A face's letters are shared by every screen that draws in it: one laid out later
    // with a letter its picture lacks (the loading screen's "·", hidden) has it made again as it's next drawn.
    constexpr char FirstPrintable = ' ';
    constexpr char LastPrintable = '~';
    // (Kept: the iterator reads the string it is given where it lies.)
    static const Rml::String MenusLetters = "\u00b7\u00d7\u00a9\u2039\u203a\u2190\u2191\u2192\u2193";

    for (char letter = FirstPrintable; letter <= LastPrintable; ++letter)
    {
        letters.insert(static_cast<Rml::Character>(letter));
    }

    for (Rml::StringIteratorU8 letter(MenusLetters); letter; ++letter)
    {
        letters.insert(*letter);
    }

    for (int at = 0; at < Rml::GetNumContexts(); ++at)
    {
        if (Rml::Context* const context = Rml::GetContext(at); context != nullptr)
        {
            for (int shown = 0; shown < context->GetNumDocuments(); ++shown)
            {
                walk(*context->GetDocument(shown), [](Rml::Element&) {});
            }
        }
    }

    std::string text;

    for (const Rml::Character letter : letters)
    {
        text += Rml::StringUtilities::ToUTF8(letter);
    }

    Rml::RenderManager& render = *document->get().GetRenderManager();
    const Rml::String language;
    const Rml::TextShapingContext shaping{.language = language};
    const Rml::ColourbPremultiplied white(255, 255, 255, 255);

    for (const auto& [family, style] : faces)
    {
        for (const int size : sizes)
        {
            for (const Rml::Style::FontWeight weight : weights)
            {
                const Rml::FontFaceHandle face = fonts->GetFontFaceHandle(family, style, weight, size);

                if (face == 0)
                {
                    continue;
                }

                Rml::TexturedMeshList meshes;
                fonts->GenerateString(render, face, 0, text, {}, white, 1.0f, shaping, meshes);

                for (const Rml::TexturedMesh& mesh : meshes)
                {
                    // Made by asking its size (RmlUi makes a texture as it's first used).
                    static_cast<void>(mesh.texture.GetDimensions());
                }
            }
        }
    }
}

bool MCRmlScreen::Ready() const
{
    return _Recorded && _Error.empty() && PicturesIn();
}

namespace
{
    /// <summary>Whether every batch of <paramref name="batches"/> is made (each moved on a step first).</summary>
    bool AllMade(const std::vector<std::shared_ptr<MCRmlArt::MCPicturesAhead>>& batches)
    {
        return std::ranges::all_of(batches, [](const std::shared_ptr<MCRmlArt::MCPicturesAhead>& pictures)
                                   { return pictures->Advance(); });
    }
}

void MCRmlScreen::FinishPictures()
{
    for (const std::vector<std::shared_ptr<MCRmlArt::MCPicturesAhead>>* batches : {&_Pictures, &_Hidden})
    {
        for (const std::shared_ptr<MCRmlArt::MCPicturesAhead>& pictures : *batches)
        {
            pictures->Finish();
        }
    }
}

bool MCRmlScreen::PicturesIn() const
{
    return AllMade(_Pictures);
}

bool MCRmlScreen::HiddenPicturesIn() const
{
    return AllMade(_Hidden);
}

MCOptionalRef<Rml::Element> MCRmlScreen::FirstFocus(Rml::ElementDocument& document)
{
    Rml::Element* first = document.QuerySelector(std::format("[{}]", FirstFocusAttribute));
    return first != nullptr ? MCOptionalRef<Rml::Element>(*first) : std::nullopt;
}

void MCRmlScreen::FocusListAfter(const std::string& id)
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!document.has_value())
    {
        return;
    }

    // The new rows made first (the model's change), then the focus where it belongs.
    Layer().Context().Update();
    const Rml::Element* control = document->get().GetElementById(id);
    Rml::Element* focused = document->get().GetFocusLeafNode();

    if (control != nullptr && focused != nullptr && (focused == control || control->Contains(focused)))
    {
        return;
    }

    if (const MCOptionalRef<Rml::Element> row = FirstFocus(document->get()); row.has_value())
    {
        row->get().Focus(true);
    }
}

void MCRmlScreen::Show()
{
    if (!_Document || _Destroyed)
    {
        return;
    }

    OnShow();
    ShowKeys();
    ShowDocument();
}

void MCRmlScreen::ShowDocument()
{
    Rml::ElementDocument& document = Document()->get();
    document.Show(Modal ? Rml::ModalFlag::Modal : Rml::ModalFlag::None, Rml::FocusFlag::Document);

    // The focus on what the player most likely wants, without its ring until a key is pressed.
    if (const MCOptionalRef<Rml::Element> first = FirstFocus(document); first.has_value())
    {
        first->get().Focus(false);
    }

    _Shown = true;
    Layer().Shown(*this);
}

void MCRmlScreen::ShowKeys()
{
    if (!_Document)
    {
        return;
    }

    // The hint line's right: the screen's own keys, each boxed before what it does.
    std::string keys;
    std::vector<MCRmlKeyHint> hints = Keys;

    // Port-only (SPEC-menus.md's INTERFACE STYLE): CLASSIC's documents have no hint line.
    if (!StyleDocument().empty())
    {
        hints.push_back({MCMenusStyle::KeyName, MCMenusStyle::ClassicWord});
    }

    for (const MCRmlKeyHint& hint : hints)
    {
        const auto first = std::ranges::find(DroppedFirst, Rml::StringUtilities::ToLower(hint.Key));
        const std::string turn = first == DroppedFirst.end() ? std::string()
                                                             : std::format(" {}=\"{}\"", MCRmlKit::DropAttribute,
                                                                           first - DroppedFirst.begin() + 1);
        keys += std::format("<span class=\"hint\"{}>{}{}</span>", turn, KeyBoxes(hint.Key), hint.Does);
    }

    Rml::ElementList parts;
    _Document->GetElementsByClassName(parts, KeysClass);

    for (Rml::Element* part : parts)
    {
        part->SetInnerRML(keys);
    }
}

void MCRmlScreen::Hide()
{
    if (const MCOptionalRef<Rml::ElementDocument> document = Document(); document.has_value() && _Shown)
    {
        document->get().Hide();
    }

    if (_Shown)
    {
        _Shown = false;
        // Its first frame took its pictures; any it didn't draw are dropped.
        _Pictures.clear();
        _Hidden.clear();

        if (_Layer.has_value())
        {
            Layer().Hidden(*this);
            FocusBelow();
        }

        OnHide();
    }
}

void MCRmlScreen::FocusBelow()
{
    // RmlUi gives the keys' focus back to the document focused before, but only one in its focus history, and a kept
    // screen shown again with the focus still in it (nothing shown since it hid) isn't put back in the history: a window
    // over it then hid with the focus left in the window (SAVE GAME's NAME took no keys after the overwrite's question,
    // LOAD GAME's list none after DELETE's). So the screen now on top takes it: where it had it, or where it opens with it.
    Rml::Element* focus = Layer().Context().GetFocusElement();
    const MCOptionalRef<MCRmlScreen> top = Layer().Top();

    if (!_Document || focus == nullptr || focus->GetOwnerDocument() != _Document.get() || !top.has_value() ||
        !top->get()._Document)
    {
        return;
    }

    Rml::ElementDocument& below = top->get().Document()->get();

    if (Rml::Element* leaf = below.GetFocusLeafNode(); leaf != &below && leaf->IsVisible(true))
    {
        leaf->Focus(false);
    }
    else if (const MCOptionalRef<Rml::Element> first = top->get().FirstFocus(below); first.has_value())
    {
        first->get().Focus(false);
    }
    else
    {
        below.Focus(false);
    }
}

bool MCRmlScreen::Listen(const std::string& id, Rml::EventId event, std::function<void(Rml::Event&)> act)
{
    const MCOptionalRef<Rml::Element> element = ElementById(id);

    if (!element.has_value())
    {
        SDL_Log("Menus: %s has no element '%s' to listen to", _Path.c_str(), id.c_str());
        return false;
    }

    auto action = std::make_shared<MCAction>(weak_from_this(), std::move(act));
    element->get().AddEventListener(event, action.get());
    _Listening.push_back(MCListening{
        .Element = element->get().GetObserverPtr(), .Event = static_cast<int>(event), .Action = std::move(action)});
    return true;
}

bool MCRmlScreen::OnClick(const std::string& id, std::function<void()> act)
{
    return Listen(id, Rml::EventId::Click, [act = std::move(act)](Rml::Event&) { act(); });
}

bool MCRmlScreen::OnChange(const std::string& id, std::function<void(int value)> act)
{
    return Listen(id, Rml::EventId::Change,
                  [act = std::move(act)](Rml::Event& event) { act(event.GetParameter<int>("value", 0)); });
}

bool MCRmlScreen::OnText(const std::string& id, std::function<void(const std::string& text, bool enter)> act)
{
    const MCOptionalRef<Rml::Element> element = ElementById(id);

    if (!element.has_value())
    {
        SDL_Log("Menus: %s has no text box '%s'", _Path.c_str(), id.c_str());
        return false;
    }

    // RmlUi's text boxes say ENTER as a change with its "linebreak".
    auto action = std::make_shared<MCAction>(
        weak_from_this(), [act = std::move(act)](Rml::Event& event)
        { act(event.GetParameter<Rml::String>(ValueAttribute, ""), event.GetParameter<bool>("linebreak", false)); });
    element->get().AddEventListener(Rml::EventId::Change, action.get());
    _Listening.push_back(MCListening{.Element = element->get().GetObserverPtr(),
                                     .Event = static_cast<int>(Rml::EventId::Change),
                                     .Action = std::move(action)});
    return true;
}

bool MCRmlScreen::OnChatLine(const std::string& id, std::function<bool(const std::string& line)> say)
{
    const MCOptionalRef<Rml::Element> element = ElementById(id);

    if (!element.has_value())
    {
        SDL_Log("Menus: %s has no chat box '%s'", _Path.c_str(), id.c_str());
        return false;
    }

    return OnText(id,
                  [box = element->get().GetObserverPtr(), say = std::move(say)](const std::string& typed, bool enter)
                  {
                      if (!enter || !say(typed))
                      {
                          return;
                      }

                      if (Rml::Element* shown = box.get(); shown != nullptr)
                      {
                          EmptyChatBox(*shown);
                      }
                  });
}

void MCRmlScreen::EmptyChatBox(Rml::Element& box)
{
    if (!box.GetAttribute<Rml::String>(ValueAttribute, "").empty())
    {
        box.SetAttribute(ValueAttribute, std::string());
    }
}

bool MCRmlScreen::OnChangeIn(const std::string& id, std::function<void(const Rml::Element& control, int value)> act)
{
    const MCOptionalRef<Rml::Element> element = ElementById(id);

    if (!element.has_value())
    {
        SDL_Log("Menus: %s has no element '%s' to change in", _Path.c_str(), id.c_str());
        return false;
    }

    // A control's change rises to it (RmlUi's change event bubbles), from its target.
    auto action =
        std::make_shared<MCAction>(weak_from_this(),
                                   [act = std::move(act)](Rml::Event& event)
                                   {
                                       if (const Rml::Element* target = event.GetTargetElement(); target != nullptr)
                                       {
                                           act(*target, event.GetParameter<int>("value", 0));
                                       }
                                   });
    element->get().AddEventListener(Rml::EventId::Change, action.get());
    _Listening.push_back(MCListening{.Element = element->get().GetObserverPtr(),
                                     .Event = static_cast<int>(Rml::EventId::Change),
                                     .Action = std::move(action)});
    return true;
}

bool MCRmlScreen::OnKey(int /*key*/, int /*modifiers*/)
{
    return false;
}

void MCRmlScreen::TakeKeysFirst()
{
    if (!_Document)
    {
        SDL_Log("Menus: %s has no document to take its keys from", _Path.c_str());
        return;
    }

    auto action = std::make_shared<MCAction>(weak_from_this(),
                                             [this](Rml::Event& event)
                                             {
                                                 const int key =
                                                     event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN);

                                                 if (OnKey(key, ModifiersOf(event)))
                                                 {
                                                     event.StopPropagation();
                                                 }
                                             });
    _Document->AddEventListener(Rml::EventId::Keydown, action.get());
    _Listening.push_back(MCListening{
        .Element = _Document, .Event = static_cast<int>(Rml::EventId::Keydown), .Action = std::move(action)});
}

void MCRmlScreen::Destroy()
{
    if (_Destroyed)
    {
        return;
    }

    OnDestroy();
    _Destroyed = true;
    Hide();
    _Pictures.clear();
    _Hidden.clear();

    CloseDocument();

    if (_Layer.has_value())
    {
        Layer().Remove(*this);
    }
}

void MCRmlScreen::CloseDocument()
{
    if (const MCOptionalRef<Rml::ElementDocument> document = Document(); document.has_value())
    {
        // The listeners off their elements first: RmlUi destroys a closed document's elements a frame later. One whose
        // element is gone already (rows put in again) went with it.
        for (MCListening& listening : _Listening)
        {
            if (listening.Element)
            {
                listening.Element->RemoveEventListener(static_cast<Rml::EventId>(listening.Event),
                                                       listening.Action.get());
            }
        }

        _Listening.clear();

        if (_Layer.has_value())
        {
            Layer().Kit().Detach(*document);
            Layer().NoteChange();
        }

        document->get().Close();
        _Document.reset();
    }
}

namespace
{
    /// <summary>Calls <paramref name="act"/> with each element of <paramref name="root"/> that has an id.</summary>
    void EachWithId(Rml::Element& root, const std::function<void(Rml::Element&)>& act)
    {
        for (int at = 0; at < root.GetNumChildren(); ++at)
        {
            Rml::Element& child = *root.GetChild(at);

            if (!child.GetId().empty())
            {
                act(child);
            }

            EachWithId(child, act);
        }
    }
}

MCRmlScreen::MCTyping MCRmlScreen::Typing() const
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    // The focus may be on a part inside the box (a click on its words).
    for (const Rml::Element* at = document.has_value() ? document->get().GetFocusLeafNode() : nullptr; at != nullptr;
         at = at->GetParentNode())
    {
        if (const auto* box = dynamic_cast<const Rml::ElementFormControlInput*>(at); box != nullptr)
        {
            MCTyping typing{.Id = box->GetId(), .Words = box->GetValue()};
            box->GetSelection(&typing.From, &typing.To, nullptr);

            // RmlUi doesn't say where the caret is with nothing selected: the words' end, where a line is typed.
            if (typing.From == typing.To)
            {
                typing.From = typing.To = static_cast<int>(Rml::StringUtilities::LengthUTF8(typing.Words));
            }

            return typing;
        }
    }

    return {};
}

MCRmlScreen::MCTyping MCRmlScreen::TypingOr(MCTyping typing, const std::string& say, const std::string& words)
{
    if (!typing.Id.empty() || words.empty())
    {
        return typing;
    }

    const int end = static_cast<int>(Rml::StringUtilities::LengthUTF8(words));
    return {.Id = say, .Words = words, .From = end, .To = end};
}

void MCRmlScreen::TakeTyping(const std::string& id, const MCTyping& typing) const
{
    const MCOptionalRef<Rml::Element> element = ElementById(id);
    auto* box = element.has_value() ? dynamic_cast<Rml::ElementFormControlInput*>(&element->get()) : nullptr;

    if (box == nullptr || !box->IsVisible(true))
    {
        return;
    }

    box->Focus(false);
    box->SetSelectionRange(typing.From, typing.To);
}

std::function<void()> MCRmlScreen::TypeAgainIn(std::string id) const
{
    return [self = weak_from_this(), id = std::move(id)]
    {
        const std::shared_ptr<const MCRmlScreen> screen = self.lock();

        if (screen == nullptr)
        {
            return;
        }

        if (const MCOptionalRef<Rml::Element> box = screen->ElementById(id); box.has_value())
        {
            screen->TakeTyping(id, TypingOr({}, id, box->get().GetAttribute<Rml::String>("value", {})));
        }
    };
}

void MCRmlScreen::Restyle()
{
    const std::string wanted = StyleDocument();

    if (_Destroyed || wanted.empty() || wanted == _Path)
    {
        return;
    }

    if (!_Document)
    {
        _Path = wanted;
        return;
    }

    std::map<std::string, float>& scrolled = _Scrolled[_Path];
    scrolled.clear();
    EachWithId(Document()->get(),
               [&scrolled](Rml::Element& element)
               {
                   if (const float top = element.GetScrollTop(); top > 0.0f)
                   {
                       scrolled[element.GetId()] = top;
                   }
               });

    // Its models let go, then its document, as a screen destroyed lets them go; the layer keeps it in its place.
    const bool shown = std::exchange(_Shown, false);
    OnStyleLeft();
    CloseDocument();
    _Path = wanted;
    _Recorded = false;
    _Pictures.clear();
    _Hidden.clear();
    ReadStyle();
    Read();

    if (!_Document)
    {
        return;
    }

    // Filled, laid out and its pictures in before it shows: its first frame is whole.
    OnStyleTaken(false);
    Layer().Context().Update();
    LayOut();
    ReadPictures();

    for (const std::shared_ptr<MCRmlArt::MCPicturesAhead>& pictures : _Pictures)
    {
        pictures->Finish();
    }

    Record();

    if (!shown)
    {
        return;
    }

    ShowKeys();
    ShowDocument();
    OnStyleTaken(true);
    // Laid out as shown, for the lists to have what they scroll.
    Layer().Context().Update();

    for (const auto& [id, top] : _Scrolled[_Path])
    {
        if (const MCOptionalRef<Rml::Element> element = ElementById(id); element.has_value())
        {
            element->get().SetScrollTop(top);
        }
    }
}

void MCRmlScreen::Close()
{
    if (_Layer.has_value())
    {
        Layer().Remove(*this);
    }
}
