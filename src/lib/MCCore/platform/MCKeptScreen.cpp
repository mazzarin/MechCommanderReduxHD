#include "stdafx.h"
#include "platform/MCKeptScreen.h"

#include "platform/MCFrameLog.h"

namespace
{
    /// <summary>
    /// The op tables' rows above which the next screen starts them anew, drawn whole: at least as many of the
    /// <see cref="MCRenderer::OpTableLimit"/> are left for the frame's own (a battle's take about a dozen). A frame that
    /// takes more has its last see-through draws mapped for good, as when a frame started from none, until the next.
    /// </summary>
    constexpr int32_t OpRowsKept = MCRenderer::OpTableLimit / 2;

    /// <summary>The screen's draws while they're held back, and what it keeps from frame to frame.</summary>
    class ScreenRecorder final : public MCDrawRecorder
    {
    public:
        /// <summary>Holds back the draws onto <paramref name="screen"/> from now on.</summary>
        void Start(const std::shared_ptr<MCWindow>& screen, MCChangedCells& changes);

        /// <summary>Draws what changed since the last screen, and stops holding back.</summary>
        void Finish();

        /// <summary>Stops holding back, with the held draws not made (making them failed).</summary>
        void Drop()
        {
            End();
            _Known = false;
        }

        void Forget() { _Known = false; }

        /// <summary>A frame starts: whether the last one's screen was kept.</summary>
        bool NextFrame()
        {
            _Known = _Known && _KeptInFrame;
            _KeptInFrame = false;
            return _Known;
        }

    protected:
        /// <summary>... the next screen drawn whole.</summary>
        void Settle(std::string_view why) override;

    private:
        /// <summary>The cells that change, from their hashes; false when none do.</summary>
        bool FindChanged();

        /// <summary>The screen's changes (the watch's: it settles before another takes its place, MCRenderer::WatchChanges).</summary>
        MCOptionalRef<MCChangedCells> _Changes;
        /// <summary>
        /// Whether the screen's pixels are known: made by the last frame's draws (<c>_Last</c>: each cell's hash, 0 where
        /// they don't follow from them) and what <c>_Changes</c> marks since <c>_Seen</c>, their ops in the tables' rows.
        /// </summary>
        bool _Known = false;
        MCAddressKey _KeptPixels;
        std::vector<uint64_t> _Last;
        MCChangedCells::MCSeen _Seen;
        /// <summary>Whether a screen was kept since the frame started.</summary>
        bool _KeptInFrame = false;
    };

    ScreenRecorder& Recorder()
    {
        static MCNeverDestroyed<ScreenRecorder> recorder;
        return *recorder;
    }
}

void ScreenRecorder::Start(const std::shared_ptr<MCWindow>& screen, MCChangedCells& changes)
{
    const MCCellGrid grid = MCCellGrid::Still(screen->XMax + 1, screen->YMax + 1);
    const MCAddressKey pixels = MCAddressKey::Of(screen->Pixels[0]);

    if (!_Known || _KeptPixels != pixels || _Last.size() != grid.Count() || changes.AllSince(_Seen) ||
        MCRenderer::OpTableCount() > OpRowsKept)
    {
        MCRenderer::ResetOpTables();
        _Last.assign(grid.Count(), 0);
    }
    else
    {
        // What was drawn on since isn't the last frame's draws' alone.
        changes.EachRunSince(_Seen,
                             [&](int32_t cellRow, int32_t first, int32_t last)
                             {
                                 const auto row = _Last.begin() + static_cast<ptrdiff_t>(grid.At(0, cellRow));
                                 std::fill(row + first, row + last + 1, uint64_t{0});
                             });
    }

    _Known = false;
    _KeptPixels = pixels;
    _Changes = changes;
    Begin(screen, grid, *screen);
}

bool ScreenRecorder::FindChanged()
{
    bool any = false;

    for (size_t cell = 0; cell < _Now.size(); ++cell)
    {
        // A cell with no draws keeps its pixels; one nothing filled is drawn on every time.
        if (_Now[cell] != 0 && (_Filled[cell] == 0 || _Now[cell] != _Last[cell]))
        {
            _Changed[cell] = 1;
            any = true;
        }
    }

    return any;
}

void ScreenRecorder::Finish()
{
    MCFrameLog::Scope part("draw.screen");

    if (FindChanged())
    {
        TakeWholes();
        GatherBoxes();
        std::ranges::for_each(_Boxes, [this](const MCRect& box) { _Changes->get().Mark(box); });
        MakeDraws(*_Window);
    }

    MCFrameLog::Count("screen.drawn", CountPicture());

    for (size_t cell = 0; cell < _Now.size(); ++cell)
    {
        _Last[cell] = _Filled[cell] != 0 ? _Now[cell] : 0;
    }

    _Seen = _Changes->get().Look();
    _Known = true;
    _KeptInFrame = true;
    EndCheck(*End());
}

void ScreenRecorder::Settle(std::string_view why)
{
    // Not held back any more: a draw made below that looks for its renderer finds the screen's own.
    const std::shared_ptr<MCWindow> screen = End();
    _Known = false;
    // Whatever is drawing now, none of these are a unit's sun shadow (those aren't held).
    const MCRenderer::NoSunShadowScope held;
    MakeAll(*screen);
    _Changes->get().MarkAll();
    ++Counts.Settled;
    Counts.Why = why;
    MCFrameLog::Count("screen.settled");
    EndCheck(*screen);
}

// MCKeptScreen ------------------------------------------------------------------------------------------------------------

MCKeptScreen::MCKeptScreen(const std::shared_ptr<MCWindow>& screen)
{
    ScreenRecorder& recorder = Recorder();

    if (screen == nullptr || screen->Pixels == nullptr || screen->View.has_value() || recorder.Holding())
    {
        return;
    }

    if (const MCOptionalRef<MCChangedCells> changes = MCRenderer::ChangesOf(*screen);
        changes.has_value() && changes->get().Is(screen->XMax + 1, screen->YMax + 1))
    {
        recorder.Start(screen, *changes);
        _Holding = true;
    }
}

MCKeptScreen::~MCKeptScreen()
{
    ScreenRecorder& recorder = Recorder();

    // (Settled, it already holds nothing.)
    if (!_Holding || !recorder.Holding())
    {
        return;
    }

    try
    {
        recorder.Finish();
    }
    catch (const std::exception& error)
    {
        SDL_Log("MCKeptScreen: drawing what changed on the screen failed: %s", error.what());
        recorder.Drop();
    }
}

void MCKeptScreen::NextFrame()
{
    if (!Recorder().NextFrame())
    {
        MCRenderer::ResetOpTables();
    }
}

void MCKeptScreen::Forget()
{
    Recorder().Forget();
}

const MCKeptDrawsCounts& MCKeptScreen::Counts()
{
    return Recorder().Counts;
}

void MCKeptScreen::CheckEveryFrame(bool on)
{
    Recorder().Checking = on;
}
