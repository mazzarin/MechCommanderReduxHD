#include "stdafx.h"
#include "platform/MCDrawBands.h"

#include <variant>

#include "lib/MCWorkers.h"
#include "platform/MCFrameLog.h"
#include "platform/MCSoftwareRenderer.h"

namespace
{
    using MCKind = MCDrawBands::MCKind;

    /// <summary>The environment switch that draws on one thread (the measurements' comparison).</summary>
    constexpr const char* OneThreadSwitch = "MC_DRAW_ONE_THREAD";

    /// <summary>A recorded run-length shape, and its colour table's copy (one of the recorder's) when it has one.</summary>
    struct RecordedShape
    {
        MCShapeCommand Command;
        std::optional<size_t> Table;
    };

    /// <summary>A recorded sprite blend: the command as made, its pixels' copy.</summary>
    struct RecordedSprite
    {
        MCAlphaBlitCommand Command;
        /// <summary>The picture the sprite's pixels were copied into (one of the recorder's), and their count.</summary>
        size_t Picture = 0;
        size_t Size = 0;
    };

    /// <summary>A recorded fill of a rectangle.</summary>
    struct RecordedClear
    {
        MCRect Rect;
        uint8_t Color = 0;
    };

    /// <summary>A recorded row of pixels: where it lies, and where its pixels' copy starts.</summary>
    struct RecordedRow
    {
        int32_t X = 0;
        int32_t Y = 0;
        size_t First = 0;
        size_t Count = 0;
    };

    /// <summary>A recorded draw, and the rows of the target it writes (inclusive).</summary>
    struct Recorded
    {
        std::variant<RecordedShape, RecordedSprite, RecordedClear, RecordedRow> Draw;
        int32_t Top = 0;
        int32_t Bottom = -1;
    };

    /// <summary>
    /// The renderer a recording's software draws go to (MCDrawBands::Taking): a draw into the target that splits by rows
    /// is recorded; any other is drawn as it comes by the software renderer, what was recorded drawn first when it
    /// writes the target or reads it.
    /// </summary>
    class MCBandRecorder final : public MCRenderer
    {
    public:
        /// <summary>Starts recording draws into <paramref name="target"/>.</summary>
        void Start(std::shared_ptr<MCWindow> target)
        {
            // The check's copy made before it records, so a copy that fails leaves it not recording.
            _Checked = Checking ? std::make_unique<std::vector<uint8_t>>(target->Bytes().begin(), target->Bytes().end())
                                : nullptr;
            ForgetDraws();
            _Target = std::move(target);
            _Pixels = _Target->Bytes();
        }

        /// <summary>Draws what was recorded and stops.</summary>
        void Stop() noexcept
        {
            Run();
            _Target.reset();
            _Pixels = {};
            _Checked.reset();
        }

        /// <summary>Whether it records now.</summary>
        bool Recording() const { return _Target != nullptr; }

        /// <summary>Whether <paramref name="window"/> is the target (or lies over its pixels).</summary>
        bool IsTarget(const MCWindow& window) const
        {
            return window.Pixels != nullptr && window.Pixels.get() == _Target->Pixels.get() &&
                   window.XMax == _Target->XMax && window.YMax == _Target->YMax;
        }

        /// <summary>Whether <paramref name="bytes"/> lie in the target's pixels.</summary>
        bool ReadsTarget(std::span<const uint8_t> bytes) const
        {
            if (bytes.empty())
            {
                return false;
            }

            const std::less<const uint8_t*> before;
            return before(bytes.data(), _Pixels.data() + _Pixels.size()) &&
                   before(_Pixels.data(), bytes.data() + bytes.size());
        }

        /// <summary>Whether <paramref name="table"/> lies in the target's pixels, any of it.</summary>
        bool ReadsTarget(const std::optional<MCColorTable>& table) const
        {
            return table.has_value() && ReadsTarget(std::span<const uint8_t>(*table));
        }

        /// <summary>Whether <paramref name="window"/>'s pixels lie in the target's, any of them (a window over them).</summary>
        bool Overlaps(const MCWindow& window) const { return ReadsTarget(window.Bytes()); }

        /// <summary>
        /// Draws what was recorded, in bands, and forgets it. Throws nothing (it runs as data is freed): a band's draw that
        /// throws is logged, the rest of the run's draws left undrawn.
        /// </summary>
        void Run() noexcept;

