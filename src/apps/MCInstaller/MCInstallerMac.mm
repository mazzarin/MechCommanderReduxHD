// The Mac's shared installer, "Install MechCommander Redux HD" (SPEC-install-and-updates.md's The shared installer, the
// Mac's): MCCurrentSetup finds, downloads and checks the current release's package, as Windows' finds its setup, and
// macOS's Installer opens it. Its window is Windows' (MCInstallerWindow.cpp): the main menu's painting over a dark foot,
// in the menus' letters and colours, under macOS's own window buttons. Its words, bar and buttons are AppKit's, drawn
// here, so the keys and VoiceOver work them. An Objective-C++ file: the Windows project builds every .cpp in this folder.
#include "../MCRedux/MCHttpGet.h"
#include "MCSetupPlaceMac.h"
#include "update/MCReleaseHosts.h"

#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <memory>
#include <optional>
#include <thread>

namespace
{
    using namespace MCCurrentSetup;

    NSString* const Title = @"MechCommander Redux HD";
    NSString* const Finding = @"FINDING THE LATEST VERSION";
    NSString* const Downloading = @"DOWNLOADING MECHCOMMANDER REDUX HD";
    NSString* const GettingReady = @"GETTING READY";
    NSString* const Opening = @"OPENING THE INSTALLER";
    NSString* const CancelWord = @"CANCEL";
    NSString* const AgainWord = @"TRY AGAIN";
    NSString* const BrowserWord = @"DOWNLOAD IN BROWSER";
    /// <summary>macOS's Installer, which opens the package.</summary>
    NSString* const InstallerApp = @"com.apple.installer";

    /// <summary>The resources in the app (MCInstallerMac's in src/mac/CMakeLists.txt).</summary>
    NSString* const PaintingName = @"painting";
    NSString* const TextFontName = @"SairaSemiCondensed-Medium";
    NSString* const CapitalsFontName = @"SairaSemiCondensed-SemiBold";

    /// <summary>The window, in points: Windows' units at its 100% scale.</summary>
    constexpr CGFloat Width = 640;
    constexpr CGFloat Height = 400;
    constexpr CGFloat PaintingHeight = 296;
    constexpr CGFloat Rule = 1;
    constexpr CGFloat FootTop = PaintingHeight + Rule;
    constexpr CGFloat Margin = 24;
    constexpr CGFloat Gap = 12;
    constexpr CGFloat HeadingTop = 312;
    constexpr CGFloat HeadingHeight = 28;
    constexpr CGFloat AmountWidth = 150;
    constexpr CGFloat BarHeight = 6;
    constexpr CGFloat ButtonHeight = 34;
    constexpr CGFloat CancelTop = 350;
    constexpr CGFloat ButtonPadding = 18;
    constexpr CGFloat Ring = 2;
    constexpr CGFloat RingRoom = Ring * 2;

    constexpr CGFloat HeadingSize = 17;
    constexpr CGFloat LabelSize = 15;
    constexpr CGFloat TextSize = 16;
    constexpr CGFloat SmallTextSize = 14;
    /// <summary>Capitals are spaced this much of their size wider.</summary>
    constexpr CGFloat SpacingPart = 22;
    /// <summary>The bar's steps VoiceOver is told of.</summary>
    constexpr double Percent = 100;
    /// <summary>How often a run waiting for Installer marks its folder in use (MCSetupPlaceMac::KeepFresh).</summary>
    constexpr std::chrono::minutes FreshEvery(10);

    /// <summary>The menus' colours (src/res/ui/tokens.rcss), by their names there.</summary>
    constexpr uint32_t Well = 0x040404;
    constexpr uint32_t Night = 0x0b1116;
    constexpr uint32_t HoverColor = 0x12222e;
    constexpr uint32_t Edge = 0x1e2a34;
    constexpr uint32_t RuleColor = 0x2a3742;
    constexpr uint32_t Command = 0x0c346c;
    constexpr uint32_t CommandHover = 0x174a8c;
    constexpr uint32_t CommandPressed = 0x082a58;
    constexpr uint32_t White = 0xfcfcfc;
    constexpr uint32_t Frame = 0xdce4e4;
    constexpr uint32_t Cyan = 0x7cd4ec;
    constexpr uint32_t Cream = 0xfcfcb8;

    constexpr NSTimeInterval StepSeconds = 0.1;
    /// <summary>How often a run out of sight looks for Installer's end, should the word of it be missed.</summary>
    constexpr NSTimeInterval WaitingSeconds = 2;
    constexpr double BytesPerMegabyte = 1024.0 * 1024.0;
    constexpr int ColourBits = 8;
    constexpr uint32_t ColourMask = 0xff;
    constexpr CGFloat ColourMost = 255.0;

