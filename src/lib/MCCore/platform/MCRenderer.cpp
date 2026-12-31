#include "stdafx.h"
#include "platform/MCRenderer.h"
#include "platform/MCDrawReach.h"
#include "platform/MCDrawRecorder.h"
#include "platform/MCKeptScreen.h"
#include "platform/MCNeverDestroyed.h"
#include "platform/MCSavedUnder.h"
#include "platform/MCShapeColumns.h"
#include "platform/MCSoftwareRenderer.h"
#include "platform/MCWindowShade.h"
#include "shaders/draws.hlsli"
#include "vfx/MCVfxView.h"
// xxHash, header-only: its functions inline in this file alone (the op tables' rows).
#define XXH_INLINE_ALL
#include "xxhash.h"

namespace
{
    /// <summary>The hardware renderer (the Vulkan presenter's) and who draws the frame surfaces.</summary>
    std::weak_ptr<MCRenderer> HardwareRenderer;
    MCGpuDrawing Drawing = MCGpuDrawing::Off;
    std::optional<MCGpuDrawing> Requested;

    /// <summary>Calls <paramref name="visit"/> with every renderer there is.</summary>
    template <typename Visit> void ForEachRenderer(Visit visit)
    {
        visit(static_cast<MCRenderer&>(MCSoftwareRenderer::Instance()));

        if (const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock())
        {
            visit(*hardware);
        }
    }

    /// <summary>The address of a window's pixels (none for a window without them).</summary>
    MCAddressKey PixelsOf(const MCWindow& window)
    {
        return window.Pixels != nullptr ? MCAddressKey::Of(window.Pixels[0]) : MCAddressKey();
    }

    // The registries are never destroyed: the display and the view windows (globals, and objects on the game's heaps)
    // remove themselves from them as they go, which can be during the exit's static destruction.

    /// <summary>A frame surface, and whether its memory is kept drawn too.</summary>
    struct FrameSurface
    {
        std::weak_ptr<MCWindow> Window;
        /// <summary>The window's address, to find it by after it has gone.</summary>
        MCAddressKey Key;
        bool Kept;
    };

    /// <summary>The frame surfaces.</summary>
    std::vector<FrameSurface>& FrameSurfaces()
    {
        static MCNeverDestroyed<std::vector<FrameSurface>> surfaces;
        return *surfaces;
    }

    /// <summary>The frame surface <paramref name="window"/> is (or lies over the pixels of), and its window.</summary>
    struct FoundSurface
    {
        std::shared_ptr<MCWindow> Window;
        bool Kept = false;
    };

    FoundSurface FrameSurfaceEntry(const MCWindow& window)
    {
        const MCAddressKey key = MCAddressKey::Of(window);
        const MCAddressKey pixels = PixelsOf(window);

        for (const FrameSurface& surface : FrameSurfaces())
        {
            std::shared_ptr<MCWindow> held = surface.Window.lock();

            if (held != nullptr && (surface.Key == key || (pixels && pixels == PixelsOf(*held))))
            {
                return FoundSurface{std::move(held), surface.Kept};
            }
        }

        return {};
    }

    /// <summary>The underlays set (see <see cref="MCRenderer::SetUnderlay"/>).</summary>
    std::vector<MCUnderlay>& UnderlayList()
    {
        static MCNeverDestroyed<std::vector<MCUnderlay>> underlays;
        return *underlays;
    }

    /// <summary>A window with an op plane: the window and its pixels (when it was set), and the plane.</summary>
    struct OpPlaneEntry
    {
        MCAddressKey Window;
        MCAddressKey Pixels;
        std::weak_ptr<std::vector<uint8_t>> Ops;
    };

    /// <summary>The windows with an op plane, and their planes.</summary>
    std::vector<OpPlaneEntry>& OpPlanes()
    {
        static MCNeverDestroyed<std::vector<OpPlaneEntry>> planes;
        return *planes;
    }

    /// <summary>The op tables, and their bookkeeping.</summary>
    struct OpTableSet
    {
        OpTableSet() { Reset(); }

        void Reset()
        {
            for (int32_t i = 0; i < 256; ++i)
            {
                Rows[i] = static_cast<uint8_t>(i);
            }

            Count = 1;
            ByBytes.clear();
            Composed.clear();
        }

        std::array<uint8_t, 256 * 256> Rows{};
        int32_t Count = 1;
        /// <summary>
        /// The rows by their bytes' hash: a table's row is the same wherever it lies (a draw kept to be made later reads a
        /// copy of its own), and a table changed in place takes another.
        /// </summary>
        std::unordered_map<uint64_t, uint8_t> ByBytes;
        /// <summary>first << 8 | second → their composition.</summary>
        std::unordered_map<uint16_t, uint8_t> Composed;
    };

    OpTableSet& Tables()
    {
        static MCNeverDestroyed<OpTableSet> tables;
        return *tables;
    }
}

namespace
{
    /// <summary>
    /// The renderer of a view: each command, already clipped to the view's window and scissor by the front end, is
    /// moved by the view's origin and drawn on its target by the target's renderer.
    /// </summary>
    class MCViewRenderer final : public MCRenderer
    {
    public:
        /// <summary>Draws into <paramref name="view"/> until the next call.</summary>
        MCViewRenderer& Bind(const MCView& view)
        {
            SDL_assert(view.Target != nullptr && !view.Target->View.has_value());
            _Target = view.Target != nullptr ? *view.Target : Unbound();
            _KeyTransparent = view.KeyTransparent;
            _X = view.OriginX;
            _Y = view.OriginY;
            return *this;
        }

        void Clear(MCWindow&, const MCRect& rect, uint8_t color) override
        {
            if (!Drops(color))
            {
                Target().Clear(Window(), Move(rect), color);
            }
        }

        void Hash(MCWindow&, const MCRect& rect, uint8_t color) override
        {
            if (!Drops(color))
            {
                Target().Hash(Window(), Move(rect), color);
            }
        }

        void Translate(MCWindow&, const MCRect& rect, MCColorTable table) override
        {
            Target().Translate(Window(), Move(rect), table);
        }

        void Copy(MCWindow&, const MCCopyCommand& command) override
        {
            // A view has no pixels to copy from.
            SDL_assert(!command.Source.get().View.has_value());

            if (command.Source.get().View.has_value())
            {
                return;
            }

            MCCopyCommand moved = command;
            moved.X += _X;
            moved.Y += _Y;

            if (_KeyTransparent && !moved.ColorKey)
            {
                moved.ColorKey = true;
                moved.Key = 0xff;
            }

            Target().Copy(Window(), moved);
        }

        void AlphaBlit(MCWindow&, const MCAlphaBlitCommand& command) override
        {
            Target().AlphaBlit(Window(), Move(command));
        }

        void ShapeBlit(MCWindow&, const MCShapeBlitCommand& command) override
        {
            MCShapeBlitCommand moved = command;
            moved.Blit = Move(command.Blit);
            Target().ShapeBlit(Window(), moved);
        }

        void Write(MCWindow&, int32_t x, int32_t y, std::span<const uint8_t> pixels) override
        {
            if (!_KeyTransparent)
            {
                Target().Write(Window(), x + _X, y + _Y, pixels);
                return;
            }

            // The runs between the key pixels.
            const auto count = static_cast<int32_t>(pixels.size());
            int32_t start = 0;

            while (start < count)
            {
                while (start < count && pixels[start] == 0xff)
                {
                    ++start;
                }

                int32_t end = start;

                while (end < count && pixels[end] != 0xff)
                {
                    ++end;
                }

                if (end > start)
                {
                    Target().Write(Window(), x + start + _X, y + _Y,
                                   pixels.subspan(static_cast<size_t>(start), static_cast<size_t>(end - start)));
                }

                start = end;
            }
        }

        void Pixel(MCWindow&, int32_t x, int32_t y, uint8_t color) override
        {
            if (!Drops(color))
            {
                Target().Pixel(Window(), x + _X, y + _Y, color);
            }
        }

        void Shape(MCWindow&, const MCShapeCommand& command) override
        {
            MCShapeCommand moved = command;
            moved.Top += _Y;
            moved.Left += _X;
            moved.Lo += _X;
            moved.Hi += _X;
            moved.ClipTop += _Y;
            moved.ClipBottom += _Y;
            Target().Shape(Window(), moved);
        }

        void FastShape(MCWindow&, const MCFastShapeCommand& command) override
        {
            MCFastShapeCommand moved = command;
            moved.Top += _Y;
            moved.StartX += _X;
            moved.ClipX0 += _X;
            moved.ClipX1 += _X;
            moved.ClipY0 += _Y;
            moved.ClipY1 += _Y;
            Target().FastShape(Window(), moved);
        }

