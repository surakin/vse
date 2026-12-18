#pragma once

// The compact height field of one tile: the walkable spans of the solid field packed by column with links to the
// neighbours, shrunk by the agent's radius, with areas painted in.

#include "containers/span.h"
#include "containers/vector.h"
#include "navigation/nav_types.h"
#include "navigation/nav_voxel.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The value of a link that goes nowhere.
inline constexpr u8 kNoLink = 0xFF;

/// The most walkable spans a column of a compact field may hold.
inline constexpr u32 kMaxLayers = 254;

/// The most corners an area volume's polygon may have.
inline constexpr u32 kMaxVolumeVertices = 16;

/// One walkable surface: the voxel height of its floor, the free height above it, its area and the layer of the span it
/// reaches in each of the four neighbour columns.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct CompactSpan
{
    u16 y = 0;       ///< The height of the floor in voxels (the top of the solid span below).
    u16 height = 0;  ///< The free voxels above the floor, up to the next solid span (65,535 when nothing is above).
    u8 area = 0;     ///< The area of the surface; `kAreaNotWalkable` once erosion or a volume has removed it.
    u8 link[4] = {kNoLink, kNoLink, kNoLink, kNoLink};  ///< The layer reached in the columns at -X, +Z, +X, -Z.
};

/// The shape of an area volume.
enum class VolumeShape : u8
{
    Box,       ///< An axis-aligned box in world space.
    Cylinder,  ///< An upright cylinder.
    Polygon,   ///< A convex polygon on the ground plane, extruded between two heights.
};

/// A region of the world that sets the area of the walkable surfaces inside it (water, a road, a door, a no-go zone).
/// Make one with `MakeBoxVolume`, `MakeCylinderVolume` or `MakePolygonVolume`.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct AreaVolume
{
    VolumeShape shape = VolumeShape::Box;  ///< Which of the fields below the shape reads.
    AreaId area = kAreaGround;             ///< The area the surfaces inside get.
    f32 min_y = 0.0f;                      ///< The bottom of the volume, in metres.
    f32 max_y = 0.0f;                      ///< The top of the volume, in metres.
    Vec3 min = Vec3(0.0f, 0.0f, 0.0f);     ///< A box's minimum corner; a cylinder's centre.
    Vec3 max = Vec3(0.0f, 0.0f, 0.0f);     ///< A box's maximum corner.
    f32 radius = 0.0f;                     ///< A cylinder's radius.
    u32 vertex_count = 0;                  ///< A polygon's corner count.
    Vec3 vertices[kMaxVolumeVertices];     ///< A polygon's corners (X and Z are used).
};

/// Makes a box volume.
///
/// - Param box: the box in world space; finite and not empty.
/// - Param area: the area to paint; below `kMaxAreas`.
/// - Param out: receives the volume; not null.
/// - Returns: `Ok`, or `InvalidParam` for a box that is empty or not finite or an area out of range.
/// - Ownership: the output is written during the call.
/// - Fails: `InvalidParam` as above.
Status MakeBoxVolume(const Aabb& box, AreaId area, AreaVolume* out);

/// Makes a cylinder volume.
///
/// - Param centre: the middle of the base on the ground plane (its Y is ignored).
/// - Param radius: above zero.
/// - Param min_y: the bottom, in metres.
/// - Param max_y: the top; above `min_y`.
/// - Param area: the area to paint; below `kMaxAreas`.
/// - Param out: receives the volume; not null.
/// - Returns: `Ok`, or `InvalidParam` for a number that is not finite or out of range.
/// - Ownership: the output is written during the call.
/// - Fails: `InvalidParam` as above.
Status MakeCylinderVolume(const Vec3& centre, f32 radius, f32 min_y, f32 max_y, AreaId area, AreaVolume* out);

/// Makes a convex polygon volume.
///
/// - Param vertices: the corners on the ground plane, in either winding; 3 to `kMaxVolumeVertices` of them, finite,
///   convex and not degenerate.
/// - Param min_y: the bottom, in metres.
/// - Param max_y: the top; above `min_y`.
/// - Param area: the area to paint; below `kMaxAreas`.
/// - Param out: receives the volume; not null.
/// - Returns: `Ok`, or `InvalidParam` for too few or too many corners, a polygon that is not convex or has no area, or
///   a number that is not finite or out of range.
/// - Ownership: `vertices` is read during the call; the output is written.
/// - Fails: `InvalidParam` as above.
Status MakePolygonVolume(Span<const Vec3> vertices, f32 min_y, f32 max_y, AreaId area, AreaVolume* out);

/// Returns the agent's radius in voxel widths, rounded up: the distance erosion keeps from walls and drops.
///
/// - Param agent: a valid agent type.
/// - Param cell_size: the voxel width in metres, above zero.
/// - Returns: the radius in cells, at least 1.
/// - Fails: never.
u32 RadiusCells(const AgentType& agent, f32 cell_size);

/// The walkable spans of a tile, packed by column.
///
/// Two spans in neighbouring columns are linked when the opening between them is at least the agent's height and their
/// floors differ by no more than its climb. Column order is rows first (by Z, then X) and spans in a column run from
/// the bottom up; span indices follow that order. The distance of erosion is measured in chamfer units, 2 for a step
/// along a column and 3 for a diagonal one.
///
/// - Thread-safety: thread-compatible; separate fields are independent.
/// - Ownership: owns its spans.
class CompactHeightField
{
public:
    /// Makes an empty field.
    ///
    /// - Fails: never.
    CompactHeightField() = default;

