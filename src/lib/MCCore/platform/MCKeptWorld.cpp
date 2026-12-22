#include "stdafx.h"
#include "platform/MCKeptWorld.h"

#include "platform/MCFrameLog.h"
#include "platform/MCSavedUnder.h"

namespace
{
    /// <summary>The world's draws while they're held back (what it keeps from frame to frame is its saver's).</summary>
    class WorldRecorder final : public MCDrawRecorder
    {
    public:
        /// <summary>Holds back the draws onto <paramref name="world"/>, whose ground <paramref name="under"/> saves, from now on.</summary>
        void Start(const std::shared_ptr<MCWindow>& world, const std::shared_ptr<MCSavedUnder>& under);

        /// <summary>Draws what changed since the last frame, and stops holding back.</summary>
        void Finish();

        /// <summary>Stops holding back, with the held draws not made (making them failed): the next frame draws it whole.</summary>
        void Drop()
        {
            End();

            if (const std::shared_ptr<MCSavedUnder> under = std::exchange(_Under, nullptr); under != nullptr)
            {
                under->Lose();
            }
        }

    protected:
        /// <summary>... the frame's draws from here on over the held ones, as they come.</summary>
        void Settle(std::string_view why) override;

    private:
        /// <summary>The cells whose draws aren't the ones they hold; false when none are.</summary>
        bool FindChanged();

        /// <summary>The world's ground under what's drawn, and what's drawn.</summary>
        std::shared_ptr<MCSavedUnder> _Under;
        /// <summary>With the checks on: the world as its ground alone.</summary>
        std::shared_ptr<MCWindow> _Ground;
    };

    WorldRecorder& Recorder()
    {
        static MCNeverDestroyed<WorldRecorder> recorder;
        return *recorder;
    }
}

void WorldRecorder::Start(const std::shared_ptr<MCWindow>& world, const std::shared_ptr<MCSavedUnder>& under)
{
    if (Checking)
    {
        if (_Ground == nullptr || _Ground->XMax != world->XMax || _Ground->YMax != world->YMax)
        {
            _Ground = MCWindow::Make(world->XMax + 1, world->YMax + 1);
        }

        under->CopyGround(*world, *_Ground);
    }

    _Under = under;
    Begin(world, under->Grid(), Checking ? *_Ground : *world);
}

bool WorldRecorder::FindChanged()
{
    bool any = false;

    for (size_t cell = 0; cell < _Now.size(); ++cell)
    {
        if (const uint64_t drawn = _Under->Drawn(cell); drawn != _Now[cell] || drawn == MCSavedUnder::Unknown)
        {
            _Changed[cell] = 1;
            any = true;
        }
    }

    return any;
}

void WorldRecorder::Finish()
{
    MCFrameLog::Scope part("draw.world");
    MCWindow& world = *_Window;
    // Whatever is drawing now, none of these are a unit's sun shadow (those aren't held).
    const MCRenderer::NoSunShadowScope held;

    // PROBE (never merge): draw.world's parts.
    std::optional<MCFrameLog::Scope> piece(std::in_place, "draw.world.find");

    if (FindChanged())
    {
        TakeWholes();
        piece.emplace("draw.world.back");

        for (int32_t row = 0; row < _Grid.Down; ++row)
        {
            for (int32_t column = 0; column < _Grid.Across; ++column)
            {
                if (const size_t cell = _Grid.At(column, row); _Changed[cell] != 0)
                {
                    _Under->Start(world, column, row, _Now[cell]);
                }
            }
        }

        GatherBoxes();
        std::ranges::for_each(_Boxes, [this](const MCRect& box) { _Under->Changes.Mark(box); });
        piece.emplace("draw.world.make");
        MakeDraws(world);
    }

    piece.reset();
    MCFrameLog::Count("world.drawn", CountPicture());
    _Under.reset();
    EndCheck(*End());
}

void WorldRecorder::Settle(std::string_view why)
{
    try
    {
        Finish();
    }
    catch (const std::exception&)
    {
        // Half made: not to be taken for the draws' pixels when the holding ends.
        Drop();
        throw;
    }

    ++Counts.Settled;
    Counts.Why = why;
    MCFrameLog::Count("world.settled");
}

// MCKeptWorld -------------------------------------------------------------------------------------------------------------

MCKeptWorld::MCKeptWorld(const std::shared_ptr<MCWindow>& world)
{
    WorldRecorder& recorder = Recorder();

    if (world == nullptr || world->View.has_value() || recorder.Holding() ||
        MCRenderer::GpuDrawing() != MCGpuDrawing::Off)
    {
        return;
    }

    if (const std::shared_ptr<MCSavedUnder> under = MCRenderer::SavedUnderOf(*world);
        under != nullptr && under->Kept && under->On && !under->Lost() && under->Fits(*world))
    {
        recorder.Start(world, under);
        _Holding = true;
    }
}

MCKeptWorld::~MCKeptWorld()
{
    WorldRecorder& recorder = Recorder();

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
        SDL_Log("MCKeptWorld: drawing what changed on the world failed: %s", error.what());
        recorder.Drop();
    }
}

const MCKeptDrawsCounts& MCKeptWorld::Counts()
{
    return Recorder().Counts;
}

void MCKeptWorld::CheckEveryFrame(bool on)
{
    Recorder().Checking = on;
}