        void Tile(MCWindow&, const MCTileCommand& command) override
        {
            MCTileCommand moved = command;
            moved.Left += _X;
            moved.Top += _Y;
            moved.Lo += _X;
            moved.Hi += _X;
            Target().Tile(Window(), moved);
        }

        void Polygon(MCWindow&, const MCPolygonCommand& command) override
        {
            MCPolygonCommand moved = command;
            moved.OriginX += _X;
            moved.OriginY += _Y;
            Target().Polygon(Window(), moved);
        }

        void MapQuad(MCWindow&, const MCMapQuadCommand& command) override
        {
            MCMapQuadCommand moved = command;

            for (MCMapQuadVertex& corner : moved.Corners)
            {
                corner.X += _X;
                corner.Y += _Y;
            }

            moved.Clip = Move(command.Clip);
            Target().MapQuad(Window(), moved);
        }

        void Line(MCWindow&, const MCLineCommand& command) override
        {
            if (!command.Table.has_value() && Drops(command.Color))
            {
                return;
            }

            MCLineCommand moved = command;
            moved.X += _X;
            moved.Y += _Y;
            Target().Line(Window(), moved);
        }

        void Ellipse(MCWindow&, const MCEllipseCommand& command) override
        {
            if (!command.Alpha && Drops(command.Color))
            {
                return;
            }

            MCEllipseCommand moved = command;
            moved.CenterX += _X;
            moved.CenterY += _Y;
            moved.Clip = Move(command.Clip);
            Target().Ellipse(Window(), moved);
        }

        void StatusBar(MCWindow&, const MCStatusBarCommand& command) override
        {
            MCStatusBarCommand moved = command;
            moved.Box = Move(command.Box);
            moved.FrameTop += _Y;
            moved.FrameBottom += _Y;
            Target().StatusBar(Window(), moved);
        }

        void Shadow(MCWindow&, const MCShadowCommand& command) override
        {
            MCShadowCommand moved = command;
            moved.X0 += static_cast<float>(_X);
            moved.Y0 += static_cast<float>(_Y);
            moved.X1 += static_cast<float>(_X);
            moved.Y1 += static_cast<float>(_Y);
            Target().Shadow(Window(), moved);
        }

        void Particle(MCWindow&, const MCParticleCommand& command) override
        {
            Target().Particle(Window(), Move(command));
        }

        void Particles(MCWindow&, std::span<const MCParticleCommand> commands) override
        {
            std::vector<MCParticleCommand> moved;
            moved.reserve(commands.size());
            std::ranges::transform(commands, std::back_inserter(moved),
                                   [this](const MCParticleCommand& command) { return Move(command); });
            Target().Particles(Window(), moved);
        }

        void Glyph(MCWindow&, const MCGlyphCommand& command) override
        {
            MCGlyphCommand moved = command;
            moved.X += _X;
            moved.Y += _Y;
            Target().Glyph(Window(), moved);
        }

    protected:
        void OnAlphaTableChanged() override {}

    private:
        /// <summary>The view's target, for the command being handed on.</summary>
        MCWindow& Window() const { return _Target.get(); }

        /// <summary>The target while no view is bound (never drawn into: a view is bound before every command).</summary>
        static MCWindow& Unbound()
        {
            static MCWindow none{};
            return none;
        }

        MCRenderer& Target() const { return MCRenderer::For(Window()); }

        MCRect Move(const MCRect& rect) const { return MCRect{rect.X0 + _X, rect.Y0 + _Y, rect.X1 + _X, rect.Y1 + _Y}; }

        /// <summary><paramref name="blit"/> moved by the view's origin: where it writes and the rectangle it keeps to.</summary>
        MCAlphaBlitCommand Move(const MCAlphaBlitCommand& blit) const
        {
            MCAlphaBlitCommand moved = blit;
            moved.Left += _X;
            moved.Top += _Y;
            moved.Clip = Move(blit.Clip);
            return moved;
        }

        /// <summary><paramref name="particle"/> moved by the view's origin.</summary>
        MCParticleCommand Move(const MCParticleCommand& particle) const
        {
            MCParticleCommand moved = particle;
            moved.X0 += static_cast<float>(_X);
            moved.Y0 += static_cast<float>(_Y);
            moved.X1 += static_cast<float>(_X);
            moved.Y1 += static_cast<float>(_Y);
            return moved;
        }

        /// <summary>Whether a write of <paramref name="color"/> draws nothing (0xff in a colour-keyed view).</summary>
        bool Drops(uint8_t color) const { return _KeyTransparent && color == 0xff; }

        /// <summary>The bound view's target, origin and key (for the one command being handed on).</summary>
        std::reference_wrapper<MCWindow> _Target{Unbound()};
        bool _KeyTransparent = false;
        int32_t _X = 0;
        int32_t _Y = 0;
    };

    std::shared_ptr<MCChangedCells> WatchOf(const MCWindow& window);

    /// <summary>
    /// Port-only (Redux HD): the software renderer of a window whose draws save what they cover (MCRenderer::SaveUnder):
    /// each command first saves the cells it can reach (a box round what it writes, a pixel or a run at a time for
    /// lines and ellipses), then is drawn by the software renderer. Of a window whose changes are watched
    /// (MCRenderer::WatchChanges), it marks them instead.
    /// </summary>
    class MCSavingRenderer final : public MCRenderer
    {
    public:
        /// <summary>
        /// Saves into <paramref name="under"/> while it lives and is its target's saver (each command checks: a renderer
        /// kept past its saver, or past its moving to another window, saves nothing), then hands each command to
        /// <paramref name="next"/> (what MCRenderer::For gives the window otherwise), until the next call.
        /// </summary>
        MCSavingRenderer& Bind(std::weak_ptr<MCSavedUnder> under, MCRenderer& next)
        {
            _Under = std::move(under);
            _Next = &next;
            return *this;
        }

        /// <summary>
        /// Marks each command's cells in <paramref name="changes"/> while it lives and is its target's watch, then hands
        /// the command to <paramref name="next"/>.
        /// </summary>
        MCSavingRenderer& Bind(std::weak_ptr<MCChangedCells> changes, MCRenderer& next)
        {
            _Changes = std::move(changes);
            _Next = &next;
            return *this;
        }

        void Clear(MCWindow& target, const MCRect& rect, uint8_t color) override
        {
            Save(target, rect);
            _Next->Clear(target, rect, color);
        }

        void Hash(MCWindow& target, const MCRect& rect, uint8_t color) override
        {
            Save(target, rect);
            _Next->Hash(target, rect, color);
        }

        void Translate(MCWindow& target, const MCRect& rect, MCColorTable table) override
        {
            Save(target, rect);
            _Next->Translate(target, rect, table);
        }

        void Copy(MCWindow& target, const MCCopyCommand& command) override
        {
            Save(target, MCReachOf(command));
            _Next->Copy(target, command);
        }

        void AlphaBlit(MCWindow& target, const MCAlphaBlitCommand& command) override
        {
            Save(target, MCReachOf(command));
            _Next->AlphaBlit(target, command);
        }

        void ShapeBlit(MCWindow& target, const MCShapeBlitCommand& command) override
        {
            Save(target, MCReachOf(command));
            _Next->ShapeBlit(target, command);
        }

        void Write(MCWindow& target, int32_t x, int32_t y, std::span<const uint8_t> pixels) override
        {
            Save(target, MCRect{x, y, x + static_cast<int32_t>(pixels.size()) - 1, y});
            _Next->Write(target, x, y, pixels);
        }

        void Noise(MCWindow& target, int32_t x, int32_t y, std::span<const uint8_t> pixels) override
        {
            Save(target, MCRect{x, y, x + static_cast<int32_t>(pixels.size()) - 1, y});
            _Next->Noise(target, x, y, pixels);
        }

        void Pixel(MCWindow& target, int32_t x, int32_t y, uint8_t color) override
        {
            Save(target, MCRect{x, y, x, y});
            _Next->Pixel(target, x, y, color);
        }

        void Shape(MCWindow& target, const MCShapeCommand& command) override
        {
            Save(target, MCReachOf(command));
            _Next->Shape(target, command);
        }

        void FastShape(MCWindow& target, const MCFastShapeCommand& command) override
        {
            Save(target, MCReachOf(command));
            _Next->FastShape(target, command);
        }

        void Tile(MCWindow& target, const MCTileCommand& command) override
        {
            Save(target, MCReachOf(command));
            _Next->Tile(target, command);
        }

        void Polygon(MCWindow& target, const MCPolygonCommand& command) override
        {
            Save(target, MCReachOf(command));
            _Next->Polygon(target, command);
        }

        void MapQuad(MCWindow& target, const MCMapQuadCommand& command) override
        {
            Save(target, MCReachOf(command));
            _Next->MapQuad(target, command);
        }