        // The renderer's draws: those into the target that split by rows recorded, the rest drawn now.
        void Clear(MCWindow& target, const MCRect& rect, uint8_t color) override;
        void Hash(MCWindow& target, const MCRect& rect, uint8_t color) override
        {
            DrawNow(target, MCKind::Hash, false, [&](MCRenderer& cpu) { cpu.Hash(target, rect, color); });
        }

        void Translate(MCWindow& target, const MCRect& rect, MCColorTable table) override
        {
            DrawNow(target, MCKind::Translate, ReadsTarget(std::span<const uint8_t>(table)),
                    [&](MCRenderer& cpu) { cpu.Translate(target, rect, table); });
        }

        void Copy(MCWindow& target, const MCCopyCommand& command) override
        {
            DrawNow(target, MCKind::Copy, Overlaps(command.Source.get()),
                    [&](MCRenderer& cpu) { cpu.Copy(target, command); });
        }

        void AlphaBlit(MCWindow& target, const MCAlphaBlitCommand& command) override;
        void ShapeBlit(MCWindow& target, const MCShapeBlitCommand& command) override;
        void Write(MCWindow& target, int32_t x, int32_t y, std::span<const uint8_t> pixels) override;
        void Noise(MCWindow& target, int32_t x, int32_t y, std::span<const uint8_t> pixels) override
        {
            DrawNow(target, MCKind::Noise, ReadsTarget(pixels),
                    [&](MCRenderer& cpu) { cpu.Noise(target, x, y, pixels); });
        }

        /// <summary>A pixel is drawn as it comes: its front end reads the pixel it replaces first (VfxPixelWrite).</summary>
        void Pixel(MCWindow& target, int32_t x, int32_t y, uint8_t color) override
        {
            DrawNow(target, MCKind::Pixel, false, [&](MCRenderer& cpu) { cpu.Pixel(target, x, y, color); });
        }

        void Shape(MCWindow& target, const MCShapeCommand& command) override;
        /// <summary>
        /// A fast shape is drawn as it comes: one clipped on the left can run past the pane's right edge into the next
        /// row (the original's clip, fixed on soft-kept-ground's branch), across a band's edge.
        /// </summary>
        void FastShape(MCWindow& target, const MCFastShapeCommand& command) override
        {
            DrawNow(target, MCKind::FastShape, ReadsTarget(command.Shape) || ReadsTarget(command.Table),
                    [&](MCRenderer& cpu) { cpu.FastShape(target, command); });
        }

        void Tile(MCWindow& target, const MCTileCommand& command) override
        {
            DrawNow(target, MCKind::Tile, ReadsTarget(command.Tile) || ReadsTarget(command.Table),
                    [&](MCRenderer& cpu) { cpu.Tile(target, command); });
        }

        void Polygon(MCWindow& target, const MCPolygonCommand& command) override
        {
            const bool reads =
                (command.Texture.has_value() && Overlaps(*command.Texture)) || ReadsTarget(command.Table);
            DrawNow(target, MCKind::Polygon, reads, [&](MCRenderer& cpu) { cpu.Polygon(target, command); });
        }

        void MapQuad(MCWindow& target, const MCMapQuadCommand& command) override
        {
            DrawNow(target, MCKind::MapQuad, Overlaps(command.Texture.get()),
                    [&](MCRenderer& cpu) { cpu.MapQuad(target, command); });
        }

        void Line(MCWindow& target, const MCLineCommand& command) override
        {
            DrawNow(target, MCKind::Line, ReadsTarget(command.Table),
                    [&](MCRenderer& cpu) { cpu.Line(target, command); });
        }

        void Ellipse(MCWindow& target, const MCEllipseCommand& command) override
        {
            DrawNow(target, MCKind::Ellipse, false, [&](MCRenderer& cpu) { cpu.Ellipse(target, command); });
        }

        void StatusBar(MCWindow& target, const MCStatusBarCommand& command) override
        {
            DrawNow(target, MCKind::StatusBar, false, [&](MCRenderer& cpu) { cpu.StatusBar(target, command); });
        }

