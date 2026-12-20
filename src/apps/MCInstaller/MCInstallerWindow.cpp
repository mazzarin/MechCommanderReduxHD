// Built without the precompiled header, as MCSetupPlace.cpp is.
#include "MCInstallerWindow.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <initguid.h>
#include <objbase.h>
#include <oleacc.h>
#include <uxtheme.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <format>
#include <span>
#include <tuple>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "windowscodecs.lib")

/// <summary>The module this code is in, the program or the library: its resources are there (the linker's name).</summary>
extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace
{
    using Microsoft::WRL::ComPtr;

    constexpr const wchar_t* ClassName = L"MCInstallerWindow";
    constexpr const wchar_t* Title = L"MechCommander Redux HD";

    constexpr const wchar_t* Finding = L"FINDING THE LATEST VERSION";
    constexpr const wchar_t* Downloading = L"DOWNLOADING MECHCOMMANDER REDUX HD";
    constexpr const wchar_t* GettingReady = L"GETTING READY";
    constexpr const wchar_t* Opening = L"OPENING THE INSTALLER";

    /// <summary>The resources' numbers in MCInstaller.rc.</summary>
    constexpr int IconResource = 1;
    constexpr int PaintingResource = 2;
    constexpr int TextFontResource = 3;
    constexpr int CapitalsFontResource = 4;

    /// <summary>The window's parts. Esc presses Windows' own IDCANCEL, whichever is shown.</summary>
    constexpr int HeadingPart = 100;
    constexpr int AmountPart = 101;
    constexpr int BarPart = 102;
    constexpr int LinePart = 103;
    constexpr int CancelPart = IDCANCEL;
    constexpr int BrowserPart = 104;
    constexpr int AgainPart = 105;
    constexpr int MinimizePart = 106;
    constexpr int ClosePart = 107;

    constexpr std::array<int, 4> ProgressParts = {HeadingPart, AmountPart, BarPart, CancelPart};
    constexpr std::array<int, 3> FailureParts = {LinePart, BrowserPart, AgainPart};
    constexpr std::array<int, 2> CornerParts = {MinimizePart, ClosePart};

    /// <summary>The window, in units: pixels at Windows' 100% scale.</summary>
    constexpr int Width = 640;
    constexpr int Height = 400;
    /// <summary>The painting's height; a rule, then the foot, are under it.</summary>
    constexpr int PaintingHeight = 296;
    constexpr int Rule = 1;
    constexpr int FootTop = PaintingHeight + Rule;
    constexpr int FootHeight = Height - FootTop;
    constexpr int Margin = 24;
    constexpr int Gap = 12;
    constexpr int HeadingTop = 312;
    constexpr int HeadingHeight = 28;
    constexpr int AmountWidth = 150;
    constexpr int BarHeight = 6;
    constexpr int ButtonHeight = 34;
    /// <summary>The download's button: the failure's are in the middle of the foot.</summary>
    constexpr int CancelTop = 350;
    /// <summary>A button's word to its sides.</summary>
    constexpr int ButtonPadding = 18;
    /// <summary>The keys' ring and the space inside it, drawn round a button.</summary>
    constexpr int Ring = 2;
    constexpr int RingRoom = Ring * 2;
    /// <summary>The pixels of the frame Windows keeps, at the window's foot: without any it draws no shadow.</summary>
    constexpr int ShadowEdge = 1;
    constexpr int CornerWidth = 40;
    constexpr int CornerHeight = 32;

    constexpr int HeadingSize = 17;
    constexpr int LabelSize = 15;
    constexpr int TextSize = 16;
    constexpr int SmallTextSize = 14;
    constexpr int GlyphSize = 10;
    constexpr const wchar_t* TextFace = L"Saira SemiCondensed Medium";
    constexpr const wchar_t* CapitalsFace = L"Saira SemiCondensed SemiBold";
    /// <summary>Where a face of ours can't be loaded, and Windows' own signs for the corner.</summary>
    constexpr const wchar_t* OtherFace = L"Segoe UI";
    constexpr const wchar_t* GlyphFace = L"Segoe MDL2 Assets";
    constexpr const wchar_t* MinimizeGlyph = L"\xE921";
    constexpr const wchar_t* CloseGlyph = L"\xE8BB";
    /// <summary>Capitals are spaced this much of their size wider.</summary>
    constexpr int SpacingPart = 22;

    /// <summary>The menus' colours (src/res/ui/tokens.rcss), by their names there.</summary>
    constexpr COLORREF Well = RGB(0x04, 0x04, 0x04);
    constexpr COLORREF Night = RGB(0x0b, 0x11, 0x16);
    constexpr COLORREF HoverColor = RGB(0x12, 0x22, 0x2e);
    constexpr COLORREF Edge = RGB(0x1e, 0x2a, 0x34);
    constexpr COLORREF RuleColor = RGB(0x2a, 0x37, 0x42);
    constexpr COLORREF Command = RGB(0x0c, 0x34, 0x6c);
    constexpr COLORREF CommandHover = RGB(0x17, 0x4a, 0x8c);
    constexpr COLORREF CommandPressed = RGB(0x08, 0x2a, 0x58);
    constexpr COLORREF White = RGB(0xfc, 0xfc, 0xfc);
    constexpr COLORREF Frame = RGB(0xdc, 0xe4, 0xe4);
    constexpr COLORREF Cyan = RGB(0x7c, 0xd4, 0xec);
    constexpr COLORREF Cream = RGB(0xfc, 0xfc, 0xb8);
    /// <summary>The close corner under the pointer: Windows' own red.</summary>
    constexpr COLORREF CloseHover = RGB(0xc4, 0x2b, 0x1c);

    /// <summary>The corner's plate over the painting: this many parts in 256 of what's under it shows.</summary>
    constexpr uint32_t PlateClear = 128;
    constexpr int BitsPerPixel = 32;
    constexpr int BytesPerPixel = 4;

    constexpr UINT_PTR StepTimer = 1;
    constexpr UINT StepMilliseconds = 100;
    constexpr WPARAM BarSteps = 1000;
    constexpr double BytesPerMegabyte = 1024.0 * 1024.0;
    /// <summary>The taskbar's button flashes this many times for a failure nobody is looking at.</summary>
    constexpr UINT Flashes = 3;

    HINSTANCE Module()
    {
        return reinterpret_cast<HINSTANCE>(&__ImageBase);
    }

    struct MCBytes
    {
        void* Data = nullptr;
        DWORD Size = 0;
    };

    /// <summary>The data of one of MCInstaller.rc's RCDATA, or none. It stays as long as the module does.</summary>
    MCBytes Resource(int number)
    {
        const HRSRC found = FindResourceW(Module(), MAKEINTRESOURCEW(number), RT_RCDATA);
        const HGLOBAL loaded = found == nullptr ? nullptr : LoadResource(Module(), found);
        return loaded == nullptr ? MCBytes{}
                                 : MCBytes{.Data = LockResource(loaded), .Size = SizeofResource(Module(), found)};
    }

    HANDLE LoadFace(int number)
    {
        const MCBytes face = Resource(number);
        DWORD count = 0;
        return face.Data == nullptr ? nullptr : AddFontMemResourceEx(face.Data, face.Size, nullptr, &count);
    }

    HFONT MakeFont(const wchar_t* face, int weight, int pixels)
    {
        return CreateFontW(-pixels, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    }

    /// <summary>The window's scale. Windows 10's first releases have only the screen's.</summary>
    UINT DpiOf(HWND window)
    {
        using MCGetDpi = UINT(WINAPI*)(HWND);
        const HMODULE user = GetModuleHandleW(L"user32.dll");
        const auto getDpi =
            user == nullptr ? nullptr : reinterpret_cast<MCGetDpi>(GetProcAddress(user, "GetDpiForWindow"));

        if (getDpi != nullptr)
        {
            if (const UINT dpi = getDpi(window); dpi != 0)
            {
                return dpi;
            }
        }

        const HDC screen = GetDC(nullptr);
        const int dpi = GetDeviceCaps(screen, LOGPIXELSX);
        ReleaseDC(nullptr, screen);
        return dpi <= 0 ? USER_DEFAULT_SCREEN_DPI : static_cast<UINT>(dpi);
    }

    /// <summary>The painting at <paramref name="width"/> by <paramref name="height"/>, drawn into the top of
    /// <paramref name="pixels"/>.</summary>
    /// <returns>False where it can't be: the ground stays plain.</returns>
    bool DrawPainting(uint32_t* pixels, int width, int height)
    {
        const MCBytes painting = Resource(PaintingResource);
        const UINT stride = static_cast<UINT>(width) * BytesPerPixel;
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> picture;
        ComPtr<IWICBitmapScaler> scaled;
        ComPtr<IWICFormatConverter> converted;
        return painting.Data != nullptr &&
               SUCCEEDED(
                   CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
               SUCCEEDED(factory->CreateStream(&stream)) &&
               SUCCEEDED(stream->InitializeFromMemory(static_cast<BYTE*>(painting.Data), painting.Size)) &&
               SUCCEEDED(
                   factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
               SUCCEEDED(decoder->GetFrame(0, &picture)) && SUCCEEDED(factory->CreateBitmapScaler(&scaled)) &&
               SUCCEEDED(scaled->Initialize(picture.Get(), static_cast<UINT>(width), static_cast<UINT>(height),
                                            WICBitmapInterpolationModeFant)) &&
               SUCCEEDED(factory->CreateFormatConverter(&converted)) &&
               SUCCEEDED(converted->Initialize(scaled.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                               nullptr, 0.0, WICBitmapPaletteTypeCustom)) &&
               SUCCEEDED(converted->CopyPixels(nullptr, stride, stride * static_cast<UINT>(height),
                                               reinterpret_cast<BYTE*>(pixels)));
    }

    /// <summary>A colour as a 32-bit picture holds it, opaque.</summary>
    constexpr uint32_t Pixel(COLORREF color)
    {
        return 0xff000000u | (static_cast<uint32_t>(GetRValue(color)) << 16) |
               (static_cast<uint32_t>(GetGValue(color)) << 8) | static_cast<uint32_t>(GetBValue(color));
    }

    /// <summary><paramref name="pixel"/> under the corner's dark plate.</summary>
    constexpr uint32_t UnderPlate(uint32_t pixel)
    {
        const auto part = [pixel](int shift) { return (((pixel >> shift) & 0xffu) * PlateClear / 256) << shift; };
        return 0xff000000u | part(16) | part(8) | part(0);
    }

    void Fill(HDC dc, const RECT& place, COLORREF color)
    {
        // The stock brush that takes the DC's colour: nothing to delete.
        SetDCBrushColor(dc, color);
        FillRect(dc, &place, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    RECT Inside(RECT place, int by)
    {
        InflateRect(&place, -by, -by);
        return place;
    }

    std::wstring TextOf(HWND part)
    {
        std::wstring text(static_cast<size_t>(GetWindowTextLengthW(part)) + 1, L'\0');
        text.resize(static_cast<size_t>(GetWindowTextW(part, text.data(), static_cast<int>(text.size()))));
        return text;
    }

    /// <summary>Puts <paramref name="text"/> on a part, if it says anything else: each time draws it again.</summary>
    void Say(HWND part, const std::wstring& text)
    {
        if (TextOf(part) != text)
        {
            SetWindowTextW(part, text.c_str());
            InvalidateRect(part, nullptr, FALSE);
        }
    }

    /// <summary>
    /// Shows or hides a window or a part. Not by ShowWindow, whose first call does as the shortcut or program that
    /// started this asked.
    /// </summary>
    void Show(HWND window, bool shown)
    {
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                         (shown ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    }

    /// <summary>
    /// What a screen reader says of a part after its name, or no longer anything: Windows keeps it apart from the part,
    /// so it's taken back before the part goes.
    /// </summary>
    void Describe(HWND part, const std::wstring& text)
    {
        ComPtr<IAccPropServices> services;

        // Without it the part has its name alone.
        if (part == nullptr ||
            FAILED(CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&services))))
        {
            return;
        }

        if (text.empty())
        {
            services->ClearHwndProps(part, OBJID_CLIENT, CHILDID_SELF, &PROPID_ACC_DESCRIPTION, 1);
        }
        else
        {
            services->SetHwndPropStr(part, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_DESCRIPTION, text.c_str());
        }
    }

    /// <summary>The part of a screen a window may take: all but the taskbar.</summary>
    RECT WorkArea(HMONITOR monitor)
    {
        MONITORINFO screen{};
        screen.cbSize = sizeof(screen);
        GetMonitorInfoW(monitor, &screen);
        return screen.rcWork;
    }

    /// <summary>How wide text is, without the space after its last letter.</summary>
    int WidthOf(HDC dc, const std::wstring& text, HGDIOBJ font, int spacing)
    {
        const HGDIOBJ before = SelectObject(dc, font);
        SetTextCharacterExtra(dc, spacing);
        SIZE size{};
        GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
        SetTextCharacterExtra(dc, 0);
        SelectObject(dc, before);
        return size.cx - spacing;
    }

    /// <summary>Draws text with a font, then puts the DC back as it was.</summary>
    void Write(HDC dc, RECT place, const std::wstring& text, HGDIOBJ font, int spacing, COLORREF color, UINT format)
    {
        if ((format & DT_CENTER) != 0)
        {
            // DrawText's own middle leaves the spacing out, so the word would sit to the right.
            format &= ~static_cast<UINT>(DT_CENTER);
            place.left += (place.right - place.left - WidthOf(dc, text, font, spacing)) / 2;
        }

        const HGDIOBJ before = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        SetTextCharacterExtra(dc, spacing);
        DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &place, format | DT_NOPREFIX);
        SetTextCharacterExtra(dc, 0);
        SelectObject(dc, before);
    }
}

MCInstallerWindow::MCInstallerWindow()
{
    const INITCOMMONCONTROLSEX controls{.dwSize = sizeof(INITCOMMONCONTROLSEX), .dwICC = ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);
    BufferedPaintInit();
    WNDCLASSEXW kind{};
    kind.cbSize = sizeof(kind);
    kind.lpfnWndProc = &MCInstallerWindow::Procedure;
    kind.hInstance = Module();
    kind.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    kind.lpszClassName = ClassName;
    LoadIconMetric(Module(), MAKEINTRESOURCEW(IconResource), LIM_LARGE, &_Icons[0]);
    LoadIconMetric(Module(), MAKEINTRESOURCEW(IconResource), LIM_SMALL, &_Icons[1]);
    kind.hIcon = _Icons[0];
    kind.hIconSm = _Icons[1];
    RegisterClassExW(&kind);

    _Fonts = {LoadFace(TextFontResource), LoadFace(CapitalsFontResource)};
    // Windows' frame, for its shadow, its place on the taskbar and its menu, with the whole of it ours to draw
    // (WM_NCCALCSIZE).
    _Window = CreateWindowExW(WS_EX_APPWINDOW, ClassName, Title,
                              WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN, 0, 0, Width,
                              Height, nullptr, nullptr, Module(), this);

    if (_Window == nullptr)
    {
        return;
    }

    const MARGINS shadow{.cxLeftWidth = 0, .cxRightWidth = 0, .cyTopHeight = 0, .cyBottomHeight = ShadowEdge};
    DwmExtendFrameIntoClientArea(_Window, &shadow);

    if (!MakeParts())
    {
        DestroyWindow(_Window);
        _Window = nullptr;
        return;
    }

    const RECT area = WorkArea(MonitorFromWindow(_Window, MONITOR_DEFAULTTOPRIMARY));
    Rescale(DpiOf(_Window), area);
    SetWindowPos(_Window, nullptr, (area.left + area.right - Scale(Width)) / 2,
                 (area.top + area.bottom - Scale(Height)) / 2, Scale(Width), Scale(Height),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    // The keys' ring shows once the keys are used, as in any of Windows' dialogs.
    SendMessageW(_Window, WM_CHANGEUISTATE, MAKEWPARAM(UIS_INITIALIZE, 0), 0);
}

MCInstallerWindow::~MCInstallerWindow()
{
    if (_Window != nullptr)
    {
        Describe(Part(AgainPart), {});
        DestroyWindow(_Window);
    }

    UnregisterClassW(ClassName, Module());

    for (const HICON icon : _Icons)
    {
        if (icon != nullptr)
        {
            DestroyIcon(icon);
        }
    }

    BufferedPaintUnInit();
    _Letters = {};

    for (const HANDLE font : _Fonts)
    {
        if (font != nullptr)
        {
            RemoveFontMemResourceEx(font);
        }
    }
}

void MCInstallerWindow::ShowProgress(const std::function<MCInstallerStep()>& step, const std::function<bool()>& cancel,
                                     const std::function<bool()>& open, std::chrono::steady_clock::duration least)
{
    _Step = step;
    _Cancel = cancel;
    _Open = open;
    _Least = least;
    _Opening = false;
    Say(Part(HeadingPart), Finding);
    Say(Part(AmountPart), {});
    SendMessageW(Part(BarPart), PBM_SETPOS, 0, 0);
    Switch(false);

    if (SetTimer(_Window, StepTimer, StepMilliseconds, nullptr) != 0)
    {
        Run();
        KillTimer(_Window, StepTimer);
    }
    else
    {
        // Nothing would tell it the download has ended: that goes on without it, as where it can't be made.
        Show(_Window, false);
    }

    _Step = nullptr;
    _Cancel = nullptr;
    _Open = nullptr;
}

bool MCInstallerWindow::ShowFailure(const std::wstring& line, const std::function<bool()>& openPage)
{
    _OpenPage = openPage;
    Say(Part(LinePart), line);
    // The keys go to the button, so a screen reader says the line with it.
    Describe(Part(AgainPart), line);
    Switch(true);

    if (GetForegroundWindow() != _Window)
    {
        FLASHWINFO flash{.cbSize = sizeof(FLASHWINFO),
                         .hwnd = _Window,
                         .dwFlags = FLASHW_ALL | FLASHW_TIMERNOFG,
                         .uCount = Flashes,
                         .dwTimeout = 0};
        FlashWindowEx(&flash);
    }

    Run();
    return _Again;
}

void MCInstallerWindow::Switch(bool failed)
{
    _Failed = failed;
    _Over = false;
    _Again = false;
    _Focused = Part(failed ? AgainPart : CancelPart);
    _Hovered = nullptr;
    // A double click's second can land on the button that was there before, only where the window showed one.
    _Switched = IsWindowVisible(_Window) ? GetTickCount64() : 0;
    const auto show = [this, failed](bool failure)
    {
        for (const int id : failure ? std::span<const int>(FailureParts) : std::span<const int>(ProgressParts))
        {
            Show(Part(id), failure == failed);
        }
    };

    // The new ones first, so the keys are never left on a button that has gone.
    show(failed);

    if (!IsWindowVisible(_Window))
    {
        Show(_Window, true);
        SetForegroundWindow(_Window);

        // Its first showing only: a failure bringing it back (hidden as its timer was refused) doesn't start again.
        if (_ShownAt == std::chrono::steady_clock::time_point{})
        {
            _ShownAt = std::chrono::steady_clock::now();
        }
    }

    // Behind other programs' windows too, where it's still this thread's active one: left there, the keys would be on a
    // button that has gone once the window is in front again, and Enter would press it.
    if (GetActiveWindow() == _Window)
    {
        SetFocus(_Focused);
    }

    show(!failed);
}

void MCInstallerWindow::Run()
{
    MSG message{};

    while (!_Over)
    {
        const BOOL got = GetMessageW(&message, nullptr, 0, 0);

        if (got <= 0)
        {
            // The program is asked to end: as if the window were closed, and whoever runs it hears of it too.
            Choose(CancelPart);

            if (got == 0)
            {
                PostQuitMessage(static_cast<int>(message.wParam));
            }

            break;
        }

        // Enter held down presses once: the next button to have the keys would be pressed too.
        const bool held =
            message.message == WM_KEYDOWN && message.wParam == VK_RETURN && (HIWORD(message.lParam) & KF_REPEAT) != 0;

        if (!held && !IsDialogMessageW(_Window, &message))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
}

void MCInstallerWindow::Choose(int id)
{
    switch (id)
    {
        case MinimizePart:
        {
            // The keys stay on the button they were on.
            SetFocus(_Focused);
            ShowWindow(_Window, SW_MINIMIZE);
            break;
        }
        case AgainPart:
        {
            _Again = true;
            _Over = true;
            break;
        }
        case BrowserPart:
            // The window stays for a browser that didn't open: there's still the other button.
            _Over = _Over || (_OpenPage && _OpenPage());
            break;
        case CancelPart:
        case ClosePart:
        {
            // While the setup starts there's nothing to cancel: the window closes once it has.
            if (_Failed || (_Cancel && _Cancel()))
            {
                _Over = true;
                Show(_Window, false);
            }

            break;
        }
        default:
            break;
    }

    if (_Over)
    {
        // Run waits for a message, which one sent by another program (Task Manager's End task) isn't.
        PostMessageW(_Window, WM_NULL, 0, 0);
    }
}

void MCInstallerWindow::Update()
{
    if (_Failed || _Over || !_Step)
    {
        return;
    }

    const MCInstallerStep step = _Step();
    _Over = step.Ended;

    // Opened here, where CANCEL is pressed, so a CANCEL still shown always cancels.
    if (!_Opening && step.Ready && _Open && std::chrono::steady_clock::now() - _ShownAt >= _Least)
    {
        _Opening = _Open();
    }

    // Gone at once, whatever the step says of the download.
    const bool opening = step.Opening || _Opening;

    if (opening && IsWindowVisible(Part(CancelPart)))
    {
        Show(Part(CancelPart), false);
    }

    if (step.Total == 0)
    {
        return;
    }

    const uint64_t done = std::min(step.Done, step.Total);
    Say(Part(HeadingPart), opening ? Opening : step.Ready ? GettingReady : Downloading);
    Say(Part(AmountPart), std::format(L"{:.1f} of {:.1f} MB", static_cast<double>(done) / BytesPerMegabyte,
                                      static_cast<double>(step.Total) / BytesPerMegabyte));
    SendMessageW(Part(BarPart), PBM_SETPOS, static_cast<WPARAM>(done * BarSteps / step.Total), 0);
    InvalidateRect(Part(BarPart), nullptr, FALSE);
}

HWND MCInstallerWindow::MakePart(const wchar_t* kind, const wchar_t* text, DWORD style, int id)
{
    return CreateWindowExW(0, kind, text, WS_CHILD | style, 0, 0, 0, 0, _Window,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), Module(), nullptr);
}

void MCInstallerWindow::MakeWords(const wchar_t* text, int id)
{
    // Windows' own text, not an owner-drawn one, which a screen reader would be told is a picture.
    SetWindowSubclass(MakePart(WC_STATICW, text, SS_LEFT | SS_NOPREFIX, id), &MCInstallerWindow::PaintedProcedure, 0,
                      reinterpret_cast<DWORD_PTR>(this));
}

bool MCInstallerWindow::MakeParts()
{
    // In the order Tab goes through them.
    MakeWords(Finding, HeadingPart);
    MakeWords(L"", AmountPart);
    const HWND bar = MakePart(PROGRESS_CLASSW, L"", PBS_SMOOTH, BarPart);
    // Windows' look moves and shines by itself: without it, it's drawn only when asked (PaintedProcedure).
    SetWindowTheme(bar, L"", L"");
    SendMessageW(bar, PBM_SETRANGE32, 0, static_cast<LPARAM>(BarSteps));
    SetWindowSubclass(bar, &MCInstallerWindow::PaintedProcedure, 0, reinterpret_cast<DWORD_PTR>(this));
    MakeWords(L"", LinePart);

    // Two groups, as the arrows go round one: the choices, and the corner's, which never have the keys.
    for (const auto& [id, word, style] :
         {std::tuple{CancelPart, L"CANCEL", WS_TABSTOP | WS_GROUP},
          std::tuple{BrowserPart, L"DOWNLOAD IN BROWSER", WS_TABSTOP}, std::tuple{AgainPart, L"TRY AGAIN", WS_TABSTOP},
          std::tuple{MinimizePart, L"Minimize", WS_VISIBLE | WS_GROUP}, std::tuple{ClosePart, L"Close", WS_VISIBLE}})
    {
        SetWindowSubclass(MakePart(WC_BUTTONW, word, BS_OWNERDRAW | static_cast<DWORD>(style), id),
                          &MCInstallerWindow::ButtonProcedure, 0, reinterpret_cast<DWORD_PTR>(this));
    }

    const auto made = [this](int id) { return Part(id) != nullptr; };
    return std::ranges::all_of(ProgressParts, made) && std::ranges::all_of(FailureParts, made) &&
           std::ranges::all_of(CornerParts, made);
}

void MCInstallerWindow::Rescale(UINT dpi, const RECT& area)
{
    // Smaller than Windows' scale asks where the window would be larger than the screen, its buttons out of reach.
    const LONG most = std::min((area.right - area.left) * USER_DEFAULT_SCREEN_DPI / Width,
                               (area.bottom - area.top) * USER_DEFAULT_SCREEN_DPI / Height);
    _Dpi = std::min(dpi, static_cast<UINT>(std::max<LONG>(most, USER_DEFAULT_SCREEN_DPI)));
    LoadLetters();
    ComposeGround();
    PlaceParts();
    InvalidateRect(_Window, nullptr, FALSE);
}

void MCInstallerWindow::LoadLetters()
{
    const wchar_t* const text = _Fonts[0] == nullptr ? OtherFace : TextFace;
    const wchar_t* const capitals = _Fonts[1] == nullptr ? OtherFace : CapitalsFace;
    _Letters.Heading.reset(MakeFont(capitals, FW_SEMIBOLD, Scale(HeadingSize)));
    _Letters.Label.reset(MakeFont(capitals, FW_SEMIBOLD, Scale(LabelSize)));
    _Letters.Text.reset(MakeFont(text, FW_MEDIUM, Scale(TextSize)));
    _Letters.SmallText.reset(MakeFont(text, FW_MEDIUM, Scale(SmallTextSize)));
    _Letters.Glyphs.reset(MakeFont(GlyphFace, FW_NORMAL, Scale(GlyphSize)));
}

void MCInstallerWindow::ComposeGround()
{
    const int width = Scale(Width);
    const int height = Scale(Height);
    const int painted = Scale(PaintingHeight);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    // Negative: the first row is the top one.
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = BitsPerPixel;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    _Ground.reset(CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0));

    if (!_Ground)
    {
        return;
    }

    auto* const pixels = static_cast<uint32_t*>(bits);
    const auto row = [pixels, width](int y) { return pixels + static_cast<ptrdiff_t>(y) * width; };

    if (!DrawPainting(pixels, width, painted))
    {
        std::fill(pixels, row(painted), Pixel(Night));
    }

    for (int y = 0; y < Scale(CornerHeight); ++y)
    {
        std::transform(row(y) + width - Scale(CornerWidth) * 2, row(y) + width, row(y) + width - Scale(CornerWidth) * 2,
                       UnderPlate);
    }

    std::fill(row(painted), row(Scale(FootTop)), Pixel(RuleColor));
    std::fill(row(Scale(FootTop)), row(height), Pixel(Well));
}

int MCInstallerWindow::Spacing(int size) const
{
    return MulDiv(Scale(size), 1, SpacingPart);
}

RECT MCInstallerWindow::Scaled(int left, int top, int width, int height) const
{
    return {Scale(left), Scale(top), Scale(left + width), Scale(top + height)};
}

void MCInstallerWindow::Place(int id, RECT place) const
{
    SetWindowPos(Part(id), nullptr, place.left, place.top, place.right - place.left, place.bottom - place.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

int MCInstallerWindow::ButtonWidth(int id) const
{
    const HDC dc = GetDC(_Window);
    const int word = WidthOf(dc, TextOf(Part(id)), _Letters.Label.get(), Spacing(LabelSize));
    ReleaseDC(_Window, dc);
    return word + (Scale(ButtonPadding) + Scale(RingRoom)) * 2;
}

void MCInstallerWindow::PlaceParts()
{
    const int ring = Scale(RingRoom);
    const int right = Scale(Width - Margin);
    Place(HeadingPart, Scaled(Margin, HeadingTop, Width - Margin * 2 - AmountWidth, HeadingHeight));
    Place(AmountPart, Scaled(Width - Margin - AmountWidth, HeadingTop, AmountWidth, HeadingHeight));

    const int tall = Scale(ButtonHeight);
    const int cancelTop = Scale(CancelTop);
    const int cancelLeft = right + ring - ButtonWidth(CancelPart);
    Place(CancelPart, {cancelLeft, cancelTop - ring, right + ring, cancelTop + tall + ring});
    const int barTop = cancelTop + (tall - Scale(BarHeight)) / 2;
    Place(BarPart, {Scale(Margin), barTop, cancelLeft + ring - Scale(Gap), barTop + Scale(BarHeight)});

    const int choiceTop = Scale(FootTop) + (Scale(Height) - Scale(FootTop) - tall) / 2;
    const int againLeft = right + ring - ButtonWidth(AgainPart);
    Place(AgainPart, {againLeft, choiceTop - ring, right + ring, choiceTop + tall + ring});
    const int browserRight = againLeft + ring * 2 - Scale(Gap);
    const int browserLeft = browserRight - ButtonWidth(BrowserPart);
    Place(BrowserPart, {browserLeft, choiceTop - ring, browserRight, choiceTop + tall + ring});
    // Clear of the window's last row, which Windows draws its shadow's edge through under anything but the ground.
    Place(LinePart,
          {Scale(Margin), Scale(FootTop) + ShadowEdge, browserLeft + ring - Scale(Margin), Scale(Height) - ShadowEdge});

    Place(MinimizePart, Scaled(Width - CornerWidth * 2, 0, CornerWidth, CornerHeight));
    Place(ClosePart, Scaled(Width - CornerWidth, 0, CornerWidth, CornerHeight));
}

void MCInstallerWindow::Draw(HWND part, HDC target, const RECT& place, UINT state) const
{
    // Drawn whole, then shown: the amount changes ten times a second.
    HDC dc = nullptr;
    const HPAINTBUFFER buffer = BeginBufferedPaint(target, &place, BPBF_COMPATIBLEBITMAP, nullptr, &dc);

    if (buffer == nullptr)
    {
        dc = target;
    }

    Fill(dc, place, Well);

    switch (GetDlgCtrlID(part))
    {
        case HeadingPart:
        case AmountPart:
        case LinePart:
            DrawWords(dc, place, part);
            break;
        case BarPart:
            DrawBar(dc, place, part);
            break;
        case MinimizePart:
        case ClosePart:
            DrawCorner(dc, place, part);
            break;
        default:
            DrawButton(dc, place, part, state);
            break;
    }

    if (buffer != nullptr)
    {
        EndBufferedPaint(buffer, TRUE);
    }
}

void MCInstallerWindow::DrawBar(HDC dc, const RECT& place, HWND part) const
{
    RECT done = place;
    done.right =
        MulDiv(place.right, static_cast<int>(SendMessageW(part, PBM_GETPOS, 0, 0)), static_cast<int>(BarSteps));
    Fill(dc, place, Edge);
    Fill(dc, done, Cyan);
}

void MCInstallerWindow::DrawWords(HDC dc, RECT place, HWND part) const
{
    const std::wstring text = TextOf(part);
    const int id = GetDlgCtrlID(part);

    if (id == HeadingPart)
    {
        Write(dc, place, text, _Letters.Heading.get(), Spacing(HeadingSize), White,
              DT_SINGLELINE | DT_LEFT | DT_VCENTER);
        return;
    }

    if (id == AmountPart)
    {
        Write(dc, place, text, _Letters.Label.get(), 0, Cream, DT_SINGLELINE | DT_RIGHT | DT_VCENTER);
        return;
    }

    // The line, in the middle of the foot; smaller where Windows' own words make it too long for that.
    constexpr UINT Format = DT_WORDBREAK | DT_LEFT;
    const HGDIOBJ before = SelectObject(dc, _Letters.Text.get());
    const auto needs = [dc, &text](LONG width)
    {
        RECT needed{0, 0, width, 0};
        DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &needed, Format | DT_CALCRECT | DT_NOPREFIX);
        return needed;
    };

    const LONG width = place.right - place.left;
    HGDIOBJ font = _Letters.Text.get();
    LONG tall = needs(width).bottom;

    if (tall > place.bottom - place.top)
    {
        font = _Letters.SmallText.get();
        SelectObject(dc, font);
        tall = needs(width).bottom;
    }

    // The narrowest that takes no more lines: a sentence that wraps does it near its middle, not at its last word.
    LONG narrowest = 0;
    LONG enough = width;

    while (enough - narrowest > 1)
    {
        const LONG middle = (narrowest + enough) / 2;
        const RECT needed = needs(middle);

        // Too narrow too where a word is too long for the width: it goes past it, on a line of its own.
        if (needed.bottom > tall || needed.right > middle)
        {
            narrowest = middle;
        }
        else
        {
            enough = middle;
        }
    }

    SelectObject(dc, before);
    place.right = place.left + enough;
    place.top += std::max(0L, (place.bottom - place.top - tall) / 2);
    Write(dc, place, text, font, 0, Frame, Format | DT_END_ELLIPSIS);
}

void MCInstallerWindow::DrawButton(HDC dc, RECT place, HWND part, UINT state) const
{
    const bool pressed = (state & ODS_SELECTED) != 0;
    const bool hovered = part == _Hovered;

    if ((state & ODS_FOCUS) != 0 && (state & ODS_NOFOCUSRECT) == 0)
    {
        Fill(dc, place, Cyan);
        Fill(dc, Inside(place, Scale(Ring)), Well);
    }

    place = Inside(place, Scale(RingRoom));

    if (GetDlgCtrlID(part) == AgainPart)
    {
        Fill(dc, place, pressed ? CommandPressed : hovered ? CommandHover : Command);
    }
    else
    {
        Fill(dc, place, Frame);
        Fill(dc, Inside(place, std::max(1, Scale(Rule))), pressed ? Edge : hovered ? HoverColor : Well);
    }

    Write(dc, place, TextOf(part), _Letters.Label.get(), Spacing(LabelSize), White,
          DT_SINGLELINE | DT_CENTER | DT_VCENTER);
}

void MCInstallerWindow::DrawCorner(HDC dc, const RECT& place, HWND part) const
{
    const bool close = GetDlgCtrlID(part) == ClosePart;

    if (part == _Hovered)
    {
        Fill(dc, place, close ? CloseHover : RuleColor);
    }
    else if (_Ground)
    {
        POINT corner{};
        MapWindowPoints(part, _Window, &corner, 1);
        const HDC ground = CreateCompatibleDC(dc);
        const HGDIOBJ before = SelectObject(ground, _Ground.get());
        BitBlt(dc, 0, 0, place.right, place.bottom, ground, corner.x, corner.y, SRCCOPY);
        SelectObject(ground, before);
        DeleteDC(ground);
    }

    Write(dc, place, close ? CloseGlyph : MinimizeGlyph, _Letters.Glyphs.get(), 0, White,
          DT_SINGLELINE | DT_CENTER | DT_VCENTER);
}

LRESULT CALLBACK MCInstallerWindow::PaintedProcedure(HWND part, UINT message, WPARAM first, LPARAM second,
                                                     UINT_PTR /*id*/, DWORD_PTR data)
{
    switch (message)
    {
        case WM_ERASEBKGND:
            return TRUE;
        case WM_NCCALCSIZE:
        case WM_NCPAINT:
            // No edge: the bar's own has one.
            return 0;
        case WM_SETTEXT:
        {
            // Past the text's own answer, which may draw it Windows' way at once.
            const LRESULT set = DefWindowProcW(part, message, first, second);
            InvalidateRect(part, nullptr, FALSE);
            return set;
        }
        case WM_PAINT:
        {
            PAINTSTRUCT paint{};
            const HDC dc = BeginPaint(part, &paint);
            RECT place{};
            GetClientRect(part, &place);
            reinterpret_cast<const MCInstallerWindow*>(data)->Draw(part, dc, place, 0);
            EndPaint(part, &paint);
            return 0;
        }
        default:
            return DefSubclassProc(part, message, first, second);
    }
}

LRESULT CALLBACK MCInstallerWindow::ButtonProcedure(HWND button, UINT message, WPARAM first, LPARAM second,
                                                    UINT_PTR /*id*/, DWORD_PTR data)
{
    MCInstallerWindow& window = *reinterpret_cast<MCInstallerWindow*>(data);

    if (message == WM_MOUSEMOVE && window._Hovered != button)
    {
        window._Hovered = button;
        TRACKMOUSEEVENT leave{.cbSize = sizeof(TRACKMOUSEEVENT), .dwFlags = TME_LEAVE, .hwndTrack = button};
        TrackMouseEvent(&leave);
        InvalidateRect(button, nullptr, FALSE);
    }
    else if (window._Hovered == button && message == WM_MOUSELEAVE)
    {
        window._Hovered = nullptr;
        InvalidateRect(button, nullptr, FALSE);
    }

    else if (constexpr LONG_PTR Choice = WS_TABSTOP | WS_VISIBLE;
             message == WM_SETFOCUS && (GetWindowLongPtrW(button, GWL_STYLE) & Choice) == Choice)
    {
        // Never the corner's, nor one that has gone: the keys go back to where they were.
        window._Focused = button;
    }

    const LRESULT answer = DefSubclassProc(button, message, first, second);

    // A press on the corner let go of outside it: nothing was chosen, and the keys would stay there.
    if (message == WM_LBUTTONUP && GetFocus() == button && window._Focused != button)
    {
        SetFocus(window._Focused);
    }

    return answer;
}

LRESULT CALLBACK MCInstallerWindow::Procedure(HWND window, UINT message, WPARAM first, LPARAM second)
{
    if (message == WM_NCCREATE)
    {
        const auto& made = *reinterpret_cast<const CREATESTRUCTW*>(second);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(made.lpCreateParams));
    }

    auto* const self = reinterpret_cast<MCInstallerWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    // Its handle is kept only once it's made: what Windows sends while it makes it is Windows' own to answer.
    return self == nullptr || self->_Window == nullptr ? DefWindowProcW(window, message, first, second)
                                                       : self->Handle(message, first, second);
}

LRESULT MCInstallerWindow::Handle(UINT message, WPARAM first, LPARAM second)
{
    switch (message)
    {
        case WM_NCCALCSIZE:
            // No frame: the whole window is ours.
            return 0;
        case WM_NCACTIVATE:
            // -1: the frame there isn't isn't drawn either.
            return DefWindowProcW(_Window, message, first, -1);
        case WM_NCHITTEST:
            // The window is moved by any of it that isn't a button.
            return HTCAPTION;
        case WM_ERASEBKGND:
            return TRUE;
        case WM_PAINT:
        {
            PAINTSTRUCT paint{};
            const HDC dc = BeginPaint(_Window, &paint);

            if (_Ground)
            {
                const HDC ground = CreateCompatibleDC(dc);
                const HGDIOBJ before = SelectObject(ground, _Ground.get());
                BitBlt(dc, 0, 0, Scale(Width), Scale(Height), ground, 0, 0, SRCCOPY);
                SelectObject(ground, before);
                DeleteDC(ground);
            }
            else
            {
                Fill(dc, paint.rcPaint, Well);
            }

            EndPaint(_Window, &paint);
            return 0;
        }
        case WM_DRAWITEM:
        {
            const DRAWITEMSTRUCT& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(second);
            Draw(item.hwndItem, item.hDC, item.rcItem, item.itemState);
            return TRUE;
        }
        case WM_DPICHANGED:
        {
            const RECT& place = *reinterpret_cast<const RECT*>(second);
            Rescale(HIWORD(first), WorkArea(MonitorFromRect(&place, MONITOR_DEFAULTTONEAREST)));
            SetWindowPos(_Window, nullptr, place.left, place.top, Scale(Width), Scale(Height),
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_TIMER:
        {
            Update();
            return 0;
        }
        case WM_COMMAND:
        {
            const int id = LOWORD(first);
            // A double click's second is for the button that was there before: CANCEL comes where TRY AGAIN was.
            const bool late =
                GetTickCount64() - _Switched < GetDoubleClickTime() && id != MinimizePart && id != ClosePart;

            // A button that has gone does nothing; but Esc presses CANCEL, shown or not.
            if (HIWORD(first) == BN_CLICKED && !late && (id == CancelPart || IsWindowVisible(Part(id))))
            {
                Choose(id);
            }

            return 0;
        }
        case WM_CLOSE:
        {
            Choose(ClosePart);
            return 0;
        }
        case DM_GETDEFID:
        {
            // Enter presses the button the keys are on, and TRY AGAIN (or CANCEL) with none.
            const HWND keys = GetFocus();
            const int focused = GetDlgCtrlID(keys);
            const bool button = focused == CancelPart || focused == BrowserPart || focused == AgainPart;
            return MAKELRESULT(button && IsWindowVisible(keys) ? focused
                               : _Failed                       ? AgainPart
                                                               : CancelPart,
                               DC_HASDEFID);
        }
        case WM_SETFOCUS:
        {
            SetFocus(_Focused);
            return 0;
        }
        default:
            break;
    }

    return DefWindowProcW(_Window, message, first, second);
}