        void Line(MCWindow& target, const MCLineCommand& command) override
        {
            _Boxes.clear();
            MCLinePixels(command, [&](int32_t x, int32_t y) { _Boxes.push_back(MCWidened(MCRect{x, y, x, y})); });
            SaveAll(target, _Boxes);
            _Next->Line(target, command);
        }

        void Ellipse(MCWindow& target, const MCEllipseCommand& command) override
        {
            _Boxes.clear();
            MCEllipseRuns(command, [&](int32_t y, int32_t x0, int32_t x1)
                          { _Boxes.push_back(MCWidened(MCRect{x0, y, x1, y})); });
            SaveAll(target, _Boxes);
            _Next->Ellipse(target, command);
        }

        void StatusBar(MCWindow& target, const MCStatusBarCommand& command) override
        {
            Save(target, command.Box);
            _Next->StatusBar(target, command);
        }

        void Glyph(MCWindow& target, const MCGlyphCommand& command) override
        {
            Save(target, MCReachOf(command));
            _Next->Glyph(target, command);
        }

        // The software renderer draws no shadows or particles (the hardware renderer's alone): nothing to save.
        void Shadow(MCWindow& target, const MCShadowCommand& command) override { _Next->Shadow(target, command); }

        void Particle(MCWindow& target, const MCParticleCommand& command) override { _Next->Particle(target, command); }

        void Particles(MCWindow& target, std::span<const MCParticleCommand> commands) override
        {
            _Next->Particles(target, commands);
        }

    protected:
        void OnAlphaTableChanged() override {}

    private:
        void Save(const MCWindow& target, const MCRect& box) const
        {
            if (!MCIsEmpty(box))
            {
                const MCRect widened = MCWidened(box);
                SaveAll(target, std::span<const MCRect>(&widened, 1));
            }
        }

        /// <summary>
        /// Saves <paramref name="boxes"/> together, if the saver lives and is still the target's; marks them, if the
        /// watch is.
        /// </summary>
        void SaveAll(const MCWindow& target, std::span<const MCRect> boxes) const
        {
            if (const std::shared_ptr<MCChangedCells> changes = _Changes.lock();
                changes != nullptr && WatchOf(target) == changes)
            {
                if (changes->Is(target.XMax + 1, target.YMax + 1))
                {
                    std::ranges::for_each(boxes, [&changes](const MCRect& box) { changes->Mark(box); });
                }
                else
                {
                    // A window over the same pixels laid out otherwise: its boxes aren't the watched one's.
                    changes->MarkAll();
                }
            }

            if (const std::shared_ptr<MCSavedUnder> under = _Under.lock();
                under != nullptr && MCRenderer::SavesUnder(target, *under))
            {
                under->Save(target, boxes);
            }
        }

        std::weak_ptr<MCSavedUnder> _Under;
        std::weak_ptr<MCChangedCells> _Changes;
        MCRenderer* _Next = nullptr;
        /// <summary>A line's pixels or an ellipse's runs, saved together.</summary>
        std::vector<MCRect> _Boxes;
    };

    /// <summary>A window whose software draws save what they cover (MCRenderer::SaveUnder), and its saver.</summary>
    struct MCSaverOf
    {
        const MCWindow* Window = nullptr;
        /// <summary>The saver, read while <c>Held</c> hasn't expired (savers and draws live on the game thread).</summary>
        MCSavedUnder* Under = nullptr;
        std::weak_ptr<MCSavedUnder> Held;

        bool Live() const { return !Held.expired(); }
    };

    std::vector<MCSaverOf>& SavedUnders()
    {
        static MCNeverDestroyed<std::vector<MCSaverOf>> savers;
        return *savers;
    }

    /// <summary>The live saver of <paramref name="window"/>, if any.</summary>
    const MCSaverOf* SaverOf(const MCWindow& window)
    {
        for (const MCSaverOf& saver : SavedUnders())
        {
            if (saver.Window == &window)
            {
                return saver.Live() ? &saver : nullptr;
            }
        }

        return nullptr;
    }

    /// <summary>
    /// A window whose software draws mark the cells they reach (MCRenderer::WatchChanges), its pixels (when it was
    /// watched: any window over them is it, as its op plane is found) and its marks.
    /// </summary>
    struct MCWatchOf
    {
        MCAddressKey Window;
        MCAddressKey Pixels;
        std::weak_ptr<MCChangedCells> Changes;
    };

    std::vector<MCWatchOf>& Watches()
    {
        static MCNeverDestroyed<std::vector<MCWatchOf>> watches;
        return *watches;
    }

    /// <summary>The marks of <paramref name="window"/>'s draws, if they're watched.</summary>
    std::shared_ptr<MCChangedCells> WatchOf(const MCWindow& window)
    {
        const MCAddressKey key = MCAddressKey::Of(window);
        const MCAddressKey pixels = PixelsOf(window);
        const auto found = std::ranges::find_if(Watches(), [&](const MCWatchOf& watch)
                                                { return watch.Window == key || (pixels && watch.Pixels == pixels); });
        return found != Watches().end() ? found->Changes.lock() : nullptr;
    }

    /// <summary>Mirror mode's renderer of the frame surfaces: each command goes to the hardware renderer, then the
    /// software one.</summary>
    class MCMirrorRenderer final : public MCRenderer
    {
    public:
        void Clear(MCWindow& target, const MCRect& rect, uint8_t color) override
        {
            Gpu().Clear(target, rect, color);
            Cpu().Clear(target, rect, color);
        }

        void Hash(MCWindow& target, const MCRect& rect, uint8_t color) override
        {
            Gpu().Hash(target, rect, color);
            Cpu().Hash(target, rect, color);
        }

        void Translate(MCWindow& target, const MCRect& rect, MCColorTable table) override
        {
            Gpu().Translate(target, rect, table);
            Cpu().Translate(target, rect, table);
        }

        void Copy(MCWindow& target, const MCCopyCommand& command) override
        {
            Gpu().Copy(target, command);
            Cpu().Copy(target, command);
        }

        void AlphaBlit(MCWindow& target, const MCAlphaBlitCommand& command) override
        {
            Gpu().AlphaBlit(target, command);
            Cpu().AlphaBlit(target, command);
        }

        void ShapeBlit(MCWindow& target, const MCShapeBlitCommand& command) override
        {
            Gpu().ShapeBlit(target, command);
            Cpu().ShapeBlit(target, command);
        }

        void Write(MCWindow& target, int32_t x, int32_t y, std::span<const uint8_t> pixels) override
        {
            Gpu().Write(target, x, y, pixels);
            Cpu().Write(target, x, y, pixels);
        }

        void Pixel(MCWindow& target, int32_t x, int32_t y, uint8_t color) override
        {
            Gpu().Pixel(target, x, y, color);
            Cpu().Pixel(target, x, y, color);
        }

        void Shape(MCWindow& target, const MCShapeCommand& command) override
        {
            Gpu().Shape(target, command);
            Cpu().Shape(target, command);
        }

        void FastShape(MCWindow& target, const MCFastShapeCommand& command) override
        {
            Gpu().FastShape(target, command);
            Cpu().FastShape(target, command);
        }

        void Tile(MCWindow& target, const MCTileCommand& command) override
        {
            Gpu().Tile(target, command);
            Cpu().Tile(target, command);
        }

        void Polygon(MCWindow& target, const MCPolygonCommand& command) override
        {
            Gpu().Polygon(target, command);
            Cpu().Polygon(target, command);
        }

        void MapQuad(MCWindow& target, const MCMapQuadCommand& command) override
        {
            Gpu().MapQuad(target, command);
            Cpu().MapQuad(target, command);
        }

        void Line(MCWindow& target, const MCLineCommand& command) override
        {
            Gpu().Line(target, command);
            Cpu().Line(target, command);
        }

        void Ellipse(MCWindow& target, const MCEllipseCommand& command) override
        {
            Gpu().Ellipse(target, command);
            Cpu().Ellipse(target, command);
        }

        void StatusBar(MCWindow& target, const MCStatusBarCommand& command) override
        {
            Gpu().StatusBar(target, command);
            Cpu().StatusBar(target, command);
        }

        void Glyph(MCWindow& target, const MCGlyphCommand& command) override
        {
            Gpu().Glyph(target, command);
            Cpu().Glyph(target, command);
        }

        // Only the GPU keeps the light a shadow falls in.
        void Shadow(MCWindow& target, const MCShadowCommand& command) override { Gpu().Shadow(target, command); }

        // The GPU draws the layer from its mesh; the software renderer draws the pass's tiles, which still come.
        std::expected<void, std::string> TerrainLayer(MCWindow& target, const MCTerrainFrame& frame) override
        {
            return Gpu().TerrainLayer(target, frame);
        }

        void EndTerrainLayer(MCWindow& target) override { Gpu().EndTerrainLayer(target); }

    protected:
        void OnAlphaTableChanged() override {}