    NSColor* Colour(uint32_t rgb)
    {
        return [NSColor colorWithSRGBRed:static_cast<CGFloat>((rgb >> (ColourBits * 2)) & ColourMask) / ColourMost
                                   green:static_cast<CGFloat>((rgb >> ColourBits) & ColourMask) / ColourMost
                                    blue:static_cast<CGFloat>(rgb & ColourMask) / ColourMost
                                   alpha:1.0];
    }

    /// <summary>One of the menus' faces from the app's resources at <paramref name="size"/>, or the system's.</summary>
    NSFont* Face(NSString* name, CGFloat size, NSFontWeight otherWeight)
    {
        NSURL* const file = [[NSBundle mainBundle] URLForResource:name withExtension:@"ttf"];
        NSArray* const descriptors =
            file == nil ? nil
                        : CFBridgingRelease(CTFontManagerCreateFontDescriptorsFromURL((__bridge CFURLRef)file));

        if (descriptors.count != 0)
        {
            CTFontRef const font = CTFontCreateWithFontDescriptor(
                (__bridge CTFontDescriptorRef)descriptors.firstObject, size, nullptr);

            if (font != nullptr)
            {
                return CFBridgingRelease(font);
            }
        }

        return [NSFont systemFontOfSize:size weight:otherWeight];
    }

    /// <summary>The letters: the menus' capitals and text, at the window's sizes.</summary>
    struct MCLetters
    {
        NSFont* Heading = Face(CapitalsFontName, HeadingSize, NSFontWeightSemibold);
        NSFont* Label = Face(CapitalsFontName, LabelSize, NSFontWeightSemibold);
        NSFont* Text = Face(TextFontName, TextSize, NSFontWeightMedium);
        NSFont* SmallText = Face(TextFontName, SmallTextSize, NSFontWeightMedium);
    };

    const MCLetters& Letters()
    {
        static const MCLetters letters;
        return letters;
    }

    /// <summary><paramref name="text"/> in <paramref name="font"/>, spaced as the capitals are when they're spaced.</summary>
    NSAttributedString* Words(NSString* text, NSFont* font, uint32_t colour, bool spaced,
                              NSTextAlignment alignment = NSTextAlignmentLeft)
    {
        NSMutableParagraphStyle* const paragraph = [[NSMutableParagraphStyle alloc] init];
        paragraph.alignment = alignment;
        paragraph.lineBreakMode = NSLineBreakByWordWrapping;
        return [[NSAttributedString alloc]
            initWithString:text
                attributes:@{
                    NSFontAttributeName : font,
                    NSForegroundColorAttributeName : Colour(colour),
                    NSKernAttributeName : @(spaced ? font.pointSize / SpacingPart : 0.0),
                    NSParagraphStyleAttributeName : paragraph
                }];
    }

    NSString* Text(const std::string& text)
    {
        return [NSString stringWithUTF8String:text.c_str()] ?: @"";
    }

    /// <summary>
    /// The download behind the window, on a thread of its own: only it can be cancelled, and it can be until it ends. A
    /// failure ends it there; a package that's in waits for the window to end it (<see cref="Finish"/>).
    /// </summary>
    class MCWork
    {
    public:
        enum class MCStage : uint8_t
        {
            Downloading,
            Cancelled,
            Ended,
        };

        explicit MCWork(const MCFrom& from) : _Get(MCMakeHttpGet())
        {
            _Thread = std::thread(
                [this, from]
                {
                    // The transfer is Foundation's: a thread of our own drains what it leaves.
                    @autoreleasepool
                    {
                        MCSetupPlaceMac::ClearOld();
                        auto result = Fetch(*_Get, _Place, from,
                                            [this](const MCProgress& progress)
                                            {
                                                // A step between two addresses has nothing new to show.
                                                if (progress.Total != 0)
                                                {
                                                    _Total = progress.Total;
                                                    _Done = progress.Done;
                                                }

                                                return _Stage == MCStage::Downloading;
                                            });
                        _Result.emplace(std::move(result));
                    }

                    // A failure is said at once; a package checked waits for the window (Finish).
                    if (*_Result)
                    {
                        _Ready = true;
                    }
                    else
                    {
                        MCStage downloading = MCStage::Downloading;
                        _Stage.compare_exchange_strong(downloading, MCStage::Ended);
                    }

                    _Over = true;
                });
        }