        void Glyph(MCWindow& target, const MCGlyphCommand& command) override
        {
            DrawNow(target, MCKind::Glyph, ReadsTarget(command.Font) || ReadsTarget(command.Table),
                    [&](MCRenderer& cpu) { cpu.Glyph(target, command); });
        }

        void Shadow(MCWindow& target, const MCShadowCommand& command) override
        {
            DrawNow(target, MCKind::Other, false, [&](MCRenderer& cpu) { cpu.Shadow(target, command); });
        }

        void Particle(MCWindow& target, const MCParticleCommand& command) override
        {
            DrawNow(target, MCKind::Other, false, [&](MCRenderer& cpu) { cpu.Particle(target, command); });
        }

        void Particles(MCWindow& target, std::span<const MCParticleCommand> commands) override
        {
            DrawNow(target, MCKind::Other, false, [&](MCRenderer& cpu) { cpu.Particles(target, commands); });
        }

        std::expected<void, std::string> TerrainLayer(MCWindow& target, const MCTerrainFrame& frame) override
        {
            std::expected<void, std::string> drawn;
            DrawNow(target, MCKind::Other, ReadsHaze(frame),
                    [&](MCRenderer& cpu) { drawn = cpu.TerrainLayer(target, frame); });
            return drawn;
        }

        void EndTerrainLayer(MCWindow& target) override
        {
            DrawNow(target, MCKind::Other, false, [&](MCRenderer& cpu) { cpu.EndTerrainLayer(target); });
        }

        /// <summary>Whether the bands are checked against the one thread's draw (MCDrawBands::CheckBands).</summary>
        static inline bool Checking = false;
        /// <summary>Whether the next run throws in its first band (MCDrawBands::FailNextRun).</summary>
        static inline bool FailNext = false;
        /// <summary>The bands every run takes, set by a test (0: as the helpers suit).</summary>
        static inline size_t Bands = 0;
        static inline MCDrawBands::MCCounts Counts;

    protected:
        void OnAlphaTableChanged() override {}

    private:
        static MCRenderer& Cpu() { return MCSoftwareRenderer::Instance(); }

        static size_t Index(MCKind kind) { return static_cast<size_t>(kind); }

        /// <summary>Whether a terrain layer's haze tables lie in the target's pixels.</summary>
        bool ReadsHaze(const MCTerrainFrame& frame) const
        {
            return std::ranges::any_of(frame.Haze, [this](const auto& table) { return ReadsTarget(table); });
        }

        /// <summary>Whether <paramref name="table"/>, a shape table to the end of its block, is registered data.</summary>
        static bool Registered(std::span<const uint8_t> table)
        {
            const MCAddressKey first = MCAddressKey::OfData(table);
            const std::optional<MCDataBlock> block = MCRenderer::DataBlockOf(first);
            return block.has_value() && block->BytesFrom(first) >= table.size();
        }

        /// <summary>A copy of <paramref name="table"/> for the draw being recorded: the index of one of the recorder's.</summary>
        size_t CopyTable(MCColorTable table)
        {
            if (_TablesUsed == _Tables.size())
            {
                _Tables.emplace_back();
            }

            std::ranges::copy(table, _Tables[_TablesUsed].begin());
            return _TablesUsed++;
        }

        /// <summary>Forgets what was recorded (drawn, or not to be drawn).</summary>
        void ForgetDraws()
        {
            _Draws.clear();
            _Rows.clear();
            _PicturesUsed = 0;
            _TablesUsed = 0;
        }

        /// <summary>
        /// Draws a draw that isn't recorded, now, on the software renderer: what was recorded first when it writes the
        /// target's pixels (into the target, or a window over them) or <paramref name="readsTarget"/>.
        /// </summary>
        template <typename Draw> void DrawNow(MCWindow& target, MCKind kind, bool readsTarget, Draw draw)
        {
            const bool writesTarget = Overlaps(target);

            if (writesTarget || readsTarget)
            {
                Run();
            }

            if (writesTarget)
            {
                ++Counts.Drawn[Index(kind)];
            }
            else
            {
                ++Counts.Elsewhere[Index(kind)];
                Counts.Reads += readsTarget ? 1 : 0;
            }

            draw(Cpu());

            // The check's copy keeps up with what was drawn on one thread alone.
            if (writesTarget && _Checked != nullptr)
            {
                std::ranges::copy(_Pixels, _Checked->begin());
            }
        }