    private:
        // The presenter that set the hardware renderer owns it while commands reach it.
        static MCRenderer& Gpu() { return *HardwareRenderer.lock(); }
        static MCRenderer& Cpu() { return MCSoftwareRenderer::Instance(); }
    };
}

std::expected<void, std::string> MCRenderer::TerrainLayer(MCWindow& /*target*/, const MCTerrainFrame& /*frame*/)
{
    return std::unexpected("this renderer draws no terrain layer");
}

void MCRenderer::EndTerrainLayer(MCWindow& /*target*/)
{
}

std::expected<void, std::string> MCRenderer::PrepareTerrain(const MCTerrainMesh& /*mesh*/)
{
    return {};
}

size_t MCRenderer::PrepareHdPictures(std::span<const std::shared_ptr<const MCHdArt::Frame>> /*frames*/)
{
    return 0;
}

void MCRenderer::MakeRoom()
{
}

void MCRenderer::Shadow(MCWindow& /*target*/, const MCShadowCommand& /*command*/)
{
}

void MCRenderer::Particle(MCWindow& /*target*/, const MCParticleCommand& /*command*/)
{
}

void MCRenderer::Particles(MCWindow& target, std::span<const MCParticleCommand> commands)
{
    for (const MCParticleCommand& command : commands)
    {
        Particle(target, command);
    }
}

MCRenderer& MCRenderer::For(const MCWindow& window)
{
    if (window.View.has_value())
    {
        static MCViewRenderer viewRenderer;
        return viewRenderer.Bind(*window.View);
    }

    if (Drawing != MCGpuDrawing::Off)
    {
        if (const FoundSurface surface = FrameSurfaceEntry(window); surface.Window != nullptr)
        {
            // A kept surface's memory is read by the game, so the software renderer draws it as well. The presenter
            // that set the hardware renderer owns it while commands reach it.
            if (const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock(); hardware != nullptr)
            {
                static MCMirrorRenderer mirror;
                return Drawing == MCGpuDrawing::Mirror || surface.Kept ? static_cast<MCRenderer&>(mirror) : *hardware;
            }
        }
    }

    // Port-only (Redux HD): the screen's and the world's draws, held back to the end of their drawing
    // (platform/MCKeptScreen.h, platform/MCKeptWorld.h).
    if (const MCOptionalRef<MCRenderer> recorder = MCDrawRecorder::Taking(window); recorder.has_value())
    {
        return *recorder;
    }

    // The software renderer draws into the picture's memory: its texture is no longer what the GPU holds.
    if (const std::shared_ptr<MCTexture> texture = window.Texture.lock(); texture != nullptr)
    {
        texture->Dirty = true;

        if (texture->CpuStale)
        {
            NoteStale("a draw into a stream texture whose pixels went to the GPU alone");
        }
    }

    // Port-only (Redux HD): a window whose draws save what they cover (the kept ground's world surface).
    if (const MCSaverOf* saver = SaverOf(window); saver != nullptr && !saver->Under->On)
    {
        saver->Under->DrawnUnseen();
    }
    else if (saver != nullptr)
    {
        static MCSavingRenderer saving;
        return saving.Bind(saver->Held, MCSoftwareRenderer::Instance());
    }
    else if (const std::shared_ptr<MCChangedCells> changes = WatchOf(window); changes != nullptr)
    {
        // (A renderer of its own: a saver's kept by its caller stays the saver's.)
        static MCSavingRenderer marking;
        return marking.Bind(std::weak_ptr<MCChangedCells>(changes), MCSoftwareRenderer::Instance());
    }

    return MCSoftwareRenderer::Instance();
}

void MCRenderer::SaveUnder(const MCWindow& window, const std::shared_ptr<MCSavedUnder>& under)
{
    // One saver a window and one window a saver (a saver moved to another window stops saving for the last one).
    std::vector<MCSaverOf>& savers = SavedUnders();
    std::erase_if(savers, [&](const MCSaverOf& saver)
                  { return saver.Window == &window || !saver.Live() || saver.Under == under.get(); });

    if (under != nullptr)
    {
        savers.push_back(MCSaverOf{.Window = &window, .Under = under.get(), .Held = under});
    }
}

bool MCRenderer::SavesUnder(const MCWindow& window, const MCSavedUnder& under)
{
    const MCSaverOf* saver = SaverOf(window);
    return saver != nullptr && saver->Under == &under;
}

std::shared_ptr<MCSavedUnder> MCRenderer::SavedUnderOf(const MCWindow& window)
{
    const MCSaverOf* saver = SaverOf(window);
    return saver != nullptr ? saver->Held.lock() : nullptr;
}

MCOptionalRef<MCChangedCells> MCRenderer::ChangesOf(const MCWindow& window)
{
    if (Drawing != MCGpuDrawing::Off)
    {
        return std::nullopt;
    }

    if (const MCSaverOf* saver = SaverOf(window); saver != nullptr)
    {
        return saver->Under->Changes;
    }

    return MCOptionalOf(WatchOf(window));
}

void MCRenderer::WatchChanges(const MCWindow& window, const std::shared_ptr<MCChangedCells>& changes)
{
    // Port-only: the screen's draws held back mark the changes watched until now.
    BeforeChange();
    const MCAddressKey key = MCAddressKey::Of(window);
    std::erase_if(Watches(), [key](const MCWatchOf& watch) { return watch.Window == key || watch.Changes.expired(); });

    if (changes != nullptr)
    {
        Watches().push_back(MCWatchOf{.Window = key, .Pixels = PixelsOf(window), .Changes = changes});
    }
}

void MCRenderer::Cleared(const MCWindow& window)
{
    if (const MCSaverOf* saver = SaverOf(window); saver != nullptr)
    {
        saver->Under->Cleared();
    }
}

namespace
{
    /// <summary>The textures made and not yet destroyed (each knows its slot).</summary>
    std::vector<std::shared_ptr<MCTexture>>& TextureList()
    {
        static MCNeverDestroyed<std::vector<std::shared_ptr<MCTexture>>> textures;
        return *textures;
    }

    int64_t Unregistered = 0;

    /// <summary>How many <see cref="MCRenderer::ExpectUnregistered"/> scopes are alive.</summary>
    int32_t UnregisteredExpected = 0;

    /// <summary>Whether a <see cref="MCRenderer::GlowScope"/> is drawing a glow.</summary>
    bool GlowDrawn = false;
    /// <summary>Port-only: set while a frame is drawn as a rehearsal (MCRenderer::RehearsalScope).</summary>
    bool RehearsalDrawn = false;

    /// <summary>The in-between a <see cref="MCRenderer::InBetweenScope"/> is drawing, none outside one.</summary>
    std::optional<MCInBetween> InBetweenDrawn;

    /// <summary>Whether a <see cref="MCRenderer::SunShadowScope"/> is drawing a unit's sun shadow.</summary>
    bool SunShadowDrawn = false;

    /// <summary>Whether a <see cref="MCRenderer::StandingTreeScope"/> marks what's made as a standing tree's.</summary>
    bool StandingTreeDrawn = false;

    /// <summary>The turn a <see cref="MCRenderer::TurnScope"/> is drawing by, none outside one.</summary>
    std::optional<MCSpriteTurn> TurnDrawn;

    /// <summary>How far a <see cref="MCRenderer::GroundFillScope"/>'s draws are filled in, none outside one.</summary>
    std::optional<float> GroundFillDrawn;

    /// <summary>Whether a <see cref="MCRenderer::OnGroundScope"/> marks the draws as laid on the ground.</summary>
    bool OnGroundDrawn = false;

    /// <summary>The row a <see cref="MCRenderer::StandingScope"/>'s unit stands on, none outside one.</summary>
    std::optional<float> StandingDrawn;

    /// <summary>How far past their whole pixels a <see cref="MCRenderer::SubPixelScope"/>'s draws lie, none outside one.</summary>
    std::optional<std::array<float, 2>> SubPixelDrawn;

    /// <summary>How much of a <see cref="MCRenderer::FadingScope"/>'s draws has faded, of 255; 0 outside one.</summary>
    uint8_t FadedDrawn = 0;

    /// <summary>A window's pixels as a span (none for a window without them).</summary>
    std::span<uint8_t> WindowPixels(const MCWindow& window)
    {
        return window.Bytes();
    }
}

std::shared_ptr<MCTexture> MCRenderer::CreateTexture(std::span<uint8_t> pixels, int32_t width, int32_t height,
                                                     MCTextureUse use)
{
    auto& texture = TextureList().emplace_back(std::make_shared<MCTexture>());
    texture->Pixels = pixels;
    texture->Width = width;
    texture->Height = height;
    texture->Use = use;
    texture->Slot = TextureList().size() - 1;
    return texture;
}

