#pragma once

#include "FindingTone.h"
#include "window/WindowSdl.h"

#include "platform/MCUiSdl.h"
#include "platform/MCUiSoftware.h"
#include "ui/MCRmlRecorder.h"
#include "ui/MCRmlSystem.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/EventListener.h>

// Port-only (Redux HD): RmlUi for the editor's windows on the systems without MFC: its documents and sheets are in
// res/editor, its colours ThemeColors.h's, its letters the system's own.

/// <summary>A window's text as RmlUi takes it, from the editor's own in Windows' code page.</summary>
std::string uiText(const CString& text);
/// <summary>The same for text in UTF-8 already.</summary>
std::string uiText(std::string_view text);

/// <summary>The sign of a line that says what is wrong, for a document; none for a plain one.</summary>
std::string signRml(FindingTone tone);

/// <summary>Picks the whole text of <paramref name="field"/>, when it's a field of one line.</summary>
void pickTextOf(Rml::Element& field);
/// <summary>The attribute of an element whose text is shown whole under the pointer while the element cuts it.</summary>
inline constexpr char SHOWN_WHOLE[] = "shown-whole";

/// <summary>
/// Gives <paramref name="field"/> the keys, the text of a field of one line picked, as Windows' boxes do. A field that was
/// off until now can have them too.
/// </summary>
void giveKeysTo(Rml::Element& field);

/// <summary>
/// An event of an element with an <c>act</c> attribute, or in one: taken once RmlUi is done with it, so what it leads to
/// may change the documents, or wait in a box.
/// </summary>
struct UiAct
{
    /// <summary>The element's <c>act</c> and <c>value</c>.</summary>
    std::string name;
    std::string value;
    Rml::EventId kind = Rml::EventId::Invalid;
    /// <summary>What a field has in it now, for a change of one.</summary>
    std::string typed;
    /// <summary>The mouse's button, for a press.</summary>
    int32_t button = LEFT_BUTTON;

    static constexpr int32_t LEFT_BUTTON = 0;
    static constexpr int32_t RIGHT_BUTTON = 1;
};

/// <summary>
/// Collects the events of documents. What the arrows go over in an open drop-down list isn't chosen yet: the choice comes
/// once the list has closed, and it's the one before when that was by Escape.
/// </summary>
class UiListener final : public Rml::EventListener
{
public:
    /// <summary>
    /// Listens to clicks, double clicks, presses, and fields changed and left by the keys, in <paramref name="document"/>.
    /// </summary>
    void listenTo(Rml::ElementDocument& document);
    void ProcessEvent(Rml::Event& event) override;
    /// <summary>The events since the last call.</summary>
    std::vector<UiAct> take();

private:
    std::vector<UiAct> _acts;
    /// <summary>The list that is or was open with another choice than it had.</summary>
    Rml::ObserverPtr<Rml::Element> _openList;
};

/// <summary>Whether <paramref name="element"/>, or what it's in, is something to press that is off now; null is not.</summary>
bool isOff(const Rml::Element* element);

class WindowUi
{
public:
    /// <summary>A picture of the documents by its name, as "icon:57600"; null for one there isn't.</summary>
    struct Picture
    {
        int32_t width = 0;
        int32_t height = 0;
        /// <summary>RGBA, the colours multiplied by the alpha.</summary>
        std::vector<uint8_t> pixels;
        /// <summary>Whether it's smoothed as it's sized, not shown pixel for pixel.</summary>
        bool isSmooth = false;
    };

    using PictureSource = std::function<std::optional<Picture>(std::string_view name)>;

    /// <summary>
    /// Starts RmlUi for <paramref name="window"/>, drawn by <paramref name="renderer"/>, both of which outlive it. One at
    /// a time: RmlUi's own state is the program's.
    /// </summary>
    static std::expected<std::unique_ptr<WindowUi>, std::string> make(SDL_Window& window, SDL_Renderer& renderer,
                                                                      PictureSource pictures);
    ~WindowUi();
    WindowUi(const WindowUi&) = delete;
    WindowUi& operator=(const WindowUi&) = delete;

    /// <summary>The window's size in pixels, and how many of them a point is.</summary>
    void setSize(int32_t width, int32_t height, float scale);
    float scale() const { return _scale; }
    void setDark(bool dark);
    bool isDark() const { return _isDark; }

    /// <summary>Loads the document <paramref name="file"/>; it's shown by the caller.</summary>
    std::expected<std::reference_wrapper<Rml::ElementDocument>, std::string> load(const std::string& file);
    /// <summary>The folder of the documents and their pictures.</summary>
    static std::filesystem::path folder();
    /// <summary>Has the documents ask for the picture <paramref name="name"/> again: it's another now.</summary>
    static void forgetPicture(const std::string& name);

    Rml::Context& context() { return *_context; }
    /// <summary>Whether what is typed goes to a text field.</summary>
    bool isTyping() const;
    /// <summary>Whether to one of several lines, where Enter starts another.</summary>
    bool isTypingLines() const;
    /// <summary>
    /// Has the field that has the keys take what <paramref name="type"/> gives RmlUi: a letter, or what is pasted. The
    /// documents are told of a change in every case; RmlUi tells of none where what came has nothing for the field, as a
    /// line's end alone, and only took what was selected in it.
    /// </summary>
    void typeInField(const std::function<void()>& type);
    /// <summary>Lays the documents out and moves what moves in them.</summary>
    void update();
    std::expected<void, std::string> draw();

private:
    WindowUi(SDL_Window& window, SDL_Renderer& renderer, PictureSource pictures);
    std::expected<void, std::string> start();
    std::expected<void, std::string> drawWithoutChip(const MCUiDraws& draws);
    /// <summary>Reads the font file <paramref name="file"/> as the sheets' <paramref name="family"/>.</summary>
    bool loadFace(const std::filesystem::path& file, Rml::Style::FontWeight weight, const char* family);

    SDL_Renderer& _renderer;
    PictureSource _pictures;
    MCRmlSystem _system;
    MCRmlFiles _files;
    MCRmlRecorder _recorder;
    /// <summary>Draws on the graphics chip; none where SDL draws without one, as in a script's window.</summary>
    std::unique_ptr<MCUiSdl> _painter;
    /// <summary>Draws in their place, and the window's copy of its picture.</summary>
    MCUiSoftware _software;
    MCSdlHandle<SDL_Texture> _softwarePicture;
    Rml::Context* _context = nullptr;
    /// <summary>The font files read, which RmlUi keeps using.</summary>
    std::vector<std::vector<Rml::byte>> _faces;
    int32_t _width = 1;
    int32_t _height = 1;
    float _scale = 1.0f;
    bool _isDark = false;
};