        /// <summary>
        /// Records <paramref name="recorded"/> (a draw into the target of kind <paramref name="kind"/>), with the rows it
        /// writes cut to the target's; with the check on, draws it now too (<paramref name="now"/>).
        /// </summary>
        template <typename Now> void Record(MCKind kind, Recorded recorded, Now now)
        {
            recorded.Top = std::max(recorded.Top, 0);
            recorded.Bottom = std::min(recorded.Bottom, _Target->YMax);
            ++Counts.Recorded[Index(kind)];

            if (recorded.Top <= recorded.Bottom)
            {
                _Draws.push_back(std::move(recorded));
            }

            if (_Checked != nullptr)
            {
                now(Cpu());
            }
        }

        /// <summary>A picture of the recorder's at least <paramref name="size"/> bytes for the draw being recorded.</summary>
        size_t TakePicture(size_t size)
        {
            if (_PicturesUsed == _Pictures.size())
            {
                _Pictures.emplace_back();
            }

            std::vector<uint8_t>& picture = _Pictures[_PicturesUsed];

            if (picture.size() < size)
            {
                picture.resize(size);
            }

            return _PicturesUsed++;
        }

        /// <summary>The recorded shape's command as a band draws it: its colour table the recorder's copy.</summary>
        MCShapeCommand ShapeOf(const RecordedShape& shape) const
        {
            MCShapeCommand command = shape.Command;

            if (shape.Table.has_value())
            {
                command.Table = MCColorTable(_Tables[*shape.Table]);
            }

            return command;
        }

        /// <summary>The recorded sprite's command as a band draws it: its pixels the recorder's copy.</summary>
        MCAlphaBlitCommand SpriteOf(const RecordedSprite& sprite) const
        {
            MCAlphaBlitCommand command = sprite.Command;
            command.Sprite = std::span<const uint8_t>(_Pictures[sprite.Picture]).first(sprite.Size);
            return command;
        }

        /// <summary>Draws the recorded draws' rows <paramref name="top"/>..<paramref name="bottom"/> into <paramref name="target"/>.</summary>
        void DrawBand(MCWindow& target, int32_t top, int32_t bottom) const;

        /// <summary>What <see cref="Run"/> does, but for its catch.</summary>
        void RunBands();

        /// <summary>Draws what was recorded into <paramref name="target"/>, in bands on the helpers and this thread.</summary>
        void DrawBands(MCWindow& target);

        std::shared_ptr<MCWindow> _Target;
        std::span<uint8_t> _Pixels;
        std::vector<Recorded> _Draws;
        /// <summary>The recorded rows' pixels.</summary>
        std::vector<uint8_t> _Rows;
        /// <summary>The recorded sprites' pictures, kept from run to run, and how many the recording uses.</summary>
        std::vector<std::vector<uint8_t>> _Pictures;
        size_t _PicturesUsed = 0;
        /// <summary>The recorded shapes' colour tables' copies, kept from run to run, and how many the recording uses.</summary>
        std::vector<std::array<uint8_t, 256>> _Tables;
        size_t _TablesUsed = 0;
        /// <summary>With the check: the target as the bands draw it, from what the one thread drew before.</summary>
        std::unique_ptr<std::vector<uint8_t>> _Checked;
    };

    MCBandRecorder& Recorder()
    {
        static MCBandRecorder recorder;
        return recorder;
    }

    /// <summary>
    /// <paramref name="command"/> cut to rows <paramref name="top"/>..<paramref name="bottom"/>: the encoded rows above
    /// stepped over, those below not drawn; false when none are left.
    /// </summary>
    bool CutRows(MCShapeCommand& command, int32_t top, int32_t bottom)
    {
        const int32_t first = std::max(command.Top, top);
        const int32_t last = std::min(command.Top + command.Rows - 1, bottom);

        if (first > last)
        {
            return false;
        }

        command.SkipRows += first - command.Top;
        command.Top = first;
        command.Rows = last - first + 1;
        return true;
    }

    /// <summary>The rows of the target a sprite blend writes: one a row of the sprite, or one every two at half size.</summary>
    int32_t RowsWritten(const MCAlphaBlitCommand& command)
    {
        return command.FullSize ? command.Rows : static_cast<int32_t>(static_cast<uint32_t>(command.Rows) >> 1);
    }

