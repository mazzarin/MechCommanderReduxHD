#pragma once

#include "window/EditorSettings.h"
#include "window/FileBoxes.h"
#include "window/FindPanel.h"
#include "window/LibraryPanel.h"
#include "window/MapPanel.h"
#include "window/MenuBar.h"
#include "window/PaneFrame.h"
#include "window/ProblemsPanel.h"
#include "window/ProblemsWatch.h"
#include "window/TacticalPanel.h"
#include "window/WindowBox.h"
#include "window/WindowDocument.h"
#include "window/WindowUi.h"

#include "EditorMessage.h"
#include "MapProblems.h"

// Port-only (Redux HD): the editor's window on the systems without MFC, as MainFrame, DreditorView and their panes are
// Windows': SDL's window and events, RmlUi's documents (res/editor) round the map, and the shared models and views.

class MainWindow final
    : private MapPanelOwner
    , private WindowDocumentOwner
    , private PieceTaker
    , private WindowBoxHost
{
public:
    struct Options
    {
        /// <summary>The window's size in points; the last time's when it isn't given.</summary>
        std::optional<EditorSettings::Size> size;
        /// <summary>The pixels a point is; the screen's own when it isn't given.</summary>
        std::optional<float> scale;
        /// <summary>Dark or light; the last time's or the system's when it isn't given.</summary>
        std::optional<bool> isDark;
        /// <summary>The file that keeps the window's settings; empty to keep none.</summary>
        std::filesystem::path settings;
        /// <summary>Never shown on the screen: for a script (WindowScript.h).</summary>
        bool isHidden = false;
        /// <summary>Makes the system's menu bar, if it has one.</summary>
        std::function<std::unique_ptr<MenuBar>(MenuBar::State state, MenuBar::Chosen chosen)> makeMenuBar;
        /// <summary>Shows a message's box, and gives its answer; the system's own when it isn't given.</summary>
        std::function<int(const EditorMessage&)> showMessage;
        /// <summary>Asks for a file to save; the system's own box when it isn't given.</summary>
        DistributionBox::AskFile askFile;
        /// <summary>Starts the game with these words of its command line; none starts when it isn't given.</summary>
        std::function<bool(const std::vector<std::string>& words)> startGame;
        /// <summary>Called each time the window has nothing more to do: a script's next step.</summary>
        std::function<void()> whenIdle;
    };

    /// <summary>Opens the window. SDL's video has been started.</summary>
    static std::expected<std::unique_ptr<MainWindow>, std::string> make(Options options);
    ~MainWindow() override;
    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    /// <summary>Runs the window until it's closed.</summary>
    /// <returns>Why it couldn't go on; nothing when it was closed.</returns>
    std::expected<void, std::string> run();
    /// <summary>
    /// The editor's start: a mission it closed on before it was saved, or else a new one or one there is. Without any it
    /// closes, as Windows' editor.
    /// </summary>
    void startUp();
    /// <summary>
    /// File > Open: the Open box, then the map chosen in it, one without a mission for a match when
    /// <paramref name="isMatch"/>. At the start it's asked again until one opens or the box is cancelled.
    /// </summary>
    /// <returns>Whether one opened.</returns>
    bool open(bool isMatch, bool isStart);
    /// <summary>Does a command of the menus, the toolbars or the keys.</summary>
    void doCommand(uint32_t command);
    /// <summary>Whether the window can do <paramref name="command"/>: the menus show no other.</summary>
    static bool hasCommand(uint32_t command);
    MenuItemState stateOf(uint32_t command);
    /// <summary>Asks to close the window, as its close button does.</summary>
    void close();

    // What a script looks at.

    /// <summary>Writes the window as it shows now to the PNG file <paramref name="file"/>.</summary>
    std::expected<void, std::string> writePicture(const std::filesystem::path& file);
    WindowDocument& mapDocument() { return _document; }
    WindowBoxHost& boxHost() { return *this; }
    MapPanel& mapPanel() { return *_map; }
    const TacticalPanel& tactical() const { return *_tactical; }
    LibraryPanel& library() { return *_library; }
    /// <summary>The element with the id <paramref name="id"/> in the box shown, else in the window; null for none.</summary>
    Rml::Element* find(const std::string& id);
    /// <summary>The first button shown with the text <paramref name="text"/>; null for none.</summary>
    Rml::Element* findButton(const std::string& text);
    const std::vector<MenuEntry>& menus() const { return _menus; }
    /// <summary>What the system's menu bar shows, a line an item; empty without one.</summary>
    std::string menuBarText() const { return _menuBar != nullptr ? _menuBar->text() : std::string(); }
    const std::string& statusText() const { return _status; }
    const std::string& title() const { return _title; }
    float scale() const { return _ui->scale(); }
    /// <summary>The pixels a unit of SDL's events is.</summary>
    float density() const { return SDL_GetWindowPixelDensity(_window.get()); }
    /// <summary>Ends the window and the boxes over it, and asks nothing.</summary>
    void stop() { _isClosed = true; }
    /// <summary>Has what the window does in its own time come <paramref name="milliseconds"/> sooner.</summary>
    void passTime(uint64_t milliseconds) { _timePassed += milliseconds; }

private:
    /// <summary>A scroll bar of the map.</summary>
    struct ScrollBar
    {
        bool isAcross = false;
        Rml::Element* track = nullptr;
        Rml::Element* thumb = nullptr;
    };

    explicit MainWindow(Options options);
    std::expected<void, std::string> start();
    std::expected<void, std::string> openWindow();
    std::expected<void, std::string> openDocuments();

    // The loop.

    void round();
    /// <summary>Does <paramref name="work"/>; what goes wrong in it is said, and the window goes on.</summary>
    static void attempt(const std::function<void()>& work);
    /// <summary>The time in milliseconds, by which the window does things on its own.</summary>
    uint64_t now() const { return SDL_GetTicks() + _timePassed; }
    /// <summary>Whether the map maker is in the middle of something: a box, a drag, a pick on the map.</summary>
    bool isBusy() const;
    /// <summary>Keeps a recovery copy now and then, if the mission changed since the last.</summary>
    void keepRecoveryCopy();
    /// <summary>Asks about the open map, or opens it again, when another program changed its files.</summary>
    void checkFiles();
    /// <summary>Whether what waits for a box or a pick on the map can go on: neither takes any more input.</summary>
    bool isWaitOver() const;
    /// <summary>Does what the events, the shortcuts and the menus since the last round ask.</summary>
    void takeEvents();
    int32_t waitTime() const;
    void take(const SDL_Event& event);
    void takeMotion();
    void takePress(const SDL_MouseButtonEvent& button);
    void takeRelease(const SDL_MouseButtonEvent& button);
    void takeWheel(const SDL_MouseWheelEvent& wheel);
    /// <summary>Two fingers on a trackpad moved apart or together: the map zooms where the pointer is.</summary>
    void takePinch(const SDL_PinchFingerEvent& pinch);
    /// <summary>Zooms with what is under the pointer staying there.</summary>
    /// <returns>Whether it did: not past the last step, nor in the middle of a drag.</returns>
    bool zoomAtPointer(bool zoomIn);
    /// <summary>Shows one pointer: the system's, or over the map the tool's, which is drawn into it.</summary>
    void showOnePointer();
    void takeKey(const SDL_KeyboardEvent& key);
    /// <summary>Gives <paramref name="key"/> to the drop-down list that has the keys, when it has a use for it.</summary>
    /// <returns>Whether it was given.</returns>
    bool takeListKey(const SDL_KeyboardEvent& key);
    /// <summary>Shows the editor's guide in the browser.</summary>
    void showGuide();
    /// <summary>Set Height of the bar: the box for the vertices selected.</summary>
    void setHeight();
    /// <summary>Mission > Objectives: the box of the side <paramref name="command"/> is about.</summary>
    void showObjectives(uint32_t command);
    void showEvents();
    /// <summary>The settings and orders of <paramref name="unit"/>.</summary>
    void showUnitSettings(MoverObject& unit);
    /// <summary>A box put another mission's part on the map: the map shows it, and is to be saved.</summary>
    void boxChangedMap();
    /// <summary>Whether <paramref name="command"/>, as Copy, is now the text field's that has the keys.</summary>
    bool isFieldCommand(uint32_t command) const;
    void takeBoxKey(const SDL_KeyboardEvent& key);
    void giveKey(const SDL_KeyboardEvent& key);
    void takeActs();
    void takeAct(const UiAct& act);
    void update();
    void draw();
    void fail(const std::string& what);
    /// <summary>Whether a box is shown, which then takes everything: none is while a value of its is picked on the map.</summary>
    bool isBoxShown() const { return !_boxes.empty() && !_isPicking; }

    // Maps to start with.

    /// <summary>
    /// Asks for the match maps' editor, the solo missions' or the campaigns', then for the map, until there is one or the
    /// first box is cancelled. <paramref name="isStart"/> has one there is offered too.
    /// </summary>
    /// <returns>Whether there is a map.</returns>
    bool chooseEditor(bool isStart);
    bool chooseMission(bool isMatch);
    /// <summary>The New Map box, and the map made.</summary>
    bool makeNew(bool isMatch);
    /// <summary>Opens the recent map at <paramref name="index"/> of the menu, which loses one that doesn't open.</summary>
    void openRecent(size_t index);

    // What the commands do.

    /// <summary>File > Write Distribution File: saves the map, asks for the file and writes it.</summary>
    void writeDistributionFile();
    /// <summary>The folder a distribution file is proposed in: the last one's.</summary>
    std::filesystem::path distributionFolder() const;
    /// <summary>File > Campaign: its box, then the mission to open from it, if any.</summary>
    /// <returns>Whether the map maker went from it to a mission, which is open.</returns>
    bool showCampaign();
    std::optional<std::filesystem::path> askFile(const SaveAsked& asked);
    /// <summary>Mission > Preview in Redux HD: saves the map and opens it in the game.</summary>
    void preview();
    /// <summary>Shows the Problems pane, which gets the keys.</summary>
    void showProblems();

    // The settings kept.

    /// <summary>Shows the panes as they were the last time.</summary>
    void restorePanes();
    /// <summary>Writes the settings when they aren't as they were.</summary>
    void keepSettings();

    // The window's parts.

    void measure();
    void layOut();
    void useTheme();
    void showMenus();
    void showToolbars();
    void updateToolbars();
    void updateTitle();
    void updateScrollBars();
    void updateStatus();
    void updateProblems();
    /// <summary>Does what <see cref="showStatus"/> does, with a text in UTF-8, as a file's name is.</summary>
    void showStatusUtf8(const std::string& text);
    void setIndicator(const char* id, const CString& text);
    void openPopup(const PopupMenu& popup, SDL_FPoint point);
    void closePopup();
    /// <summary>Shows what the button under the pointer is, or the text a field cuts, once the pointer rests there.</summary>
    void updateTip();
    /// <summary>Gives the box <paramref name="document"/> a tip of its own: the window's is under it.</summary>
    static void addTip(Rml::ElementDocument& document);
    /// <summary>To call before another document comes to the front, and as the pointer or a key does something.</summary>
    void hideTip();

    void togglePane(uint32_t command);
    /// <summary>Closes the pane <paramref name="id"/>, by the button in its corner.</summary>
    void closePane(std::string_view id);
    bool isOverMap() const;
    void dragScrollBar();
    int showSystemMessage(const EditorMessage& message);
    std::optional<WindowUi::Picture> picture(std::string_view name) const;
    Rml::Element& part(const char* id) const { return *_main->GetElementById(id); }

    // MapPanelOwner.
    MapDocument& document() override { return _document; }
    int32_t pickedPiece() override { return _pieces.pickedData(); }
    int32_t pieceOf(UINT command) override { return _pieces.dataOf(command); }
    void showPlace(const PlaceTexts& place) override;
    void showDelta(const CString& delta) override;
    void showViewOnTactical(const RECT& rect) override { _tactical->setView(rect); }
    void mapWasChanged() override { _tactical->refresh(); }
    void tellOfMap(const CString& message) override;
    void drawFindMarks(const POINT& viewOrigin, HDC dc, const SIZE& size, int32_t zoom) override;
    void addFindMarks(DrawnState& state) override;

    // WindowDocumentOwner.
    void showStatus(const CString& text) override;
    void mapGoes() override;
    void mapOpened(bool isMatch) override;
    void mapNamed(const std::filesystem::path& file) override;
    std::optional<CString> askPath() override;

    // WindowBoxHost.
    bool runBox(WindowBox& box) override;
    std::optional<MapPick> pickOnMap(int32_t mode) override;

    // PieceTaker.
    void takePiece(UINT command) override { _map->doCommand(command); }
    void takeBuilding(int32_t id, int32_t side) override;
    void takeUnit(int32_t id, int32_t sideAndVariant) override;
    CommandState stateOfPiece(UINT command) override { return _map->stateOfCommand(command); }

    Options _options;
    MCSdlHandle<SDL_Window> _window;
    MCSdlHandle<SDL_Renderer> _renderer;
    /// <summary>What a hidden window is drawn in.</summary>
    MCSdlHandle<SDL_Texture> _hiddenPicture;
    std::unique_ptr<WindowUi> _ui;
    UiListener _listener;
    Rml::ElementDocument* _main = nullptr;
    WindowDocument _document;
    std::unique_ptr<MapPanel> _map;
    std::unique_ptr<TacticalPanel> _tactical;
    MapFeaturesModel _pieces;
    std::unique_ptr<LibraryPanel> _library;
    std::unique_ptr<FindPanel> _find;
    std::unique_ptr<ProblemsPanel> _problems;
    std::unique_ptr<PaneFrame> _panes;
    std::unique_ptr<MenuBar> _menuBar;
    std::vector<MenuEntry> _menus;
    /// <summary>The boxes open, the last over the others, and their documents.</summary>
    struct OpenedBox
    {
        std::reference_wrapper<WindowBox> box;
        std::reference_wrapper<Rml::ElementDocument> document;
    };

    std::vector<OpenedBox> _boxes;

    std::array<ScrollBar, 2> _scrollBars;
    /// <summary>The scroll bar held, by its place, and where on it it's held, in pixels from the thumb's start.</summary>
    std::optional<size_t> _heldBar;
    float _heldAt = 0.0f;
    SDL_FPoint _pointer = {};
    bool _isPointerMoved = false;
    bool _isTacticalHeld = false;
    float _wheelZoom = 0.0f;
    /// <summary>How far a pinch has gone since its last step: 1 for not at all, 2 for twice as far apart.</summary>
    float _pinch = 1.0f;
    std::vector<uint32_t> _toolbarCommands;
    std::vector<uint32_t> _chosen;
    std::string _status;
    std::string _title;
    ProblemsWatch _problemsWatch;
    /// <summary>When the next recovery copy is kept, and the map's files are looked at next.</summary>
    uint64_t _recoveryAt = 0;
    uint64_t _filesAt = 0;
    uint64_t _timePassed = 0;
    EditorSettings _settings;
    /// <summary>The settings as the file has them.</summary>
    EditorSettings _settingsKept;
    /// <summary>The recent maps of the game's folder open, as the menu has them.</summary>
    std::vector<std::filesystem::path> _recentHere;
    /// <summary>The campaign the Campaign box had last, by its files' name.</summary>
    std::string _campaign;
    bool _isMatch = false;
    bool _isPopupOpen = false;
    bool _isPicking = false;
    /// <summary>The pick has come to its end, and the box that waits for it goes on.</summary>
    bool _isPickDone = false;
    bool _isClosing = false;
    bool _isClosed = false;
    /// <summary>The element the pointer rests on, by what's said of it, and since when.</summary>
    std::string _tip;
    uint64_t _tipAt = 0;
    std::optional<std::string> _failure;
};