std::shared_ptr<MCTexture> MCRenderer::CreateTexture(MCWindow& window, MCTextureUse use)
{
    DestroyTexture(window);
    std::shared_ptr<MCTexture> texture = CreateTexture(WindowPixels(window), window.XMax + 1, window.YMax + 1, use);
    window.Texture = texture;
    return texture;
}

void MCRenderer::ResizeTexture(MCTexture& texture, std::span<uint8_t> pixels, int32_t width, int32_t height)
{
    if (texture.Width != width || texture.Height != height)
    {
        if (const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock())
        {
            hardware->OnTextureReleased(texture);
        }

        texture.Width = width;
        texture.Height = height;
    }

    texture.Pixels = pixels;
    texture.Dirty = true;
}

void MCRenderer::ResizeTexture(MCWindow& window)
{
    if (const std::shared_ptr<MCTexture> texture = window.Texture.lock(); texture != nullptr)
    {
        ResizeTexture(*texture, WindowPixels(window), window.XMax + 1, window.YMax + 1);
    }
}

void MCRenderer::DestroyTexture(MCTexture& texture)
{
    if (const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock())
    {
        hardware->OnTextureReleased(texture);
    }

    auto& textures = TextureList();
    const size_t slot = texture.Slot;
    std::swap(textures[slot], textures.back());
    textures[slot]->Slot = slot;
    textures.pop_back();
}

void MCRenderer::DestroyTexture(std::weak_ptr<MCTexture>& texture)
{
    if (const std::shared_ptr<MCTexture> held = texture.lock())
    {
        DestroyTexture(*held);
    }

    texture.reset();
}

void MCRenderer::DestroyTexture(MCWindow& window)
{
    DestroyTexture(window.Texture);
}

std::span<uint8_t> MCRenderer::LockTexture(MCTexture& texture)
{
    return LockTexture(texture, MCRect{0, 0, texture.Width - 1, texture.Height - 1});
}

std::span<uint8_t> MCRenderer::LockTexture(MCTexture& texture, const MCRect& rect)
{
    SDL_assert(rect.X0 >= 0 && rect.Y0 >= 0 && rect.X1 < texture.Width && rect.Y1 < texture.Height &&
               rect.X0 <= rect.X1 && rect.Y0 <= rect.Y1);
    texture.Locked = rect;
    texture.LockedOnHardware = false;
    const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock();

    if (texture.Use == MCTextureUse::Stream && hardware != nullptr && Drawing == MCGpuDrawing::On)
    {
        if (const std::span<uint8_t> mapped = hardware->OnLockStream(texture); !mapped.empty())
        {
            texture.LockedOnHardware = true;
            return mapped;
        }
    }

    return texture.Pixels.subspan(static_cast<size_t>(rect.Y0) * texture.Width + rect.X0);
}

void MCRenderer::UnlockTexture(MCTexture& texture)
{
    const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock();

    if (texture.LockedOnHardware)
    {
        hardware->OnUnlockStream(texture, {});
        texture.LockedOnHardware = false;
        texture.CpuStale = true;
        return;
    }

    // Mirror mode sends a stream's pixels up the same way, from its memory.
    if (texture.Use == MCTextureUse::Stream && hardware != nullptr && Drawing == MCGpuDrawing::Mirror && !texture.Dirty)
    {
        const MCRect& rect = texture.Locked;
        hardware->OnUnlockStream(texture,
                                 texture.Pixels.subspan(static_cast<size_t>(rect.Y0) * texture.Width + rect.X0));
        return;
    }

    texture.Dirty = true;
}

void MCRenderer::ShowHdPicture(MCTexture& texture, std::shared_ptr<const MCHdArt::Frame> frame, int32_t x, int32_t y)
{
    if (const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock())
    {
        hardware->OnShowHdPicture(texture, std::move(frame), x, y);
    }
}

bool MCRenderer::ShowsHdPictures()
{
    const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock();
    return hardware != nullptr && Drawing == MCGpuDrawing::On && hardware->OnShowsHdPictures();
}

std::span<const std::shared_ptr<MCTexture>> MCRenderer::Textures()
{
    return TextureList();
}

void MCRenderer::NoteUnregistered(std::string_view what)
{
    static std::set<std::string, std::less<>> logged;

    if (logged.emplace(what).second)
    {
        SDL_Log("MCRenderer: unregistered: %.*s (its owner never registered it)", static_cast<int>(what.size()),
                what.data());
    }

    ++Unregistered;
    SDL_assert(UnregisteredExpected > 0 && "a draw read data its owner never registered (logged above)");
}

int64_t MCRenderer::UnregisteredDraws()
{
    return Unregistered;
}

MCRenderer::ExpectUnregistered::ExpectUnregistered()
{
    ++UnregisteredExpected;
}

MCRenderer::ExpectUnregistered::~ExpectUnregistered()
{
    --UnregisteredExpected;
}

MCRenderer::GlowScope::GlowScope(bool glow) : _Was(GlowDrawn)
{
    GlowDrawn = _Was || glow;
}

MCRenderer::GlowScope::~GlowScope()
{
    GlowDrawn = _Was;
}

bool MCRenderer::DrawingGlow()
{
    return GlowDrawn;
}

MCRenderer::RehearsalScope::RehearsalScope() : _Was(RehearsalDrawn)
{
    RehearsalDrawn = true;
}

MCRenderer::RehearsalScope::~RehearsalScope()
{
    RehearsalDrawn = _Was;
}

bool MCRenderer::Rehearsing()
{
    return RehearsalDrawn;
}

MCRenderer::InBetweenScope::InBetweenScope(const std::optional<MCInBetween>& inBetween) : _Was(InBetweenDrawn)
{
    InBetweenDrawn = inBetween;
}

MCRenderer::InBetweenScope::~InBetweenScope()
{
    InBetweenDrawn = _Was;
}

const std::optional<MCInBetween>& MCRenderer::DrawingInBetween()
{
    return InBetweenDrawn;
}

MCRenderer::SunShadowScope::SunShadowScope(bool shadow) : _Was(SunShadowDrawn)
{
    SunShadowDrawn = _Was || shadow;
}

MCRenderer::SunShadowScope::~SunShadowScope()
{
    SunShadowDrawn = _Was;
}

bool MCRenderer::DrawingSunShadow()
{
    return SunShadowDrawn;
}

MCRenderer::NoSunShadowScope::NoSunShadowScope() : _Was(SunShadowDrawn)
{
    SunShadowDrawn = false;
}

MCRenderer::NoSunShadowScope::~NoSunShadowScope()
{
    SunShadowDrawn = _Was;
}

MCRenderer::StandingTreeScope::StandingTreeScope(bool tree) : _Was(StandingTreeDrawn)
{
    StandingTreeDrawn = _Was || tree;
}

MCRenderer::StandingTreeScope::~StandingTreeScope()
{
    StandingTreeDrawn = _Was;
}

bool MCRenderer::DrawingStandingTree()
{
    return StandingTreeDrawn;
}

MCRenderer::TurnScope::TurnScope(const std::optional<MCSpriteTurn>& turn) : _Was(TurnDrawn)
{
    TurnDrawn = turn;
}

MCRenderer::TurnScope::~TurnScope()
{
    TurnDrawn = _Was;
}

const std::optional<MCSpriteTurn>& MCRenderer::DrawingTurn()
{
    return TurnDrawn;
}

MCRenderer::GroundFillScope::GroundFillScope(std::optional<float> fill) : _Was(GroundFillDrawn)
{
    GroundFillDrawn = fill;
}

MCRenderer::GroundFillScope::~GroundFillScope()
{
    GroundFillDrawn = _Was;
}

std::optional<float> MCRenderer::DrawingGroundFill()
{
    return GroundFillDrawn;
}

MCRenderer::OnGroundScope::OnGroundScope(bool onGround) : _Was(OnGroundDrawn)
{
    OnGroundDrawn = _Was || onGround;
}

MCRenderer::OnGroundScope::~OnGroundScope()
{
    OnGroundDrawn = _Was;
}

bool MCRenderer::DrawingOnGround()
{
    return OnGroundDrawn;
}

MCRenderer::StandingScope::StandingScope(std::optional<float> feet) : _Was(StandingDrawn)
{
    StandingDrawn = feet;
}

MCRenderer::StandingScope::~StandingScope()
{
    StandingDrawn = _Was;
}

std::optional<float> MCRenderer::DrawingStanding()
{
    return StandingDrawn;
}

MCRenderer::SubPixelScope::SubPixelScope(std::optional<std::array<float, 2>> fraction) : _Was(SubPixelDrawn)
{
    SubPixelDrawn = fraction;
}

MCRenderer::SubPixelScope::~SubPixelScope()
{
    SubPixelDrawn = _Was;
}

std::optional<std::array<float, 2>> MCRenderer::DrawingSubPixel()
{
    return SubPixelDrawn;
}