    bool CutRows(MCAlphaBlitCommand& command, int32_t top, int32_t bottom)
    {
        const int32_t first = std::max(command.Top, top);
        const int32_t last = std::min(command.Top + RowsWritten(command) - 1, bottom);

        if (first > last)
        {
            return false;
        }

        // Each row written reads the sprite a pitch on (two at half size).
        const int32_t skipped = first - command.Top;
        const int32_t rowsRead = command.FullSize ? 1 : 2;
        command.Offset += static_cast<intptr_t>(skipped) * rowsRead * command.Pitch;
        command.Top = first;
        command.Rows = (last - first + 1) * rowsRead;
        return true;
    }
}

void MCBandRecorder::Clear(MCWindow& target, const MCRect& rect, uint8_t color)
{
    if (!IsTarget(target))
    {
        DrawNow(target, MCKind::Clear, false, [&](MCRenderer& cpu) { cpu.Clear(target, rect, color); });
        return;
    }

    Record(MCKind::Clear, Recorded{RecordedClear{rect, color}, rect.Y0, rect.Y1},
           [&](MCRenderer& cpu) { cpu.Clear(target, rect, color); });
}

void MCBandRecorder::AlphaBlit(MCWindow& target, const MCAlphaBlitCommand& command)
{
    if (!IsTarget(target) || ReadsTarget(command.Sprite))
    {
        DrawNow(target, MCKind::AlphaBlit, ReadsTarget(command.Sprite),
                [&](MCRenderer& cpu) { cpu.AlphaBlit(target, command); });
        return;
    }

    // The sprite's pixels copied: its caller may draw into them again before the band does.
    const size_t picture = TakePicture(command.Sprite.size());
    std::ranges::copy(command.Sprite, _Pictures[picture].begin());
    Record(MCKind::AlphaBlit,
           Recorded{RecordedSprite{command, picture, command.Sprite.size()}, command.Top,
                    command.Top + RowsWritten(command) - 1},
           [&](MCRenderer& cpu) { cpu.AlphaBlit(target, command); });
}

void MCBandRecorder::ShapeBlit(MCWindow& target, const MCShapeBlitCommand& command)
{
    // Port-only: sun shadows are drawn by the hardware renderer alone (the software renderer draws none).
    const bool reads = ReadsTarget(command.ShapeTable) || ReadsTarget(command.Table);

    if (!IsTarget(target) || DrawingSunShadow() || reads)
    {
        DrawNow(target, MCKind::ShapeBlit, reads, [&](MCRenderer& cpu) { cpu.ShapeBlit(target, command); });
        return;
    }

    // The shape filled into a picture of the recorder's now (MCSoftwareRenderer::ShapeBlit's own), then blended by
    // the bands.
    const size_t size = static_cast<size_t>(command.Width) * static_cast<size_t>(command.Height);
    const size_t picture = TakePicture(size);
    MCSoftwareRenderer::FillShapeBlit(command, std::span<uint8_t>(_Pictures[picture]).first(size));
    MCAlphaBlitCommand blit = command.Blit;
    blit.Sprite = {};
    Record(MCKind::ShapeBlit, Recorded{RecordedSprite{blit, picture, size}, blit.Top, blit.Top + RowsWritten(blit) - 1},
           [&](MCRenderer& cpu) { cpu.ShapeBlit(target, command); });
}

void MCBandRecorder::Write(MCWindow& target, int32_t x, int32_t y, std::span<const uint8_t> pixels)
{
    if (!IsTarget(target) || ReadsTarget(pixels))
    {
        DrawNow(target, MCKind::Write, ReadsTarget(pixels), [&](MCRenderer& cpu) { cpu.Write(target, x, y, pixels); });
        return;
    }

    const size_t first = _Rows.size();
    _Rows.insert(_Rows.end(), pixels.begin(), pixels.end());
    Record(MCKind::Write, Recorded{RecordedRow{x, y, first, pixels.size()}, y, y},
           [&](MCRenderer& cpu) { cpu.Write(target, x, y, pixels); });
}

