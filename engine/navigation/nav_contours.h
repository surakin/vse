#pragma once

// The outlines of the regions of one tile: traced along the cell edges, simplified within an error bound, with holes
// joined to their outer outline.

#include "containers/span.h"
#include "containers/vector.h"
#include "navigation/nav_compact.h"
#include "navigation/nav_regions.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The mask of the neighbour region in a contour vertex's flags.
inline constexpr u32 kContourRegionMask = 0xFFFF;

/// Set on a vertex that lies where two border-band regions meet; the polygon stage removes these.
inline constexpr u32 kContourBorderVertex = 0x10000;

/// Set on a vertex whose outgoing edge separates two different areas.
inline constexpr u32 kContourAreaBorder = 0x20000;

/// The largest field, in columns on a side, that contours are built for.
inline constexpr u32 kMaxContourExtent = 704;

/// One corner of a contour, in cells of the compact field (X and Z from its first column's low corner, Y in voxels).
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct ContourVertex
{
    i32 x = 0;      ///< The corner's column coordinate.
    i32 y = 0;      ///< The height in voxels: the highest floor among the cells around the corner.
    i32 z = 0;      ///< The corner's row coordinate.
    u32 flags = 0;  ///< The neighbour region across the edge to the next vertex (0 for a wall or a drop), with the
                    ///< flags above.
};

/// What `ContourSet::Build` is asked to do.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct ContourOptions
{
    f32 max_error = 1.3f;           ///< The farthest a wall edge may stray from the traced outline, in cells; 0 to 64.
    u32 max_edge_cells = 12;        ///< Wall edges longer than this are split; 0 for no limit.
    bool tessellate_walls = true;   ///< Whether edges against walls and drops are split to the limit.
    bool tessellate_areas = false;  ///< Whether edges between areas are split to the limit.
};

/// The outline of one region (with its holes joined in) as a closed loop of vertices.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct Contour
{
    u16 region = 0;  ///< The region the outline belongs to.
    u8 area = 0;     ///< The area of the region.
    u32 first = 0;   ///< The index of its first vertex in the set.
    u32 count = 0;   ///< The number of vertices, at least 3.
};

/// The contours of a tile, one a region (a region whose outline fell below three corners has none).
///
/// Vertices lie on cell corners. Neighbouring regions share the vertices of their common edge: wherever the neighbour
/// of an edge changes, a vertex is kept, so the outlines of two regions agree along the edge between them. Contours
/// are listed by region id.
///
/// - Thread-safety: thread-compatible; separate sets are independent.
/// - Ownership: owns its vertices.
class ContourSet
{
public:
    /// Makes an empty set.
    ///
    /// - Fails: never.
    ContourSet() = default;

    /// Traces and simplifies the outlines of every region.
    ///
    /// - Param compact: the field the regions were made from; read during the call only.
    /// - Param regions: the regions of `compact`; its span count must match.
    /// - Param options: the error and edge limits.
    /// - Param out: receives the set; not null; left empty on a failure.
    /// - Returns: `Ok`; `InvalidParam` for a field larger than `kMaxContourExtent`, regions of another field (another
    ///   span count, or an id above the region count) or an error outside 0 to 64; `Budget` when a trace does not
    ///   close (a field that was changed since the regions) or a hole cannot be joined to its outline by a diagonal
    ///   that crosses nothing.
    /// - Ownership: the output is written during the call.
    /// - Fails: as the return says.
    static Status Build(const CompactHeightField& compact, const RegionField& regions, const ContourOptions& options,
                        ContourSet* out);

    /// Returns the number of contours.
    ///
    /// - Fails: never.
    u32 ContourCount() const { return static_cast<u32>(contours_.Size()); }
    /// Returns the number of vertices of all contours.
    ///
    /// - Fails: never.
    u32 VertexCount() const { return static_cast<u32>(vertices_.Size()); }
    /// Returns a contour.
    ///
    /// - Param index: below `ContourCount()`.
    /// - Returns: the contour.
    /// - Aborts: `index` is out of range.
    const Contour& At(u32 index) const;
    /// Returns the vertices of a contour.
    ///
    /// - Param index: below `ContourCount()`.
    /// - Returns: the vertices in order, empty for an index out of range.
    /// - Fails: never.
    Span<const ContourVertex> Vertices(u32 index) const;

private:
    Vector<Contour> contours_;
    Vector<ContourVertex> vertices_;
};

}  // namespace vse::nav
