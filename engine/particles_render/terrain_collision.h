#pragma once

//! A height field a particle can hit: the terrain's own height texture, read the same way on the CPU and in the GPU
//! simulation shader.
//!
//! The surface is the bilinear interpolation of the 16-bit samples, `origin.y + range_min + h * range_span` with `h`
//! in `[0, 1]`; the normal comes from four height taps one cell away. A segment hits the surface where it goes from
//! above it to below it (the heights of its two ends decide; a segment with an end outside the map hits nothing), and a
//! segment that starts below the surface starts inside. [[particles_render::TerrainCollision]] is the
//! [[particles::CollisionWorld]] of the CPU simulator; the GPU simulator takes the numbers of
//! [[particles_render::GpuTerrainCollider]] and the texture itself.

#include "math/vector.h"
#include "particles/particle_collision.h"
#include "particles/particle_status.h"
#include "renderer/terrain_source.h"
#include "renderer/texture.h"
#include "types.h"

namespace vse::particles_render
{

/// The numbers of a height field in the layout the particle compute shader reads.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuTerrainCollider
{
    f32 origin[3] = {};     ///< The world position of sample (0, 0), at the height of range value 0 minus `range_min`.
    f32 cell = 1.0f;        ///< Metres between samples.
    f32 inv_cell = 1.0f;    ///< One over `cell`.
    u32 samples_x = 0;      ///< Samples across.
    u32 samples_z = 0;      ///< Samples down.
    f32 range_min = 0.0f;   ///< The height of sample value 0.
    f32 range_span = 1.0f;  ///< The height of sample value 65535 minus that of 0.
};

/// A height field as a collision world.
///
/// - Thread-safety: thread-compatible; the queries are const and may run on many threads at once.
/// - Ownership: shares the height texture and reads its kept pixels through a cached pointer, so the texture must not
///   be destroyed or made again while this object lives (a device reset keeps the pixels).
class TerrainCollision final : public particles::CollisionWorld
{
public:
    /// Makes the collision from a height texture.
    ///
    /// - Param height: a texture of format `R16_UNorm` that keeps its pixels (level 0 is read).
    /// - Param samples_x: samples across, 2 or more, equal to the texture's width.
    /// - Param samples_z: samples down, 2 or more, equal to the texture's height.
    /// - Param cell_size: metres between samples, above 0 and finite.
    /// - Param range_min: the height of sample value 0.
    /// - Param range_max: the height of sample value 65535, above `range_min`.
    /// - Param origin: where sample (0, 0) is in the world (its height is added to the range).
    /// - Returns: `Ok`, or `InvalidParam` for a texture of another format or size or one without its pixels, or a
    ///   number that is not finite or out of range.
    /// - Ownership: shares `height`.
    /// - Fails: as returned; the object is left empty.
    particles::Status Make(const renderer::GpuTexturePtr& height, u32 samples_x, u32 samples_z, f32 cell_size,
                           f32 range_min, f32 range_max, const Vec3& origin);

    /// Makes the collision from a terrain source (its height texture, size and range), placed at `origin`.
    ///
    /// - Param source: a source with a height texture.
    /// - Param origin: where sample (0, 0) is in the world.
    /// - Returns: as `Make`.
    /// - Ownership: shares the source's height texture.
    /// - Fails: as `Make`.
    particles::Status Make(const renderer::TerrainSource& source, const Vec3& origin);

    /// Returns the numbers the shader reads; zeros for an empty object.
    ///
    /// - Fails: never.
    const GpuTerrainCollider& Collider() const { return collider_; }

    /// Returns the texture the shader reads (null for an empty object).
    ///
    /// - Fails: never.
    const renderer::GpuTexturePtr& Texture() const { return height_; }

    /// The height of the surface at a point.
    ///
    /// - Param x: the world x.
    /// - Param z: the world z.
    /// - Param inside: receives whether the point is on the map; not null.
    /// - Returns: the world height, or 0 outside the map.
    /// - Ownership: `inside` is the caller's.
    /// - Aborts: `inside` is null.
    /// - Fails: never.
    f32 HeightAt(f32 x, f32 z, bool* inside) const;

    void Raycast(const particles::CollisionSegment& segment, particles::CollisionHit* hit) const override;

private:
    f32 Texel(u32 x, u32 z) const;
    f32 HeightClamped(f32 x, f32 z) const;

    renderer::GpuTexturePtr height_;
    const byte* texels_ = nullptr;
    u32 row_bytes_ = 0;
    GpuTerrainCollider collider_;
};

}  // namespace vse::particles_render