void MCBandRecorder::Shape(MCWindow& target, const MCShapeCommand& command)
{
    // Port-only: sun shadows are drawn by the hardware renderer alone (the software renderer draws none). A shape from
    // a table that isn't registered is drawn now: its owner says nothing before it goes.
    const bool reads = ReadsTarget(command.ShapeTable) || ReadsTarget(command.Table);

    if (!IsTarget(target) || DrawingSunShadow() || reads || !Registered(command.ShapeTable))
    {
        DrawNow(target, MCKind::Shape, reads, [&](MCRenderer& cpu) { cpu.Shape(target, command); });
        return;
    }

    RecordedShape shape{command};

    if (command.Table.has_value())
    {
        shape.Table = CopyTable(*command.Table);
    }

    Record(MCKind::Shape, Recorded{std::move(shape), command.Top, command.Top + command.Rows - 1},
           [&](MCRenderer& cpu) { cpu.Shape(target, command); });
}

void MCBandRecorder::DrawBand(MCWindow& target, int32_t top, int32_t bottom) const
{
    MCRenderer& cpu = Cpu();

    for (const Recorded& recorded : _Draws)
    {
        if (recorded.Bottom < top || recorded.Top > bottom)
        {
            continue;
        }

        std::visit(
            [&]<typename Draw>(const Draw& draw)
            {
                if constexpr (std::is_same_v<Draw, RecordedShape>)
                {
                    MCShapeCommand cut = ShapeOf(draw);

                    if (CutRows(cut, top, bottom))
                    {
                        cpu.Shape(target, cut);
                    }
                }
                else if constexpr (std::is_same_v<Draw, RecordedSprite>)
                {
                    MCAlphaBlitCommand cut = SpriteOf(draw);

                    if (CutRows(cut, top, bottom))
                    {
                        cpu.AlphaBlit(target, cut);
                    }
                }
                else if constexpr (std::is_same_v<Draw, RecordedClear>)
                {
                    const MCRect rect{draw.Rect.X0, std::max(draw.Rect.Y0, top), draw.Rect.X1,
                                      std::min(draw.Rect.Y1, bottom)};
                    cpu.Clear(target, rect, draw.Color);
                }
                else
                {
                    const std::span<const uint8_t> pixels =
                        std::span<const uint8_t>(_Rows).subspan(draw.First, draw.Count);
                    cpu.Write(target, draw.X, draw.Y, pixels);
                }
            },
            recorded.Draw);
    }
}

void MCBandRecorder::DrawBands(MCWindow& target)
{
    MCWorkers& workers = MCWorkers::Shared();
    const int32_t rows = target.YMax + 1;
    const size_t bands =
        Bands != 0 ? std::min(Bands, static_cast<size_t>(rows)) : MCDrawBands::BandsFor(rows, workers.Helpers() + 1);

    // The software renderer's sun shadow test sees the draws as recorded (none recorded were a shadow's), not the
    // scope the run happens to be made in.
    const MCRenderer::NoSunShadowScope recorded;
    MCFrameLog::Scope part("draw.bands");
    const bool fail = std::exchange(FailNext, false);
    workers.Run(bands,
                [&](size_t band)
                {
                    if (fail && band == 0)
                    {
                        throw std::runtime_error("a run made to fail for a test (MCDrawBands::FailNextRun)");
                    }

                    const auto top = static_cast<int32_t>(static_cast<int64_t>(rows) * static_cast<int64_t>(band) /
                                                          static_cast<int64_t>(bands));
                    const auto end = static_cast<int32_t>(static_cast<int64_t>(rows) * static_cast<int64_t>(band + 1) /
                                                          static_cast<int64_t>(bands));
                    DrawBand(target, top, end - 1);
                });
    ++Counts.Runs;
    Counts.Bands += bands;
}

void MCBandRecorder::Run() noexcept
{
    if (_Draws.empty())
    {
        return;
    }

    try
    {
        RunBands();
    }
    catch (const std::exception& error)
    {
        ++Counts.Failed;
        SDL_Log("MCDrawBands: drawing %zu recorded draws in bands failed: %s", _Draws.size(), error.what());
    }
    catch (...)
    {
        ++Counts.Failed;
        SDL_Log("MCDrawBands: drawing %zu recorded draws in bands failed (not a standard exception)", _Draws.size());
    }

    ForgetDraws();
}