        ~MCWork()
        {
            Cancel();
            Join();
        }

        MCWork(const MCWork&) = delete;
        MCWork& operator=(const MCWork&) = delete;

        /// <returns>Whether it was cancelled (false: too late, it has ended).</returns>
        bool Cancel()
        {
            MCStage downloading = MCStage::Downloading;

            if (!_Stage.compare_exchange_strong(downloading, MCStage::Cancelled))
            {
                return _Stage == MCStage::Cancelled;
            }

            _Get->Cancel();
            return true;
        }

        /// <summary>
        /// Ends a package that's in, from the window's thread, where CANCEL is pressed: so a CANCEL still shown always
        /// cancels. False if it was cancelled first.
        /// </summary>
        bool Finish()
        {
            MCStage downloading = MCStage::Downloading;
            return _Ready && _Stage.compare_exchange_strong(downloading, MCStage::Ended);
        }

        /// <summary>Whether the thread is done (its result is in).</summary>
        bool Over() const { return _Over; }

        MCStage Stage() const { return _Stage; }

        /// <summary>Whether the package is in and checked, waiting for the window to end it.</summary>
        bool Ready() const { return _Ready; }

        /// <summary>The package held and checked, or what went wrong; once <see cref="Over"/>.</summary>
        const std::expected<MCChecked, MCFailure>& Result()
        {
            Join();
            return *_Result;
        }

        MCSetupPlaceMac& Place() { return _Place; }
        uint64_t Done() const { return _Done; }
        uint64_t Total() const { return _Total; }

    private:
        void Join()
        {
            if (_Thread.joinable())
            {
                _Thread.join();
            }
        }

        MCSetupPlaceMac _Place;
        std::unique_ptr<MCHttpSource::MCGet> _Get;
        std::thread _Thread;
        std::optional<std::expected<MCChecked, MCFailure>> _Result;
        std::atomic<MCStage> _Stage = MCStage::Downloading;
        std::atomic<bool> _Over = false;
        std::atomic<bool> _Ready = false;
        std::atomic<uint64_t> _Done = 0;
        std::atomic<uint64_t> _Total = 0;
    };
}

/// <summary>The painting over the rule and the foot, the size of the window.</summary>
@interface MCInstallerGround : NSView
@end

@implementation MCInstallerGround
{
    NSImage* _Painting;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame]))
    {
        _Painting = [NSImage imageNamed:PaintingName];
    }

    return self;
}

- (BOOL)isFlipped
{
    return YES;
}

- (BOOL)mouseDownCanMoveWindow
{
    return YES;
}

- (void)drawRect:(NSRect)dirty
{
    const NSRect painted = NSMakeRect(0, 0, Width, PaintingHeight);

    if (_Painting != nil)
    {
        [_Painting drawInRect:painted fromRect:NSZeroRect operation:NSCompositingOperationCopy fraction:1.0
               respectFlipped:YES hints:nil];
    }
    else
    {
        [Colour(Night) setFill];
        NSRectFill(painted);
    }

    [Colour(RuleColor) setFill];
    NSRectFill(NSMakeRect(0, PaintingHeight, Width, Rule));
    [Colour(Well) setFill];
    NSRectFill(NSMakeRect(0, FootTop, Width, Height - FootTop));
}
@end

/// <summary>The download's bar, which VoiceOver reads as a progress indicator.</summary>
@interface MCInstallerBar : NSView
@property(nonatomic) double done;
@end

@implementation MCInstallerBar

- (void)setDone:(double)done
{
    if (done != _done)
    {
        const bool told = std::floor(done * Percent) != std::floor(_done * Percent);
        _done = done;
        self.needsDisplay = YES;

        // VoiceOver hears it move a whole percent at a time, not ten times a second.
        if (told)
        {
            NSAccessibilityPostNotification(self, NSAccessibilityValueChangedNotification);
        }
    }
}

- (void)drawRect:(NSRect)dirty
{
    [Colour(Edge) setFill];
    NSRectFill(self.bounds);
    [Colour(Cyan) setFill];
    NSRectFill(NSMakeRect(0, 0, self.bounds.size.width * _done, self.bounds.size.height));
}

- (BOOL)isAccessibilityElement
{
    return YES;
}

- (NSAccessibilityRole)accessibilityRole
{
    return NSAccessibilityProgressIndicatorRole;
}

- (NSString*)accessibilityLabel
{
    return @"Download";
}

- (id)accessibilityValue
{
    return @(_done);
}

- (id)accessibilityMinValue
{
    return @0;
}