    /// Packs the walkable spans of a solid field and links them.
    ///
    /// - Param solid: a field made by `SolidHeightField::Create`, usually filtered.
    /// - Param out: receives the field; not null; left empty on a failure.
    /// - Returns: `Ok`; `InvalidParam` for a solid field that was never made; `Budget` when a column holds more than
    ///   `kMaxLayers` walkable spans.
    /// - Ownership: `solid` is read during the call only; the output is written.
    /// - Fails: as the return says.
    static Status Build(const SolidHeightField& solid, CompactHeightField* out);

    /// Writes, for every span, its distance to the nearest edge of the walkable surface in chamfer units, saturating at
    /// 255. An edge span is one with a missing link or a neighbour that is not walkable; its distance is 0.
    ///
    /// - Param out: receives one value a span, in span order, replacing its contents; not null.
    /// - Ownership: `out` is written during the call.
    /// - Fails: never.
    void BorderDistances(Vector<u8>* out) const;

    /// Clears the area of every span nearer to an edge than the radius: a span stays when its distance is at least
    /// twice the radius in cells. Run before painting no-go volumes that should not widen.
    ///
    /// - Param radius_cells: from `RadiusCells`; 0 changes nothing. Distances saturate at 255 units, so a radius over
    /// 127
    ///   cells erodes as 127 does.
    /// - Fails: never.
    void ErodeWalkableArea(u32 radius_cells);

    /// Sets the area of the walkable spans inside each volume, in list order: a later volume overwrites an earlier one.
    /// A span is inside when its column's centre and its floor height are. Spans that are not walkable keep their area.
    ///
    /// - Param volumes: the volumes to apply.
    /// - Fails: never.
    void PaintVolumes(Span<const AreaVolume> volumes);

    /// Replaces the area of each walkable span with the median of the areas in its 3 by 3 neighbourhood (a missing or
    /// non-walkable neighbour counts as the span's own area), which removes single-cell noise.
    ///
    /// - Fails: never.
    void MedianFilterAreas();

    /// Returns the width of the field in columns.
    ///
    /// - Fails: never.
    u32 Width() const { return width_; }
    /// Returns the depth of the field in columns.
    ///
    /// - Fails: never.
    u32 Depth() const { return depth_; }
    /// Returns the number of spans.
    ///
    /// - Fails: never.
    u32 SpanCount() const { return static_cast<u32>(spans_.Size()); }

    /// Copies the field (a field is never copied by accident: its containers are not copyable).
    ///
    /// - Param out: receives the copy, replacing what it held; not null.
    /// - Ownership: the copy owns its own storage.
    /// - Fails: never.
    void Clone(CompactHeightField* out) const;

    /// Returns the number of spans whose area is not `kAreaNotWalkable`.
    ///
    /// - Fails: never.
    u32 WalkableCount() const;
    /// Returns the agent's height in voxels used for the links.
    ///
    /// - Fails: never.
    i32 AgentHeightVoxels() const { return agent_height_; }
    /// Returns the world position of the low corner of column (0, 0) at height 0.
    ///
    /// - Fails: never.
    Vec3 Origin() const { return origin_; }
    /// Returns the width of a column in metres.
    ///
    /// - Fails: never.
    f32 CellSize() const { return cell_size_; }
    /// Returns the height of a voxel in metres.
    ///
    /// - Fails: never.
    f32 CellHeight() const { return cell_height_; }
    /// Returns the climb in voxels used for the links.
    ///
    /// - Fails: never.
    i32 ClimbVoxels() const { return climb_; }

    /// Returns the index of the lowest span of a column.
    ///
    /// - Param x: the column, below `Width()`.
    /// - Param z: the row, below `Depth()`.
    /// - Returns: the index, or `kNoSpan` for an empty column or a position outside the field.
    /// - Fails: never.
    u32 First(u32 x, u32 z) const
    {
        return x < width_ && z < depth_ && count_[Column(x, z)] != 0 ? first_[Column(x, z)] : kNoSpan;
    }
    /// Returns the number of spans in a column.
    ///
    /// - Param x: the column, below `Width()`.
    /// - Param z: the row, below `Depth()`.
    /// - Returns: the count, 0 for a position outside the field.
    /// - Fails: never.
    u32 Count(u32 x, u32 z) const { return x < width_ && z < depth_ ? count_[Column(x, z)] : 0u; }
    /// Returns a span.
    ///
    /// - Param index: below `SpanCount()`.
    /// - Returns: the span.
    /// - Aborts: `index` is out of range.
    const CompactSpan& At(u32 index) const;
    /// Returns the span that a span is linked to in a direction.
    ///
    /// - Param x: the column of the span.
    /// - Param z: the row of the span.
    /// - Param span: the span's index.
    /// - Param dir: 0 for -X, 1 for +Z, 2 for +X, 3 for -Z.
    /// - Returns: the neighbour's index, or `kNoSpan` when there is no link.
    /// - Fails: never.
    u32 Neighbor(u32 x, u32 z, u32 span, u32 dir) const;

    /// Returns the world position of the middle of a column's floor.
    ///
    /// - Param x: the column.
    /// - Param z: the row.
    /// - Param span: the span's index.
    /// - Returns: the position.
    /// - Fails: never.
    Vec3 Position(u32 x, u32 z, u32 span) const;

private:
    usize Column(u32 x, u32 z) const { return static_cast<usize>(z) * width_ + x; }

    u32 width_ = 0;
    u32 depth_ = 0;
    i32 agent_height_ = 0;
    i32 climb_ = 0;
    Vec3 origin_;
    f32 cell_size_ = 0.0f;
    f32 cell_height_ = 0.0f;
    Vector<u32> first_;
    Vector<u8> count_;
    Vector<CompactSpan> spans_;
};

}  // namespace vse::nav