void MCBandRecorder::RunBands()
{
    if (_Checked == nullptr)
    {
        DrawBands(*_Target);
    }
    else
    {
        // The bands draw into the copy of the target as it was before what was recorded, which the one thread drew
        // into the target meanwhile.
        MCWindow copy;
        copy.Pixels = std::shared_ptr<uint8_t[]>(std::shared_ptr<void>(), _Checked->data());
        copy.XMax = _Target->XMax;
        copy.YMax = _Target->YMax;
        DrawBands(copy);
        ++Counts.Checked;

        if (const auto [band, one] = std::ranges::mismatch(*_Checked, _Pixels); band != _Checked->end())
        {
            ++Counts.Differed;
            const auto at = static_cast<int32_t>(band - _Checked->begin());
            const int32_t width = _Target->XMax + 1;
            SDL_Log("MCDrawBands: the bands drew pixel (%d, %d) %d where one thread drew %d, after %zu draws",
                    at % width, at / width, *band, *one, _Draws.size());
            std::ranges::copy(_Pixels, _Checked->begin());
        }
    }
}

MCDrawBands::MCDrawBands(const std::shared_ptr<MCWindow>& target)
{
    static const bool oneThread = std::getenv(OneThreadSwitch) != nullptr;
    MCBandRecorder& recorder = Recorder();

    if (target == nullptr || target->View.has_value() || target->Pixels == nullptr || recorder.Recording() ||
        !MCRenderer::OpPlane(*target).empty())
    {
        return;
    }

    // A test's band count records on one thread too.
    if (MCBandRecorder::Bands == 0 && (oneThread || MCWorkers::Shared().Helpers() == 0))
    {
        return;
    }

    // A frame surface the GPU draws (alone, mirrored or kept) isn't the software renderer's to split.
    if (MCRenderer::GpuDrawing() != MCGpuDrawing::Off && MCRenderer::FrameSurfaceOf(*target) != nullptr)
    {
        return;
    }

    recorder.Start(target);
    _Recording = true;
    ++MCBandRecorder::Counts.Recorders;
}

MCDrawBands::~MCDrawBands()
{
    if (_Recording)
    {
        Recorder().Stop();
    }
}

MCRenderer* MCDrawBands::Taking(const MCWindow& /*window*/)
{
    MCBandRecorder& recorder = Recorder();
    return recorder.Recording() ? &recorder : nullptr;
}

void MCDrawBands::DataChanged()
{
    if (MCBandRecorder& recorder = Recorder(); recorder.Recording())
    {
        if (MCBandRecorder::Counts.Changed++ == 0)
        {
            SDL_Log("MCDrawBands: data a draw reads changed or went while the world's draws were recorded");
        }

        recorder.Run();
    }
}

void MCDrawBands::BeforeChange()
{
    DataChanged();
}

void MCDrawBands::BeforeRead(std::span<const uint8_t> bytes)
{
    if (MCBandRecorder& recorder = Recorder(); recorder.Recording() && recorder.ReadsTarget(bytes))
    {
        ++MCBandRecorder::Counts.Reads;
        recorder.Run();
    }
}

const MCDrawBands::MCCounts& MCDrawBands::Counts()
{
    return MCBandRecorder::Counts;
}

void MCDrawBands::ResetCounts()
{
    MCBandRecorder::Counts = {};
}

std::string_view MCDrawBands::KindName(MCKind kind)
{
    static constexpr std::array<std::string_view, static_cast<size_t>(MCKind::Count)> Names{
        "Clear",     "Hash", "Translate", "Copy",    "AlphaBlit", "ShapeBlit", "Write",     "Noise", "Pixel", "Shape",
        "FastShape", "Tile", "Polygon",   "MapQuad", "Line",      "Ellipse",   "StatusBar", "Glyph", "Other"};
    return Names[static_cast<size_t>(kind)];
}

void MCDrawBands::CheckBands(bool on)
{
    MCBandRecorder::Checking = on;
}

void MCDrawBands::FailNextRun()
{
    MCBandRecorder::FailNext = true;
}

void MCDrawBands::SetBands(size_t bands)
{
    MCBandRecorder::Bands = bands;
}

size_t MCDrawBands::BandsFor(int32_t rows, size_t threads)
{
    const size_t most = static_cast<size_t>(std::max(rows / LeastBandRows, 1));
    return std::clamp(threads * BandsAThread, size_t{1}, most);
}