- (id)accessibilityMaxValue
{
    return @1;
}
@end

/// <summary>A button in the menus' look: TRY AGAIN filled, the others framed, the keys' ring round the one they're on.</summary>
@interface MCInstallerButton : NSButton
@property(nonatomic) BOOL filled;
@end

@implementation MCInstallerButton
{
    BOOL _Hovered;
}

- (instancetype)initWithWord:(NSString*)word target:(id)target action:(SEL)action
{
    if ((self = [super initWithFrame:NSZeroRect]))
    {
        self.title = word;
        self.target = target;
        self.action = action;
        self.bordered = NO;
        self.focusRingType = NSFocusRingTypeNone;
        [self setButtonType:NSButtonTypeMomentaryPushIn];
        [self addTrackingArea:[[NSTrackingArea alloc]
                                  initWithRect:NSZeroRect
                                       options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow |
                                               NSTrackingInVisibleRect
                                         owner:self
                                      userInfo:nil]];
    }

    return self;
}

/// <summary>As wide as its word, its ring's room round it included.</summary>
- (CGFloat)wantedWidth
{
    return [Words(self.title, Letters().Label, White, true) size].width + (ButtonPadding + RingRoom) * 2;
}

- (BOOL)acceptsFirstResponder
{
    return YES;
}

// Tab reaches it whether or not the Mac's keyboard settings say buttons take the keys.
- (BOOL)canBecomeKeyView
{
    return !self.hidden;
}

- (BOOL)becomeFirstResponder
{
    self.needsDisplay = YES;
    return [super becomeFirstResponder];
}

- (BOOL)resignFirstResponder
{
    self.needsDisplay = YES;
    return [super resignFirstResponder];
}

- (void)keyDown:(NSEvent*)event
{
    // Space presses the button the keys are on; held down, once.
    if ([event.charactersIgnoringModifiers isEqualToString:@" "])
    {
        if (!event.isARepeat)
        {
            [self performClick:self];
        }

        return;
    }

    [super keyDown:event];
}

- (BOOL)performKeyEquivalent:(NSEvent*)event
{
    // Return held down presses once: the next button to have it would be pressed too.
    if (event.isARepeat && [event.charactersIgnoringModifiers isEqualToString:self.keyEquivalent])
    {
        return YES;
    }

    return [super performKeyEquivalent:event];
}

- (void)mouseEntered:(NSEvent*)event
{
    _Hovered = YES;
    self.needsDisplay = YES;
}

