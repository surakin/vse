#pragma once

// The regions of one tile: the walkable surface of a compact height field divided into simple pieces that the contour
// stage turns into polygons, and grouped into layers where pieces lie over one another.

#include "containers/vector.h"
#include "navigation/nav_compact.h"
#include "navigation/nav_types.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The flag a region id carries when the region is part of the tile's border band.
inline constexpr u16 kBorderRegion = 0x8000;

/// The most regions a tile may hold (the ids are 15 bits).
inline constexpr u32 kMaxRegions = 0x7FFE;

/// The most layers a tile may hold.
inline constexpr u32 kMaxRegionLayers = 255;

/// How the surface is divided.
enum class RegionMethod : u8
{
    Watershed,  ///< Peaks of the distance field grow downward: round regions that make short, fat polygons.
    Monotone,   ///< Row sweeps: fast and simple, but long thin regions on open ground.
};

/// What `RegionField::Build` is asked to do.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct RegionOptions
{
    RegionMethod method = RegionMethod::Watershed;  ///< The partition to use.
    u32 border_cells = 0;  ///< The width in columns of the tile's border band, which is kept apart from the regions.
    u32 min_region_cells = 8;  ///< A connected group of regions with fewer spans than this in all, touching no border
                               ///< band, is removed.
    u32 merge_region_cells = 20;  ///< Regions with at most this many spans are merged into a neighbour when they can.
};

/// Returns whether a region id belongs to the border band.
///
/// - Param region: an id from `RegionField::RegionOf`.
/// - Returns: true when the id is flagged as border.
/// - Fails: never.
inline bool IsBorderRegion(u16 region)
{
    return (region & kBorderRegion) != 0;
}

/// The regions of a tile.
///
/// Region ids run 1 to `RegionCount()` in the order the scan met them, the same for every run; id 0 is the spans that
/// belong to no region (not walkable). Spans in the border band carry the border flag, with ids 1 to 4 for the -X, +X,
/// -Z and +Z bands (later bands win the corners). Layers number the regions so that two regions that lie over one
/// another (share a column) are in different layers; a region joins the layer of a neighbour when it can.
///
/// - Thread-safety: thread-compatible; separate fields are independent.
/// - Ownership: owns its tables.
class RegionField
{
public:
    /// Makes an empty field.
    ///
    /// - Fails: never.
    RegionField() = default;

    /// Divides the walkable surface of a compact field.
    ///
    /// - Param compact: the field, eroded and painted; read during the call only.
    /// - Param options: the method, the border width and the size limits.
    /// - Param out: receives the regions; not null; left empty on a failure.
    /// - Returns: `Ok`; `Budget` when the tile would hold more than `kMaxRegions` regions or `kMaxRegionLayers` layers.
    /// - Ownership: the output is written during the call.
    /// - Fails: as the return says.
    static Status Build(const CompactHeightField& compact, const RegionOptions& options, RegionField* out);

    /// Returns the number of spans the field was made for.
    ///
    /// - Fails: never.
    u32 SpanCount() const { return static_cast<u32>(regions_.Size()); }
    /// Returns the number of regions, not counting the border band.
    ///
    /// - Fails: never.
    u32 RegionCount() const { return region_count_; }
    /// Returns the number of layers.
    ///
    /// - Fails: never.
    u32 LayerCount() const { return layer_count_; }

    /// Returns the region of a span.
    ///
    /// - Param span: the index in the compact field.
    /// - Returns: the id (with `kBorderRegion` for the band), 0 for a span in no region or an index out of range.
    /// - Fails: never.
    u16 RegionOf(u32 span) const { return span < regions_.Size() ? regions_[span] : static_cast<u16>(0); }
    /// Returns the number of spans of a region.
    ///
    /// - Param region: 1 to `RegionCount()`.
    /// - Returns: the count, 0 for an id out of range.
    /// - Fails: never.
    u32 CellCount(u16 region) const { return region >= 1 && region <= region_count_ ? cells_[region] : 0u; }
    /// Returns the area of the spans of a region.
    ///
    /// - Param region: 1 to `RegionCount()`.
    /// - Returns: the area, `kAreaNotWalkable` for an id out of range.
    /// - Fails: never.
    AreaId AreaOf(u16 region) const
    {
        return region >= 1 && region <= region_count_ ? area_[region] : kAreaNotWalkable;
    }
    /// Returns the layer of a region.
    ///
    /// - Param region: 1 to `RegionCount()`.
    /// - Returns: the layer, below `LayerCount()`; 0 for an id out of range.
    /// - Fails: never.
    u32 LayerOf(u16 region) const { return region >= 1 && region <= region_count_ ? layer_[region] : 0u; }

private:
    friend struct RegionBuilder;

    u32 region_count_ = 0;
    u32 layer_count_ = 0;
    Vector<u16> regions_;
    Vector<u32> cells_;
    Vector<u8> area_;
    Vector<u8> layer_;
};

}  // namespace vse::nav