MCRenderer::FadingScope::FadingScope(float faded)
    : FadingScope(
          static_cast<uint8_t>(std::lround(std::clamp(faded, 0.0f, 1.0f) * static_cast<float>(MCGpuDraws::FadedMask))))
{
}

MCRenderer::FadingScope::FadingScope(uint8_t level) : _Was(FadedDrawn)
{
    FadedDrawn = std::max(_Was, level);
}

MCRenderer::FadingScope::~FadingScope()
{
    FadedDrawn = _Was;
}

uint8_t MCRenderer::DrawingFaded()
{
    return FadedDrawn;
}

void MCRenderer::AddFrameSurface(std::shared_ptr<MCWindow> window, bool kept)
{
    auto& surfaces = FrameSurfaces();
    const MCAddressKey key = MCAddressKey::Of(*window);

    if (std::ranges::any_of(surfaces, [key](const FrameSurface& surface) { return surface.Key == key; }))
    {
        return;
    }

    surfaces.push_back(FrameSurface{window, key, kept});
    const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock();

    // A kept surface may hold pixels already: the GPU's copy starts from them.
    if (kept && Drawing != MCGpuDrawing::Off && hardware != nullptr && window->Pixels != nullptr)
    {
        const std::span<const uint8_t> pixels = WindowPixels(*window);
        const auto width = static_cast<size_t>(window->XMax + 1);

        for (int32_t y = 0; y <= window->YMax; ++y)
        {
            hardware->Write(*window, 0, y, pixels.subspan(static_cast<size_t>(y) * width, width));
        }
    }
}

void MCRenderer::RemoveFrameSurface(const MCWindow& window)
{
    const MCAddressKey key = MCAddressKey::Of(window);

    if (std::erase_if(FrameSurfaces(), [key](const FrameSurface& surface) { return surface.Key == key; }) != 0)
    {
        if (const std::shared_ptr<MCRenderer> hardware = HardwareRenderer.lock())
        {
            hardware->OnFrameSurfaceRemoved(window);
        }
    }
}

std::shared_ptr<MCWindow> MCRenderer::FrameSurfaceOf(const MCWindow& window)
{
    return FrameSurfaceEntry(window).Window;
}

std::shared_ptr<MCWindow> MCRenderer::FrameSurfaceOver(MCAddressKey pixels)
{
    if (!pixels)
    {
        return nullptr;
    }

    for (const FrameSurface& surface : FrameSurfaces())
    {
        if (std::shared_ptr<MCWindow> held = surface.Window.lock(); held != nullptr && PixelsOf(*held) == pixels)
        {
            return held;
        }
    }

    return nullptr;
}

bool MCRenderer::KeptSurface(const MCWindow& window)
{
    const FoundSurface surface = FrameSurfaceEntry(window);
    return surface.Window != nullptr && surface.Kept;
}

void MCRenderer::SetHardware(std::shared_ptr<MCRenderer> hardware, MCGpuDrawing drawing)
{
    Drawing = hardware != nullptr ? drawing : MCGpuDrawing::Off;

    // What the other way drew wasn't marked.
    for (const MCWatchOf& watch : Watches())
    {
        if (const std::shared_ptr<MCChangedCells> changes = watch.Changes.lock(); changes != nullptr)
        {
            changes->MarkAll();
        }
    }

    for (const MCSaverOf& saver : SavedUnders())
    {
        if (saver.Live())
        {
            saver.Under->Changes.MarkAll();
        }
    }

    HardwareRenderer = hardware;
}

std::shared_ptr<MCRenderer> MCRenderer::Hardware()
{
    return HardwareRenderer.lock();
}

MCGpuDrawing MCRenderer::GpuDrawing()
{
    return Drawing;
}

MCGpuDrawing MCRenderer::RequestedGpuDrawing()
{
    return Requested.value_or(MCGpuDrawing::On);
}

void MCRenderer::RequestGpuDrawing(MCGpuDrawing drawing)
{
    Requested = drawing;
}

namespace
{
    std::filesystem::path& DumpFolder()
    {
        static MCNeverDestroyed<std::filesystem::path> folder;
        return *folder;
    }
}

const std::filesystem::path& MCRenderer::MirrorDumpFolder()
{
    return DumpFolder();
}

void MCRenderer::SetMirrorDumpFolder(const std::filesystem::path& folder)
{
    DumpFolder() = folder;
}

std::optional<MCGpuDrawing> MCGpuDrawingFromName(std::string_view name)
{
    for (const auto& [text, drawing] : {std::pair{"off", MCGpuDrawing::Off}, std::pair{"on", MCGpuDrawing::On},
                                        std::pair{"mirror", MCGpuDrawing::Mirror}})
    {
        if (MCIEquals(name, text))
        {
            return drawing;
        }
    }

    return std::nullopt;
}

namespace
{
    /// <summary><paramref name="n"/> / <paramref name="d"/> rounded down, for d &gt; 0.</summary>
    int64_t FloorDivide(int64_t n, int64_t d)
    {
        return n >= 0 ? n / d : -((-n + d - 1) / d);
    }
}

int32_t MCDrawnGrid::Offset(int32_t origin, uint32_t window, uint32_t drawn, int32_t fraction)
{
    if (window == 0 || drawn == 0 || window == drawn)
    {
        return 0;
    }

    return static_cast<int32_t>(Whole(origin, window, drawn, fraction) * window - static_cast<int64_t>(origin) * drawn);
}

int64_t MCDrawnGrid::Whole(int32_t origin, uint32_t window, uint32_t drawn, int32_t fraction)
{
    if (window == 0 || drawn == 0 || window == drawn)
    {
        return origin;
    }

    // round((origin - fraction / F) D / W), halves down, in whole numbers: floor((2 (origin F - fraction) D + F W) /
    // 2 F W).
    const int64_t w = window;
    const int64_t place = static_cast<int64_t>(origin) * FractionSteps - fraction;
    return FloorDivide(2 * place * drawn + FractionSteps * w, 2 * FractionSteps * w);
}

int32_t MCDrawnGrid::WindowPixel(int64_t drawnPixel, uint32_t window, uint32_t drawn, int32_t offset)
{
    if (window == drawn || drawn == 0)
    {
        return static_cast<int32_t>(drawnPixel);
    }

    return static_cast<int32_t>(
        FloorDivide((2 * drawnPixel + 1) * window - 2 * static_cast<int64_t>(offset), 2 * static_cast<int64_t>(drawn)));
}

int32_t MCDrawnGrid::DrawnPixel(int64_t windowPixel, uint32_t window, uint32_t drawn, int32_t offset)
{
    if (window == drawn || window == 0)
    {
        return static_cast<int32_t>(windowPixel);
    }

    return static_cast<int32_t>(FloorDivide((2 * windowPixel + 1) * drawn + 2 * static_cast<int64_t>(offset),
                                            2 * static_cast<int64_t>(window)));
}

double MCDrawnGrid::WindowPlace(double drawnPlace, uint32_t window, uint32_t drawn, int32_t offset)
{
    if (drawn == 0)
    {
        return drawnPlace;
    }

    return (drawnPlace * window - offset) / drawn;
}

float MCDrawnGrid::Moved(int32_t offset, uint32_t window, uint32_t drawn, int32_t fraction)
{
    if (window == 0 || drawn == 0)
    {
        return 0.0f;
    }

    const double past = static_cast<double>(fraction) * drawn / FractionSteps;
    return static_cast<float>((offset + past) / window);
}

int32_t MCDrawnGrid::UnmovedOffset(uint32_t drawn, int32_t fraction)
{
    return static_cast<int32_t>(-(static_cast<int64_t>(fraction) * drawn) / FractionSteps);
}

std::array<int64_t, 2> MCDrawnGrid::Showing(uint32_t window, uint32_t drawn, int32_t offset)
{
    const int64_t last = std::max<int64_t>(static_cast<int64_t>(drawn) - 1, 0);

    if (window == drawn || window == 0 || drawn == 0)
    {
        return {0, last};
    }

    // Drawn pixel p shows window pixel floor(((2p + 1) W - 2r) / 2D): at least 0 from p = ceil((2r - W) / 2W), and
    // under W while (2p + 1) W - 2r < 2 D W, so up to floor((2 D W + 2r - W - 1) / 2W).
    const int64_t w = window;
    const int64_t r = offset;
    const int64_t first = -FloorDivide(w - 2 * r, 2 * w);
    const int64_t end = FloorDivide(2 * static_cast<int64_t>(drawn) * w + 2 * r - w - 1, 2 * w);
    return {std::clamp<int64_t>(first, 0, last), std::clamp<int64_t>(end, 0, last)};
}

namespace
{
    int64_t StaleReads = 0;
}