- (void)mouseExited:(NSEvent*)event
{
    _Hovered = NO;
    self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirty
{
    NSRect place = self.bounds;
    const BOOL pressed = self.isHighlighted;

    if (self.window.firstResponder == self && self.window.isKeyWindow)
    {
        [Colour(Cyan) setFill];
        NSRectFill(place);
        [Colour(Well) setFill];
        NSRectFill(NSInsetRect(place, Ring, Ring));
    }

    place = NSInsetRect(place, RingRoom, RingRoom);

    if (_filled)
    {
        [Colour(pressed ? CommandPressed : _Hovered ? CommandHover : Command) setFill];
        NSRectFill(place);
    }
    else
    {
        [Colour(Frame) setFill];
        NSRectFill(place);
        [Colour(pressed ? Edge : _Hovered ? HoverColor : Well) setFill];
        NSRectFill(NSInsetRect(place, Rule, Rule));
    }

    NSAttributedString* const word = Words(self.title, Letters().Label, White, true, NSTextAlignmentCenter);
    const NSSize size = [word size];
    [word drawInRect:NSMakeRect(place.origin.x, place.origin.y + (place.size.height - size.height) / 2,
                                place.size.width, size.height)];
}
@end

/// <summary>A line of words in the middle of its height, as Windows' DT_VCENTER puts them.</summary>
@interface MCCentredCell : NSTextFieldCell
@end

@implementation MCCentredCell

- (NSRect)drawingRectForBounds:(NSRect)bounds
{
    NSRect place = [super drawingRectForBounds:bounds];
    const CGFloat tall = [self cellSizeForBounds:bounds].height;

    if (tall < place.size.height)
    {
        place.origin.y += (place.size.height - tall) / 2;
        place.size.height = tall;
    }

    return place;
}
@end

/// <summary>The window, the work behind it, and the handover to Installer.</summary>
@interface MCInstallerApp : NSObject <NSApplicationDelegate, NSWindowDelegate>
/// <summary>
/// CANCEL, Esc, the window's close button, Quit: the download stops; once Installer is being given the package, this ends
/// and the package is left for it.
/// </summary>
- (void)cancel;
@end

/// <summary>The window: Esc, with no button of its own showing (the failure's), closes it.</summary>
@interface MCInstallerPanel : NSWindow
@end

@implementation MCInstallerPanel

- (void)cancelOperation:(id)sender
{
    [static_cast<MCInstallerApp*>(self.delegate) cancel];
}
@end

@implementation MCInstallerApp
{
    NSWindow* _Window;
    NSTextField* _Heading;
    NSTextField* _Amount;
    MCInstallerBar* _Bar;
    MCInstallerButton* _Cancel;
    NSTextField* _Line;
    MCInstallerButton* _Browser;
    MCInstallerButton* _Again;
    NSTimer* _Timer;
    std::unique_ptr<MCWork> _Work;
    /// <summary>Installer, once it has the package: the app ends when it does.</summary>
    NSRunningApplication* _Installer;
    /// <summary>Its process, read as it's handed the package, while it runs: a program that has ended may not say.</summary>
    pid_t _InstallerProcess;
    /// <summary>When the package's folder was last marked in use, while Installer has it.</summary>
    std::chrono::steady_clock::time_point _Freshened;
    /// <summary>When the window first came up: Installer opens no sooner than ShownAtLeast after, on any try.</summary>
    std::chrono::steady_clock::time_point _Shown;
    BOOL _Failed;
    BOOL _HandingOver;
}

- (NSTextField*)wordsAt:(NSRect)place wrapping:(BOOL)wrapping
{
    NSTextField* const words = wrapping ? [NSTextField wrappingLabelWithString:@""] : [NSTextField labelWithString:@""];

    if (!wrapping)
    {
        MCCentredCell* const cell = [[MCCentredCell alloc] initTextCell:@""];
        cell.usesSingleLineMode = YES;
        cell.lineBreakMode = NSLineBreakByClipping;
        words.cell = cell;
    }

    words.frame = place;
    words.drawsBackground = NO;
    words.bezeled = NO;
    words.editable = NO;
    words.selectable = NO;
    [_Window.contentView addSubview:words];
    return words;
}

- (MCInstallerButton*)button:(NSString*)word action:(SEL)action
{
    MCInstallerButton* const button = [[MCInstallerButton alloc] initWithWord:word target:self action:action];
    [_Window.contentView addSubview:button];
    return button;
}

- (void)makeWindow
{
    _Window = [[MCInstallerPanel alloc]
        initWithContentRect:NSMakeRect(0, 0, Width, Height)
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable |
                            NSWindowStyleMaskFullSizeContentView
                    backing:NSBackingStoreBuffered
                      defer:NO];
    _Window.title = Title;
    _Window.titleVisibility = NSWindowTitleHidden;
    _Window.titlebarAppearsTransparent = YES;
    _Window.movableByWindowBackground = YES;
    _Window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    _Window.backgroundColor = Colour(Well);
    _Window.releasedWhenClosed = NO;
    _Window.delegate = self;
    _Window.contentView = [[MCInstallerGround alloc] initWithFrame:NSMakeRect(0, 0, Width, Height)];

    // Laid out as Windows' (its PlaceParts), from the window's top: the ground is flipped.
    const auto place = [](CGFloat left, CGFloat top, CGFloat width, CGFloat height)
    { return NSMakeRect(left, top, width, height); };
    _Heading = [self wordsAt:place(Margin, HeadingTop, Width - Margin * 2 - AmountWidth, HeadingHeight) wrapping:NO];
    _Amount = [self wordsAt:place(Width - Margin - AmountWidth, HeadingTop, AmountWidth, HeadingHeight) wrapping:NO];

    const CGFloat right = Width - Margin;
    const CGFloat tall = ButtonHeight + RingRoom;
    _Cancel = [self button:CancelWord action:@selector(cancelPressed:)];
    _Cancel.keyEquivalent = @"\e";
    const CGFloat cancelWidth = [_Cancel wantedWidth];
    const CGFloat cancelLeft = right + RingRoom - cancelWidth;
    _Cancel.frame = place(cancelLeft, CancelTop - RingRoom, cancelWidth, tall + RingRoom);
    _Bar = [[MCInstallerBar alloc]
        initWithFrame:place(Margin, CancelTop + (ButtonHeight - BarHeight) / 2,
                            cancelLeft + RingRoom - Gap - Margin, BarHeight)];
    [_Window.contentView addSubview:_Bar];

    const CGFloat choiceTop = FootTop + (Height - FootTop - ButtonHeight) / 2;
    _Again = [self button:AgainWord action:@selector(againPressed:)];
    _Again.filled = YES;
    _Again.keyEquivalent = @"\r";
    const CGFloat againWidth = [_Again wantedWidth];
    const CGFloat againLeft = right + RingRoom - againWidth;
    _Again.frame = place(againLeft, choiceTop - RingRoom, againWidth, tall + RingRoom);
    _Browser = [self button:BrowserWord action:@selector(browserPressed:)];
    const CGFloat browserWidth = [_Browser wantedWidth];
    const CGFloat browserLeft = againLeft + RingRoom * 2 - Gap - browserWidth;
    _Browser.frame = place(browserLeft, choiceTop - RingRoom, browserWidth, tall + RingRoom);
    _Line = [self wordsAt:place(Margin, FootTop, browserLeft + RingRoom - Margin * 2, Height - FootTop) wrapping:YES];

    // Tab goes between the failure's buttons.
    _Browser.nextKeyView = _Again;
    _Again.nextKeyView = _Browser;
    [_Window center];
}

/// <summary>Shows the download's parts or the failure's, the keys on its button.</summary>
- (void)show:(BOOL)failed
{
    _Failed = failed;

    for (NSView* part in @[ _Heading, _Amount, _Bar, _Cancel ])
    {
        part.hidden = failed;
    }

    for (NSView* part in @[ _Line, _Browser, _Again ])
    {
        part.hidden = !failed;
    }

    [_Window makeFirstResponder:failed ? _Again : _Cancel];

    if (!_Window.isVisible)
    {
        [_Window makeKeyAndOrderFront:nil];
        [NSApp activate];

        // Its first showing only: a failure bringing it back (minimised, the app hidden) doesn't start again.
        if (_Shown == std::chrono::steady_clock::time_point{})
        {
            _Shown = std::chrono::steady_clock::now();
        }
    }
}

- (void)say:(NSTextField*)words text:(NSString*)text font:(NSFont*)font colour:(uint32_t)colour spaced:(bool)spaced
          alignment:(NSTextAlignment)alignment
{
    NSAttributedString* const said = Words(text, font, colour, spaced, alignment);

    if (![words.attributedStringValue isEqualToAttributedString:said])
    {
        words.attributedStringValue = said;
    }
}

- (void)heading:(NSString*)text
{
    [self say:_Heading text:text font:Letters().Heading colour:White spaced:true alignment:NSTextAlignmentLeft];
}

- (void)start
{
    [self heading:Finding];
    [self say:_Amount text:@"" font:Letters().Label colour:Cream spaced:false alignment:NSTextAlignmentRight];
    _Bar.done = 0;
    _Cancel.hidden = NO;
    [self show:NO];
    _Work = std::make_unique<MCWork>(BuiltIn(MCSystem::Mac));
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification
{
    [self makeMenus];
    [self makeWindow];
    _Timer = [NSTimer scheduledTimerWithTimeInterval:StepSeconds target:self selector:@selector(step:) userInfo:nil
                                             repeats:YES];
    [self start];
}

- (void)makeMenus
{
    NSMenu* const bar = [[NSMenu alloc] init];
    NSMenu* const app = [[NSMenu alloc] init];
    NSString* const name = NSRunningApplication.currentApplication.localizedName ?: Title;
    [app addItemWithTitle:[@"Hide " stringByAppendingString:name] action:@selector(hide:) keyEquivalent:@"h"];
    [app addItem:[NSMenuItem separatorItem]];
    [app addItemWithTitle:[@"Quit " stringByAppendingString:name] action:@selector(terminate:) keyEquivalent:@"q"];
    [bar addItemWithTitle:@"" action:nil keyEquivalent:@""].submenu = app;
    NSMenu* const window = [[NSMenu alloc] initWithTitle:@"Window"];
    [window addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [window addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    [bar addItemWithTitle:@"Window" action:nil keyEquivalent:@""].submenu = window;
    NSApp.mainMenu = bar;
    NSApp.windowsMenu = window;
}

/// <summary>Ten times a second: the download's progress, and what to do once it has ended.</summary>
- (void)step:(NSTimer*)timer
{
    if (_HandingOver)
    {
        [self waitForInstaller];
        return;
    }

    if (!_Work || _Failed)
    {
        return;
    }

    if (const uint64_t total = _Work->Total(); total != 0)
    {
        const uint64_t done = std::min(_Work->Done(), total);
        [self heading:_Work->Ready() ? GettingReady : Downloading];
        [self say:_Amount
               text:Text(std::format("{:.1f} of {:.1f} MB", static_cast<double>(done) / BytesPerMegabyte,
                                     static_cast<double>(total) / BytesPerMegabyte))
               font:Letters().Label
             colour:Cream
             spaced:false
          alignment:NSTextAlignmentRight];
        _Bar.done = static_cast<double>(done) / static_cast<double>(total);
    }

    // A failure is said at once; a package that's in, once the window has been up its least time.
    if (_Work->Over() && (_Work->Stage() == MCWork::MCStage::Ended ||
                          (std::chrono::steady_clock::now() - _Shown >= ShownAtLeast && _Work->Finish())))
    {
        [self ended];
    }
}

/// <summary>
/// While Installer has the package: its end, should the word of it be missed, and the package's folder kept from the
/// clearing of another run however long it's open.
/// </summary>
- (void)waitForInstaller
{
    if (!_Work)
    {
        return;
    }

    // From the moment Installer is asked to open it, however long macOS takes to answer.
    if (const auto now = std::chrono::steady_clock::now(); now - _Freshened >= FreshEvery)
    {
        [self keepFresh];
    }

    if (_Installer != nil && _Installer.isTerminated)
    {
        [self installerEnded];
    }
}

- (void)keepFresh
{
    _Work->Place().KeepFresh();
    _Freshened = std::chrono::steady_clock::now();
}

- (void)ended
{
    const auto& result = _Work->Result();

    if (!result)
    {
        [self fail:result.error()];
        return;
    }

    const auto file = _Work->Place().Ready(*result);

    if (!file)
    {
        [self fail:file.error()];
        return;
    }

    _HandingOver = YES;
    [self keepFresh];
    [self heading:Opening];
    _Cancel.hidden = YES;
    NSURL* const installer = [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:InstallerApp];

    if (installer == nil)
    {
        [self fail:MCFailure{.Problem = MCProblem::NotStarted, .Reason = "Installer isn't on this Mac"}];
        return;
    }

    NSURL* const package = [NSURL fileURLWithPath:Text(file->string())];
    NSWorkspaceOpenConfiguration* const configuration = [NSWorkspaceOpenConfiguration configuration];
    configuration.activates = YES;
    [[NSWorkspace sharedWorkspace] openURLs:@[ package ]
                       withApplicationAtURL:installer
                              configuration:configuration
                          completionHandler:^(NSRunningApplication* opened, NSError* error) {
                            dispatch_async(dispatch_get_main_queue(), ^{
                              [self handedOver:opened error:error];
                            });
                          }];
}

- (void)handedOver:(NSRunningApplication*)opened error:(NSError*)error
{
    if (opened == nil || error != nil)
    {
        const std::string reason = error != nil ? error.localizedDescription.UTF8String : "no reason given";
        [self fail:MCFailure{.Problem = MCProblem::NotStarted, .Reason = reason}];
        return;
    }

    // Installer has it: the window goes, and the app waits out of sight to take the package away when Installer ends.
    _Installer = opened;
    _InstallerProcess = opened.processIdentifier;
    [self keepFresh];
    [_Window orderOut:nil];
    // Out of sight, the timer has only Installer's end to look for.
    [_Timer invalidate];
    _Timer = [NSTimer scheduledTimerWithTimeInterval:WaitingSeconds target:self selector:@selector(step:) userInfo:nil
                                             repeats:YES];
    NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
    [[NSWorkspace sharedWorkspace].notificationCenter addObserver:self
                                                         selector:@selector(appEnded:)
                                                             name:NSWorkspaceDidTerminateApplicationNotification
                                                           object:nil];

    if (opened.isTerminated)
    {
        [self installerEnded];
    }
}

- (void)appEnded:(NSNotification*)notification
{
    NSRunningApplication* const ended = notification.userInfo[NSWorkspaceApplicationKey];

    // Every program's end comes here: only Installer's, never one with no process to tell, takes the package away.
    if ([ended isEqual:_Installer] || (_InstallerProcess > 0 && ended.processIdentifier == _InstallerProcess))
    {
        [self installerEnded];
    }
}

- (void)installerEnded
{
    _Work.reset();
    [NSApp terminate:nil];
}

/// <summary>Says what went wrong; <paramref name="failure"/> is a copy, as the work it may come from goes here.</summary>
- (void)fail:(MCFailure)failure
{
    _HandingOver = NO;
    // Now, not once it's answered: a full disk needs the room.
    _Work.reset();
    NSString* const line = Text(Line(failure, MCSystem::Mac));
    // The cause, which the line leaves out, for whoever reads the Mac's log (Console).
    NSLog(@"The installer stopped: %@ (%s)", [line stringByReplacingOccurrencesOfString:@"\n" withString:@" "],
          failure.Reason.c_str());
    NSFont* font = Letters().Text;
    const CGFloat room = _Line.frame.size.width;

    if ([Words(line, font, Frame, false) boundingRectWithSize:NSMakeSize(room, CGFLOAT_MAX)
                                                      options:NSStringDrawingUsesLineFragmentOrigin]
            .size.height > Height - FootTop)
    {
        font = Letters().SmallText;
    }

    NSAttributedString* const said = Words(line, font, Frame, false);
    const CGFloat tall = [said boundingRectWithSize:NSMakeSize(room, CGFLOAT_MAX)
                                            options:NSStringDrawingUsesLineFragmentOrigin]
                             .size.height;
    NSRect place = _Line.frame;
    place.origin.y = FootTop + std::max<CGFloat>(0, (Height - FootTop - tall) / 2);
    place.size.height = std::min<CGFloat>(Height - FootTop, std::ceil(tall) + 1);
    _Line.frame = place;
    _Line.attributedStringValue = said;
    // The keys go to the button, so VoiceOver says the line with it; and it's said as it comes.
    _Again.accessibilityHelp = line;
    [self show:YES];
    NSAccessibilityPostNotificationWithUserInfo(_Window, NSAccessibilityAnnouncementRequestedNotification, @{
        NSAccessibilityAnnouncementKey : [line stringByReplacingOccurrencesOfString:@"\n" withString:@" "],
        NSAccessibilityPriorityKey : @(NSAccessibilityPriorityHigh)
    });

    if (!NSApp.isActive)
    {
        [NSApp requestUserAttention:NSInformationalRequest];
    }
}

- (void)cancelPressed:(id)sender
{
    [self cancel];
}

// A hidden button's key (Return, Esc) still reaches it: the failure's buttons do nothing but on a failure.
- (void)againPressed:(id)sender
{
    if (_Failed)
    {
        [self start];
    }
}

- (void)browserPressed:(id)sender
{
    if (!_Failed)
    {
        return;
    }

    NSURL* const page = [NSURL URLWithString:Text(std::string(MCReleaseHosts::DownloadPage))];

    // The window stays for a browser that didn't open: there's still the other button.
    if (page != nil && [[NSWorkspace sharedWorkspace] openURL:page])
    {
        [NSApp terminate:nil];
    }
}

- (void)cancel
{
    // Installer being given the package (CANCEL gone): Esc or closing the window still ends this, the package left for
    // Installer (applicationWillTerminate).
    if (_HandingOver)
    {
        [NSApp terminate:nil];
        return;
    }

    // One that failed, the window not saying so yet, ends as one cancelled does; one that has the package goes on.
    if (_Failed || !_Work || _Work->Cancel() || (_Work->Over() && !_Work->Result()))
    {
        [NSApp terminate:nil];
    }
}

- (void)ringsChanged
{
    // The keys' ring shows only in the window in front. Each button draws in a layer of its own, which marking the
    // window's view wouldn't redraw.
    for (MCInstallerButton* button in @[ _Cancel, _Browser, _Again ])
    {
        button.needsDisplay = YES;
    }
}

- (void)windowDidBecomeKey:(NSNotification*)notification
{
    [self ringsChanged];
}

- (void)windowDidResignKey:(NSNotification*)notification
{
    [self ringsChanged];
}

- (BOOL)windowShouldClose:(NSWindow*)window
{
    [self cancel];
    return NO;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender
{
    if (_Work && !_HandingOver)
    {
        _Work->Cancel();
    }

    return NSTerminateNow;
}

- (void)applicationWillTerminate:(NSNotification*)notification
{
    [_Timer invalidate];

    // Installer being given the package, or still reading it (the Mac logging out): it's left as it is, the process
    // ending here, and goes a day later (ClearOld).
    if (_HandingOver && (_Installer == nil || !_Installer.isTerminated))
    {
        static_cast<void>(_Work.release());
        return;
    }

    _Work.reset();
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender
{
    return NO;
}
@end

int main()
{
    @autoreleasepool
    {
        NSApplication* const application = [NSApplication sharedApplication];
        MCInstallerApp* const delegate = [[MCInstallerApp alloc] init];
        application.delegate = delegate;
        application.activationPolicy = NSApplicationActivationPolicyRegular;
        [application run];
    }

    return 0;
}
