#pragma once

#include "../MCRedux/MCWinHttp.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

/// <summary>How far the work behind the installer's window is.</summary>
struct MCInstallerStep
{
    uint64_t Done = 0;
    /// <summary>0 until the download's size is known.</summary>
    uint64_t Total = 0;
    /// <summary>The setup is downloaded and opening: too late to cancel.</summary>
    bool Opening = false;
    /// <summary>It's over, however it went.</summary>
    bool Ended = false;
};

/// <summary>
/// The shared installer's window: the main menu's painting over the download, or over what went wrong, in the menus'
/// letters and colours (SPEC-menus.md's The look). One window from the first click until the setup's own opens. Its
/// words, bar and buttons are Windows' own controls drawn here, so the keys and a screen reader work them as they do any
/// other's.
/// </summary>
class MCInstallerWindow
{
public:
    MCInstallerWindow();
    ~MCInstallerWindow();
    MCInstallerWindow(const MCInstallerWindow&) = delete;
    MCInstallerWindow& operator=(const MCInstallerWindow&) = delete;

    /// <returns>False where Windows couldn't make it.</returns>
    bool Made() const { return _Window != nullptr; }

    /// <summary>
    /// Shows the download until <paramref name="step"/>, asked as it goes, says it has ended, or the player cancels it
    /// and <paramref name="cancel"/> answers that it wasn't too late to. It stays up while the setup opens.
    /// </summary>
    void ShowProgress(const std::function<MCInstallerStep()>& step, const std::function<bool()>& cancel);

    /// <summary>
    /// Shows what went wrong until the player presses TRY AGAIN, closes the window, or has GitHub's page opened by
    /// <paramref name="openPage"/> (which answers whether it did: if not, the window stays).
    /// </summary>
    /// <returns>Whether to try again.</returns>
    bool ShowFailure(const std::wstring& line, const std::function<bool()>& openPage);

private:
    struct MCGdiDeleter
    {
        using pointer = HGDIOBJ;
        void operator()(HGDIOBJ object) const { DeleteObject(object); }
    };

    using MCGdiObject = std::unique_ptr<void, MCGdiDeleter>;

    /// <summary>The letters, at the window's scale.</summary>
    struct MCLetters
    {
        MCGdiObject Heading;
        MCGdiObject Label;
        MCGdiObject Text;
        MCGdiObject SmallText;
        MCGdiObject Glyphs;
    };

    static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM first, LPARAM second);
    static LRESULT CALLBACK ButtonProcedure(HWND button, UINT message, WPARAM first, LPARAM second, UINT_PTR id,
                                            DWORD_PTR data);
    static LRESULT CALLBACK BarProcedure(HWND bar, UINT message, WPARAM first, LPARAM second, UINT_PTR id,
                                         DWORD_PTR data);

    LRESULT Handle(UINT message, WPARAM first, LPARAM second);
    void MakeParts();
    HWND Part(int id) const { return GetDlgItem(_Window, id); }
    HWND MakePart(const wchar_t* kind, const wchar_t* text, DWORD style, int id);

    /// <summary>Takes on the window's scale: its letters, its ground and its parts' places.</summary>
    void Rescale(UINT dpi);
    void LoadLetters();
    void ComposeGround();
    void PlaceParts();
    void Place(int id, RECT place) const;
    int Scale(int units) const { return MulDiv(units, static_cast<int>(_Dpi), USER_DEFAULT_SCREEN_DPI); }
    /// <summary>How much wider capitals of <paramref name="size"/> are spaced.</summary>
    int Spacing(int size) const;
    RECT Scaled(int left, int top, int width, int height) const;
    /// <summary>A button as wide as its word, its focus ring's room round it included.</summary>
    int ButtonWidth(int id) const;

    void Draw(const DRAWITEMSTRUCT& item);
    void DrawButton(HDC dc, RECT place, const DRAWITEMSTRUCT& item) const;
    void DrawCorner(HDC dc, const RECT& place, const DRAWITEMSTRUCT& item) const;
    void DrawWords(HDC dc, RECT place, const DRAWITEMSTRUCT& item) const;

    void Update();
    /// <summary>Shows the download's parts or the failure's, and hides the other's.</summary>
    void Switch(bool failed);
    /// <summary>The player's choice: one of the buttons, the corner or Esc.</summary>
    void Choose(int id);
    /// <summary>Runs the window until <see cref="_Over"/>.</summary>
    void Run();

    HWND _Window = nullptr;
    UINT _Dpi = USER_DEFAULT_SCREEN_DPI;
    std::array<HICON, 2> _Icons{};
    std::array<HANDLE, 2> _Fonts{};
    MCLetters _Letters;
    /// <summary>The painting over the foot, the size of the window.</summary>
    MCGdiObject _Ground;
    /// <summary>The button under the pointer, and the one the keys are on, or were when the window was last left.</summary>
    HWND _Hovered = nullptr;
    HWND _Focused = nullptr;

    std::function<MCInstallerStep()> _Step;
    std::function<bool()> _Cancel;
    std::function<bool()> _OpenPage;
    bool _Failed = false;
    bool _Over = false;
    bool _Again = false;
};