void MCRenderer::NoteStale(std::string_view what)
{
    static std::set<std::string, std::less<>> logged;

    if (logged.emplace(what).second)
    {
        SDL_Log("MCRenderer: %.*s; its memory is stale", static_cast<int>(what.size()), what.data());
    }

    ++StaleReads;
}

void MCRenderer::NoteCpuRead(const MCWindow& source, std::string_view command)
{
    BeforeRead(source.Bytes());

    if (const std::shared_ptr<MCTexture> texture = source.Texture.lock(); texture != nullptr && texture->CpuStale)
    {
        NoteStale(std::format("{} reads a stream texture whose pixels went to the GPU alone", command));
        return;
    }

    const FoundSurface surface = FrameSurfaceEntry(source);

    if (Drawing != MCGpuDrawing::On || surface.Window == nullptr || surface.Kept)
    {
        return;
    }

    NoteStale(std::format("{} reads a frame surface the GPU draws", command));
}

int64_t MCRenderer::StaleCpuReads()
{
    return StaleReads;
}

void MCRenderer::BeforeChange()
{
    MCDrawRecorder::BeforeChange();
}

void MCRenderer::BeforeRead(std::span<const uint8_t> bytes)
{
    MCDrawRecorder::BeforeRead(bytes);
}

void MCRenderer::AlphaTableChanged()
{
    // Port-only: what the screen and the worlds keep was blended through the old one.
    MCKeptScreen::Forget();

    for (const MCSaverOf& saver : SavedUnders())
    {
        if (saver.Live())
        {
            saver.Under->Lose();
        }
    }

    ForEachRenderer([](MCRenderer& renderer) { renderer.OnAlphaTableChanged(); });
}

namespace
{
    /// <summary>The registered data blocks, by their first byte.</summary>
    std::map<MCAddressKey, MCDataBlock>& DataBlocks()
    {
        static MCNeverDestroyed<std::map<MCAddressKey, MCDataBlock>> blocks;
        return *blocks;
    }

    /// <summary>The number the next block registered, or changed, gets (<see cref="MCDataBlock::Stamp"/>).</summary>
    uint64_t NextStamp = 1;

    /// <summary>The block <see cref="MCRenderer::DataBlockOf"/> found last (most draws read the block before's).</summary>
    std::optional<MCDataBlock> LastDataBlock;

    /// <summary>Drops a registered block: every renderer forgets what it made of it.</summary>
    std::map<MCAddressKey, MCDataBlock>::iterator DropDataBlock(std::map<MCAddressKey, MCDataBlock>::iterator it)
    {
        const MCDataBlock block = it->second;
        LastDataBlock.reset();
        it = DataBlocks().erase(it);
        MCRenderer::DataChanged(block.Begin, static_cast<size_t>(block.End - block.Begin));
        return it;
    }
}

void MCRenderer::RegisterData(std::span<const uint8_t> bytes, MCDataKind kind)
{
    if (bytes.empty())
    {
        return;
    }

    const MCAddressKey first = MCAddressKey::OfData(bytes);
    const MCAddressKey end = first + bytes.size();
    auto& blocks = DataBlocks();
    auto it = blocks.upper_bound(first);

    // A block over any of these bytes is gone: the memory holds the new data now.
    if (it != blocks.begin() && std::prev(it)->second.End > first)
    {
        DropDataBlock(std::prev(it));
    }

    for (it = blocks.lower_bound(first); it != blocks.end() && it->first < end;)
    {
        it = DropDataBlock(it);
    }

    blocks.emplace(first, MCDataBlock{.Begin = first, .End = end, .Kind = kind, .Stamp = NextStamp++});
}

void MCRenderer::DataChanged(std::span<const uint8_t> bytes)
{
    DataChanged(MCAddressKey::OfData(bytes), bytes.size());
}

void MCRenderer::DataChanged(MCAddressKey begin, size_t size)
{
    // Port-only: draws held back read the bytes before they go.
    MCDrawRecorder::BeforeChange(begin, size);
    LastDataBlock.reset();
    auto& blocks = DataBlocks();
    auto block = blocks.upper_bound(begin);

    if (block != blocks.begin() && std::prev(block)->second.End > begin)
    {
        --block;
    }

    for (; block != blocks.end() && block->first < begin + size; ++block)
    {
        block->second.Stamp = NextStamp++;
    }

    MCShapeColumns::Instance().Forget(begin, size);
    ForEachRenderer([&](MCRenderer& renderer) { renderer.OnDataChanged(begin, size); });
}

void MCRenderer::UnregisterData(std::span<const uint8_t> bytes)
{
    const MCAddressKey first = MCAddressKey::OfData(bytes);
    auto& blocks = DataBlocks();

    for (auto it = blocks.lower_bound(first);
         it != blocks.end() && static_cast<size_t>(it->first - first) < bytes.size();)
    {
        it = DropDataBlock(it);
    }
}

std::optional<MCDataBlock> MCRenderer::DataBlockOf(MCAddressKey at)
{
    if (LastDataBlock.has_value() && at >= LastDataBlock->Begin && at < LastDataBlock->End)
    {
        return LastDataBlock;
    }

    auto& blocks = DataBlocks();
    auto it = blocks.upper_bound(at);

    if (it == blocks.begin() || at >= std::prev(it)->second.End)
    {
        return std::nullopt;
    }

    LastDataBlock = std::prev(it)->second;
    return LastDataBlock;
}

size_t MCRenderer::DataBlockCount()
{
    return DataBlocks().size();
}

void MCRenderer::SetUnderlay(const MCUnderlay& underlay)
{
    for (MCUnderlay& existing : UnderlayList())
    {
        if (existing.Owner == underlay.Owner)
        {
            existing = underlay;
            return;
        }
    }

    UnderlayList().push_back(underlay);
}

void MCRenderer::RemoveUnderlay(MCAddressKey owner)
{
    std::erase_if(UnderlayList(), [owner](const MCUnderlay& underlay) { return underlay.Owner == owner; });
}

std::span<const MCUnderlay> MCRenderer::Underlays()
{
    return UnderlayList();
}

void MCRenderer::SetOpPlane(const MCWindow& target, std::shared_ptr<std::vector<uint8_t>> ops)
{
    // Port-only: the screen's draws held back write the plane it has. (Its own only: the check's copy gets one as each
    // held screen starts.)
    BeforeRead(target.Bytes());
    auto& planes = OpPlanes();
    const MCAddressKey key = MCAddressKey::Of(target);
    std::erase_if(planes, [key](const OpPlaneEntry& plane) { return plane.Window == key; });

    if (ops != nullptr)
    {
        planes.push_back(OpPlaneEntry{key, PixelsOf(target), ops});
    }

    // Port-only: what a kept screen's pixels stand for changed with it, so all of them are drawn again.
    if (const std::shared_ptr<MCChangedCells> changes = WatchOf(target); changes != nullptr)
    {
        changes->MarkAll();
    }
}

std::span<uint8_t> MCRenderer::OpPlane(const MCWindow& target)
{
    const MCAddressKey key = MCAddressKey::Of(target);
    const MCAddressKey pixels = PixelsOf(target);

    for (const OpPlaneEntry& plane : OpPlanes())
    {
        if (plane.Window == key || (plane.Pixels && plane.Pixels == pixels))
        {
            // The plane's owner keeps it while the target is drawn into (the display holds the screen's).
            const std::shared_ptr<std::vector<uint8_t>> ops = plane.Ops.lock();
            return ops != nullptr ? std::span<uint8_t>(*ops) : std::span<uint8_t>();
        }
    }

    return {};
}

std::span<const uint8_t> MCRenderer::OpTables()
{
    return Tables().Rows;
}

int32_t MCRenderer::OpTableCount()
{
    return Tables().Count;
}

uint8_t MCRenderer::OpFor(MCColorTable table)
{
    OpTableSet& tables = Tables();
    const uint64_t key = XXH3_64bits(table.data(), table.size());

    if (const auto found = tables.ByBytes.find(key); found != tables.ByBytes.end())
    {
        return found->second;
    }

    if (tables.Count == OpTableLimit)
    {
        return 0;
    }

    const auto op = static_cast<uint8_t>(tables.Count++);
    std::ranges::copy(table, tables.Rows.begin() + static_cast<ptrdiff_t>(op) * 256);
    tables.ByBytes.emplace(key, op);
    return op;
}

