// Port-only: a draw's kind, its flags and what its fields' bits hold, written once for the shaders (HLSL, which includes
// it as is) and the C++ that makes the draws (MCVulkanRenderer; namespace MCGpuDraws). GpuChannelsTests checks that no two
// kinds share a value and no two fields of a word a bit.
//
// A draw is instance.vshader's Draw, or what terrain.vshader makes of a map's cell: its op (x the kind and flags, y the
// colour or a glyph's scale, z a table's row, w the alpha colour or, for the kinds that need it, the bits below), its span
// and walk (its walk through its source), its ground (a terrain tile's) and its place (where its picture lies, w flags).
#ifndef MC_GPU_DRAWS_HLSLI
#define MC_GPU_DRAWS_HLSLI

#ifdef __cplusplus
#include <cstdint>

#define MC_DRAW inline constexpr

namespace MCGpuDraws
{
    using uint = uint32_t;
#else
#define MC_DRAW static const
#endif

// Kinds (op.x's bits in KindMask).
MC_DRAW uint KindFill = 0;
MC_DRAW uint KindHash = 1;
MC_DRAW uint KindTexture = 2;
MC_DRAW uint KindGouraud = 3;
MC_DRAW uint KindTexelWalk = 4;
MC_DRAW uint KindHd = 5;
// Port-only: a glyph redrawn sharp (MCSharpText), on a sharp screen.
MC_DRAW uint KindSharpGlyph = 6;
// Port-only: a line's and an ellipse's colour pass at the output's resolution (SmoothShapePixel).
MC_DRAW uint KindSmoothLine = 7;
MC_DRAW uint KindSmoothEllipse = 8;
// Port-only: a textured polygon's picture (a tactical map's) shown from the HD art pack, turned and scaled (HdMapPixel).
MC_DRAW uint KindHdMap = 9;
// Port-only: a game-drawn picture mapped with its key transparent (the fog of war), its edges smooth (SmoothMapPixel).
MC_DRAW uint KindSmoothMap = 10;
// Port-only: a flat or Gouraud polygon's colour pass (a laser's beam) at the output's resolution, its edges smooth
// (SmoothPolygonPixel).
MC_DRAW uint KindSmoothPolygon = 11;
// Port-only: a status bar's part (a health bar's) at the output's resolution, its fill ending where the game measured it
// (SmoothBarPixel).
MC_DRAW uint KindSmoothBar = 12;
// Port-only (HD lighting): a unit's shadow (MCShadowCommand), into the colours' alpha alone (the shadow pipeline): the
// composite lights the world that much less there.
MC_DRAW uint KindShadow = 13;
// Port-only: an HD art frame drawn as KindHd is, its coverage the original's pixels it draws, smoothed (HdMaskCoverage),
// instead of its alpha (their mask scaled up, which keeps the pixels' steps).
MC_DRAW uint KindHdSmooth = 14;
// Port-only: a terrain tile's seam pass (terrain.vshader, which alone draws it), drawn over every tile after them all
// (TerrainSeamPixel).
MC_DRAW uint KindTerrainSeam = 15;
MC_DRAW uint KindMask = 15;

// Flags (op.x's bits past the kind).
MC_DRAW uint OpaqueSource = 1u << 4;
MC_DRAW uint FillSkipped = 1u << 5;
MC_DRAW uint SkipRunKey = 1u << 6;
MC_DRAW uint TableBefore = 1u << 7;
MC_DRAW uint SkipKeyAfterTable = 1u << 8;
MC_DRAW uint ColorKey = 1u << 9;
MC_DRAW uint UseColor = 1u << 10;
// Port-only (HD lighting): a light's glow (MCRenderer::GlowScope), blended as strong as the frame's look.x.
MC_DRAW uint Glow = 1u << 11;
MC_DRAW uint AlphaBlend = 1u << 12;
MC_DRAW uint TableAfter = 1u << 13;
// The alpha colour is op.w, not the pixel's value.
MC_DRAW uint GivenAlpha = 1u << 14;
// The draw writes the indices alone (the index-only pipeline). Port-only: it tells an index pass (an HD frame's: its mark
// pass, StandingMark).
MC_DRAW uint IndexOnly = 1u << 15;
// A terrain tile's colours from the HD art pack: op.w the scale, walk the tile's place in the atlas (x, y, w, h).
MC_DRAW uint HdColors = 1u << 16;
// Port-only: a translucent shape whose coverage is taken between its pixels, so its edges are smooth at the output's
// resolution: walk its place in the source (x0, y0, x1, y1).
MC_DRAW uint SmoothEdges = 1u << 17;
// Port-only, for a translucent shape drawn from the HD art pack: only its opaque pixels (drawn index-only under the HD
// frame), or only its blended ones (which the HD frame leaves out; with SmoothEdges, smooth: SmoothBlendedPixel).
MC_DRAW uint OpaqueOnly = 1u << 18;
MC_DRAW uint BlendedOnly = 1u << 19;
// Port-only: an HD frame's colours shown as made, not Corrected (a menu's picture, made from its own screen's palette).
MC_DRAW uint HdAsMade = 1u << 20;
// Port-only: an HD art frame holding its blended pixels, some of which may add light (MCHdArt::Frame).
MC_DRAW uint HdLight = 1u << 21;
// Port-only (sun shadows): an HD art frame drawn as a unit's shadow (KindHdMap, its map the sun's shear): black at its
// coverage, as dark as look.y.
MC_DRAW uint SunShadowDraw = 1u << 22;
// Port-only (HD particles): a KindSmoothEllipse draw that is a particle (MCParticleCommand: ParticlePixel), not an
// ellipse's colour pass.
MC_DRAW uint ParticleDraw = 1u << 23;
// Port-only (HDSway): a draw of a forest's canopy: its index pass sets its pixels' alpha in the index target to SwayMark,
// which the composite sways (composite.pshader's SwayedAt; the relief maps' alpha is 1); its HD frame, drawn after, sets
// it again, 0 on its painted shadow, which shows the ground under it (the frame's pipeline writes nothing else of the
// indices).
MC_DRAW uint Sways = 1u << 24;
// Port-only (HD weather's snow): a footprint's or a crater's draw under the snow (MCRenderer::GroundFillScope), filled in
// as far as op.x's bits from GroundFillShift say (of GroundFillMost): its pixels in the index target are marked as flat
// ground (ReliefFlat, both slopes), their alpha FilledMarkFrom to FilledMarkFrom + FilledMarkSpan as far as it has filled
// in, below the ground's own (BlockedMarkSpan below 1 at the lowest); the composite lays the snow over it as far
// (composite.pshader's SnowAt).
MC_DRAW uint GroundFill = 1u << 25;
MC_DRAW uint GroundFillShift = 26;
MC_DRAW uint GroundFillMost = 63;

// Port-only: the flags whose values a forest's HD frame's draw has (TreeFlags: smooth-edged, blended, swaying, and none of
// the rest), which draw.pshader's build for them (draw_trees.pshader) takes as given, so the paths they never take cost
// them nothing: only such a draw goes through it (MCVulkanRenderer's VariantOf).
MC_DRAW uint TreeKnown = KindMask | ColorKey | Glow | AlphaBlend | IndexOnly | HdAsMade | HdLight | SunShadowDraw |
                         Sways | GroundFill;
MC_DRAW uint TreeFlags = KindHdSmooth | AlphaBlend | Sways;

// Port-only: a KindSharpGlyph draw's op.y, above its scale (the low byte): the layer runs on past the glyph's border
// (MCSharpText::MCGlyphLayers::RunsOn), so its texels outside are its border's.
MC_DRAW uint SharpGlyphRunsOn = 1u << 8;

// Port-only: a KindHd draw's op.w. Its edges (MCVulkanRenderer's HdEdges): a picture's (a menu's art, a movie's frame:
// HdEdges::Picture) has a hard border: nothing outside its rectangle counts as undrawn, a texel past it being the one at
// its edge, so a picture drawn beside or into another covers its own pixels whole. And a forest's version 2 frame with its
// index pass folded in (HdMarks::Folded; draw.pshader's FoldsIn).
MC_DRAW uint PictureBorder = 1u;
MC_DRAW uint FoldsIndex = 2u;

// Port-only: the most keyed holes a KindHd draw carries that later copies fill (MCVulkanRenderer::FillHoles), two words of
// its span and walk each.
MC_DRAW uint FilledHolesMost = 4;

// With HdColors, op.w holds the HD scale in its low bits, then the tile's relief map's scale (0: none) and its place in
// its atlas in whole blocks (x, y).
MC_DRAW uint HdScaleMask = 15;
MC_DRAW uint ReliefScaleShift = 4;
MC_DRAW uint ReliefXShift = 8;
MC_DRAW uint ReliefYShift = 20;
MC_DRAW uint ReliefPlaceMask = 0xfff;

// Port-only: a terrain tile's ground (terrain.vshader says all of it; draw.pshader's BlockedAt and FogEdge read it): z's
// bits above the bottom corner's: the step across from GroundStepShift, how many of its corners the fog of war leaves seen
// from GroundFogShift (1 to 3 at its edge, 0 elsewhere; every terrain tile's, with a relief map or not; 0 for any other
// draw), and the tile's count of movement cells that can't be entered from GroundOwnShift (of MovementCells); w its
// neighbours' counts, BlockedRoundBits each (MCTerrainMesh::CellBlockedRound).
MC_DRAW uint GroundStepShift = 16;
MC_DRAW uint GroundStepMask = 0x3ff;
MC_DRAW uint GroundFogShift = 26;
MC_DRAW uint GroundFogMask = 3;
MC_DRAW uint GroundOwnShift = 28;
MC_DRAW uint BlockedRoundBits = 4;
MC_DRAW uint BlockedRoundMask = 15;
MC_DRAW uint MovementCells = 9;

// Port-only: place.w's flags. A source that is a version 2 HD frame's own index picture (MCVulkanRenderer's
// Picture::HdMarks), in place of the original's rows: its green is the frame's marks, not an atlas page's state.
MC_DRAW uint HdMarksSource = 1u;
// (HDSmoothPlace): a draw placed past its whole window pixel (MCRenderer::SubPixelScope), by 256ths of one across (from
// SubPixelXShift, of SubPixelMask) and down (from SubPixelYShift): pixels.hlsli's SubPixelOffset.
MC_DRAW uint SubPixelPlaced = 2u;
MC_DRAW uint SubPixelXShift = 8;
MC_DRAW uint SubPixelYShift = 16;
MC_DRAW uint SubPixelMask = 255;
// (HD lighting's sun relief): a draw laid on the ground (a terrain overlay's, a crater's or a footprint's:
// MCRenderer::OnGroundScope), whose pixels are marked as the ground's (TerrainMark), not what stands on it's.
MC_DRAW uint LaidOnGround = 4u;
// (Redux HD): how much of the draw has faded (MCRenderer::FadingScope: a unit's that is leaving), of 255; 0: none.
MC_DRAW uint FadedShift = 24;
MC_DRAW uint FadedMask = 255;

// What AlphaPal.ini makes of a palette index, as the alpha texture's first row holds it: a translucent draw leaves it out,
// shows it opaque, or blends it.
MC_DRAW uint AlphaNothing = 0;
MC_DRAW uint AlphaOpaque = 1;
MC_DRAW uint AlphaBlended = 2;

// Port-only (Redux HD): how much a draw has to have faded (FadedMask's levels) for its pixel at (x, y) to be gone: 2 to 254,
// each of 64 levels once in every 8 x 8 pixels, spread as evenly as they go (Bayer's ordered dither).
#ifdef __cplusplus
constexpr
#endif
uint FadeThreshold(uint x, uint y)
{
    const uint across = x ^ y;
    const uint level = ((across & 1u) << 5) | ((y & 1u) << 4) | ((across & 2u) << 2) | ((y & 2u) << 1) |
                       ((across & 4u) >> 1) | ((y & 4u) >> 2);
    return level * 4u + 2u;
}

#ifdef __cplusplus
} // namespace MCGpuDraws
#endif

#undef MC_DRAW

#endif