uint8_t MCRenderer::ComposeOps(uint8_t first, uint8_t second)
{
    if (first == 0)
    {
        return second;
    }

    if (second == 0)
    {
        return first;
    }

    OpTableSet& tables = Tables();
    const auto key = static_cast<uint16_t>(first << 8 | second);

    if (const auto found = tables.Composed.find(key); found != tables.Composed.end())
    {
        return found->second;
    }

    const std::span<const uint8_t> rows = tables.Rows;
    const std::span<const uint8_t> a = rows.subspan(static_cast<size_t>(first) * 256, 256);
    const std::span<const uint8_t> b = rows.subspan(static_cast<size_t>(second) * 256, 256);
    std::array<uint8_t, 256> composed{};
    std::ranges::transform(a, composed.begin(), [b](uint8_t mapped) { return b[mapped]; });
    // (0, every row taken, is kept too: the pair gets one once the tables start anew.)
    const uint8_t op = OpFor(composed);
    tables.Composed.emplace(key, op);
    return op;
}

void MCRenderer::ResetOpTables()
{
    Tables().Reset();
    // Port-only: the kept screen's ops named the old tables.
    MCKeptScreen::Forget();
}

namespace
{
    /// <summary>Pixels a row's ops are looked at together: where none has one, the row is taken as it is.</summary>
    constexpr size_t OpsRun = 64;
    /// <summary>The low seven bits of each byte of a word.</summary>
    constexpr uint64_t LowSeven = 0x7f7f7f7f7f7f7f7fULL;
    static_assert(MCRenderer::UnderlayKey == 0xff, "KeyBytes finds the key as a byte of all ones");

    /// <summary>The key's bytes of <paramref name="word"/> all ones, the others zero.</summary>
    uint64_t KeyBytes(uint64_t word)
    {
        // A key byte's complement is 0; this finds those bytes with no carry from one byte into the next.
        const uint64_t inverse = ~word;
        const uint64_t zero = ~(((inverse & LowSeven) + LowSeven) | inverse | LowSeven);
        return (zero >> 7) * 0xff;
    }

    /// <summary>Each key pixel of <paramref name="out"/> becomes the pixel of <paramref name="under"/> in its place.</summary>
    void ShowUnder(std::span<uint8_t> out, std::span<const uint8_t> under)
    {
        constexpr size_t Word = sizeof(uint64_t);
        size_t i = 0;

        // A word of pixels at a time.
        for (; i + Word <= out.size(); i += Word)
        {
            uint64_t shown = 0;
            std::memcpy(&shown, out.data() + i, Word);
            const uint64_t key = KeyBytes(shown);

            if (key != 0)
            {
                uint64_t world = 0;
                std::memcpy(&world, under.data() + i, Word);
                shown = (shown & ~key) | (world & key);
                std::memcpy(out.data() + i, &shown, Word);
            }
        }

        for (; i < out.size(); ++i)
        {
            if (out[i] == MCRenderer::UnderlayKey)
            {
                out[i] = under[i];
            }
        }
    }
}

MCRenderer::UnderlayColumns::UnderlayColumns(int32_t begin, std::vector<int32_t> source, std::vector<int32_t> screen)
    : Begin(begin), Source(std::move(source)), Screen(std::move(screen))
{
    Contiguous = true;

    for (size_t i = 1; i < Source.size() && Contiguous; ++i)
    {
        Contiguous = Source[i] == Source[0] + static_cast<int32_t>(i);
    }
}

MCRenderer::UnderlayRow::UnderlayRow(const MCWindow& source, MCOptionalRef<const MCWindowShade> shade, int32_t y)
    : Pixels(source.Bytes().subspan(static_cast<size_t>(y) * static_cast<size_t>(source.XMax + 1),
                                    static_cast<size_t>(source.XMax + 1)))
    , Shade(shade)
    , Y(y)
{
}

void MCRenderer::ComposeUnderlayRow(std::span<uint8_t> out, const UnderlayRow& sourceRow,
                                    const UnderlayColumns& columns, std::span<const uint8_t> opsRow, size_t first)
{
    // Spans of its own, so the stores to the row don't make the loops read the vectors' places again.
    const std::span<const int32_t> source = std::span(columns.Source).subspan(first);
    const std::span<const int32_t> screen = std::span(columns.Screen).subspan(first);
    const std::span<const uint8_t> sourcePixels = sourceRow.Pixels;
    const std::span<const uint8_t> tables = OpTables();
    std::array<uint8_t, OpsRun> shaded;
    const size_t count = std::min({out.size(), source.size(), screen.size()});

    for (size_t start = 0; start < count; start += OpsRun)
    {
        const size_t end = std::min(start + OpsRun, count);
        uint8_t ops = 0;

        if (!opsRow.empty())
        {
            // The screen's pixels under these: one run of its row, as its columns never step back.
            for (int32_t x = screen[start]; x <= screen[end - 1]; ++x)
            {
                ops |= opsRow[static_cast<size_t>(x)];
            }
        }

        // The source's pixels under these, where they lie in a row: a run of its own, or as it's shown through its shade.
        std::span<const uint8_t> run;

        if (sourceRow.Shade.has_value())
        {
            // (Behind a panel none of it shows.)
            if (const std::span<const uint8_t> over = out.subspan(start, end - start);
                std::ranges::find(over, UnderlayKey) == over.end())
            {
                continue;
            }

            const std::span<uint8_t> mapped = std::span(shaded).first(end - start);
            sourceRow.Shade->get().Map(mapped, sourcePixels, source.subspan(start, end - start), sourceRow.Y);
            run = mapped;
        }
        else if (columns.Contiguous)
        {
            run = sourcePixels.subspan(static_cast<size_t>(source[start]), end - start);
        }

        if (ops == 0 && !run.empty())
        {
            // Op 0 is the identity table: the world as it is.
            ShowUnder(out.subspan(start, end - start), run);
        }
        else if (ops == 0)
        {
            for (size_t i = start; i < end; ++i)
            {
                if (out[i] == UnderlayKey)
                {
                    out[i] = sourcePixels[static_cast<size_t>(source[i])];
                }
            }
        }
        else
        {
            for (size_t i = start; i < end; ++i)
            {
                if (out[i] == UnderlayKey)
                {
                    const uint8_t op = opsRow[static_cast<size_t>(screen[i])];
                    const uint8_t under = run.empty() ? sourcePixels[static_cast<size_t>(source[i])] : run[i - start];
                    out[i] = tables[static_cast<size_t>(op) * 256 + under];
                }
            }
        }
    }
}

void MCRenderer::ComposeUnderlays(const MCWindow& target, std::span<uint8_t> pixels, const MCRect& rect)
{
    const int32_t stride = target.XMax + 1;
    const std::span<const uint8_t> ops = OpPlane(target);
    const MCAddressKey targetPixels = PixelsOf(target);

    for (const MCUnderlay& underlay : UnderlayList())
    {
        const std::shared_ptr<const MCWindow> source = underlay.Source.lock();

        if (!underlay.TargetPixels || underlay.TargetPixels != targetPixels || source == nullptr ||
            source->Pixels == nullptr)
        {
            continue;
        }

        const MCRect& shown = underlay.Rect;
        const int32_t x0 = std::max({rect.X0, shown.X0, 0});
        const int32_t y0 = std::max({rect.Y0, shown.Y0, 0});
        const int32_t x1 = std::min({rect.X1, shown.X1, target.XMax});
        const int32_t y1 = std::min({rect.Y1, shown.Y1, target.YMax});

        if (x1 < x0 || y1 < y0)
        {
            continue;
        }

        // The source pixel under each target pixel's centre: (2 * offset + 1) * source / (2 * shown), as a GPU's
        // nearest sampling picks it; each column's worked out once for every row.
        const int64_t shownWidth = shown.X1 - shown.X0 + 1;
        const int64_t shownHeight = shown.Y1 - shown.Y0 + 1;
        const int64_t sourceWidth = source->XMax + 1;
        const int64_t sourceHeight = source->YMax + 1;
        const std::shared_ptr<const MCWindowShade> shade = MCWindowShade::Of(*source);
        const auto width = static_cast<size_t>(x1 - x0 + 1);
        std::vector<int32_t> sourceColumns(width);
        std::vector<int32_t> screenColumns(width);

        for (int32_t x = x0; x <= x1; ++x)
        {
            const auto i = static_cast<size_t>(x - x0);
            sourceColumns[i] = static_cast<int32_t>((2 * (x - shown.X0) + 1) * sourceWidth / (2 * shownWidth));
            screenColumns[i] = x;
        }

        const UnderlayColumns columns(x0, std::move(sourceColumns), std::move(screenColumns));

        for (int32_t y = y0; y <= y1; ++y)
        {
            const auto row = static_cast<size_t>(static_cast<intptr_t>(y) * stride);
            const auto sourceY = static_cast<int32_t>((2 * (y - shown.Y0) + 1) * sourceHeight / (2 * shownHeight));
            ComposeUnderlayRow(pixels.subspan(row + static_cast<size_t>(x0), width),
                               UnderlayRow(*source, MCOptionalOf(shade.get()), sourceY), columns,
                               ops.empty() ? std::span<const uint8_t>()
                                           : ops.subspan(row, static_cast<size_t>(stride)));
        }
    }
}
