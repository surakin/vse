#pragma once

//! Where the depth pictures of a shadow look: the sun's cascades, a spot light's view and a point light's six.
//!
//! Pure functions of a camera, a light and a tile's size; nothing here touches a device. Positions are the render
//! scene's: relative to its render origin. A view's matrix has the conventions of [[renderer::PerspectiveVulkan]]: clip
//! space with Y down and depth 0 at the light's side, and the same faces are front faces.

#include "containers/array.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "renderer/camera.h"
#include "renderer/frame_data.h"
#include "renderer/render_scene.h"
#include "renderer/shadows.h"
#include "types.h"

namespace vse::renderer
{

/// How much of a cascade's length, at its far end, is mixed with the next cascade. The next one covers that part too.
inline constexpr f32 kCascadeBlend = 0.1f;
/// How far the sun's cascade distances lean to logarithmic steps (1) from even ones (0).
inline constexpr f32 kCascadeLogarithmic = 0.7f;
/// The widest half-angle of a spot light's shadow, in radians (80 degrees). A wider cone is lit to its own edge, and
/// what lies beyond this angle is lit without a shadow: a picture of a half space has no finite size.
inline constexpr f32 kMaxSpotShadowAngle = 1.3962634f;
/// The views of a point light.
inline constexpr u32 kPointShadowFaces = 6;

/// One depth picture: what it sees and how large its texels are.
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowView
{
    /// Scene space to the clip space of the tile.
    Mat4 view_projection = Mat4::Identity();
    /// What can cast into the tile, in scene space, for the scene's culls; see [[renderer::ShadowFrustum]].
    Frustum frustum;
    /// The side of a texel: in metres for the sun, and in metres at a distance of one metre along the view's axis for
    /// a spot or point light.
    f32 texel_size = 0.0f;
    /// Distance along the view's axis at depth 0 (nothing nearer to a spot or point light casts): from the light for a
    /// spot or point light, from the center of the cascade's sphere (so it is negative) for the sun.
    f32 near_distance = 0.0f;
    /// Distance along the view's axis at depth 1, measured the same way; a spot or point light's radius.
    f32 far_distance = 0.0f;
    /// Whether `frustum` has no near side.
    bool open_near = false;
    /// Whether the view is a spot or point light's, whose texels grow with the distance from the light.
    bool perspective = false;
    /// Whether no lit point the camera sees can look into it: nothing is culled or drawn for it. It keeps its place
    /// among a light's views.
    bool unused = false;
};

/// One of the sun's cascades.
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowCascade
{
    /// Its depth picture.
    ShadowView view;
    /// The distance along the camera's axis it begins at, the part shared with the cascade before it included.
    f32 near_distance = 0.0f;
    /// The distance along the camera's axis it ends at.
    f32 far_distance = 0.0f;
    /// Where the mix with the next cascade begins, or the fade to no shadow for the last one.
    f32 blend_distance = 0.0f;
    /// The sphere around its part of the camera's view, in scene space, before it is moved to a whole texel.
    BoundingSphere sphere;
};

/// What [[renderer::SunShadowView]] needs.
///
/// - Thread-safety: thread-compatible plain data.
struct SunViewDesc
{
    /// From the surface toward the light, as [[renderer::Light::direction]]; any length but zero.
    Vec3 to_light = Vec3(0, 1, 0);
    /// What must be inside the picture, in scene space.
    BoundingSphere sphere;
    /// The scene's render origin ([[renderer::RenderScene::RenderOrigin]]): texels are counted from the world's own
    /// zero, so they stay where they are when the origin moves.
    Vec3d render_origin = Vec3d(0, 0, 0);
    /// The tile's side in texels.
    u32 tile_size = 0;
    /// Texels along each edge of the tile kept for the filter ([[renderer::ShadowBorder]]).
    u32 border = 1;
    /// Null when the device clamps depth ([[rhi::DeviceCaps::depth_clamp]]): a caster in front of the picture is
    /// flattened onto its near side. Else the box around every caster, in scene space, and the picture's near side
    /// reaches back to it, 10 km at most.
    const Aabb* casters = nullptr;
};

/// Returns the texels along each edge of a tile that a preset's filter may read past the tile's own part of the
/// picture: half the filter, one for the bilinear weights and the normal offset.
///
/// - Param preset: a preset.
/// - Returns: the border, at least 1.
/// - Fails: never.
u32 ShadowBorder(const ShadowPreset& preset);

/// Returns the planes of a shadow view, usable by every cull that takes a frustum.
///
/// - Param view_projection: the view's matrix, or that times an object's transform for the planes in its space.
/// - Param open_near: true for the sun: the near plane is replaced by a second copy of the far one, so a caster between
/// the light and the picture is kept.
/// - Returns: the frustum.
/// - Aborts: as for [[FrustumT::FromViewProjection]].
Frustum ShadowFrustum(const Mat4& view_projection, bool open_near);

/// Splits a range of view distances for the sun's cascades: a mix of logarithmic and even steps
/// ([[renderer::kCascadeLogarithmic]]).
///
/// - Param near_plane: where the first cascade begins; above 0.
/// - Param distance: where the last one ends; above `near_plane`.
/// - Param count: the cascades, 1 to [[renderer::kMaxShadowCascades]].
/// - Returns: `count + 1` increasing distances, from `near_plane` to `distance`; the rest repeat `distance`.
/// - Aborts: an argument is out of range.
Array<f32, kMaxShadowCascades + 1> CascadeSplits(f32 near_plane, f32 distance, u32 count);

/// Returns the smallest sphere centered on the camera's axis around the part of its view between two distances. Its
/// radius depends on the distances and the projection only, never on where the camera is or looks.
///
/// - Param camera: the camera.
/// - Param near_distance: where the part begins along the camera's axis; at least 0.
/// - Param far_distance: where it ends; above `near_distance`.
/// - Returns: the sphere, in the camera's space of positions.
/// - Aborts: the distances are out of range.
BoundingSphere CascadeSphere(const Camera& camera, f32 near_distance, f32 far_distance);

/// Returns the sun's picture of a sphere. The picture is moved to a whole texel of a grid fixed in the world, so an
/// unmoving object is drawn into the same texels wherever the camera and the render origin go.
///
/// - Param desc: the light, the sphere and the tile.
/// - Returns: the view; its frustum has no near side.
/// - Aborts: the direction is zero, the radius is not above 0, or the tile has no room inside its border.
ShadowView SunShadowView(const SunViewDesc& desc);

/// Computes the cascades of a directional light for a camera.
///
/// - Param camera: the camera, without the jitter of temporal anti-aliasing.
/// - Param to_light: the light's [[renderer::Light::direction]]: from the surface toward the light.
/// - Param render_origin: the scene's render origin.
/// - Param preset: the cascades, their tiles and the filter.
/// - Param distance: how far shadows reach, in metres; the camera's far plane ends them if it is nearer.
/// - Param casters: as [[renderer::SunViewDesc::casters]].
/// - Param out: receives the cascades, nearest first. Must not be null.
/// - Returns: how many were written: the preset's count, or 0 when shadows end at or before the camera's near plane,
/// the light has no direction (it gives no light) or the preset has none.
/// - Aborts: as for [[renderer::SunShadowView]].
/// - Ownership: `casters` and `out` are borrowed for the call.
u32 SunCascades(const Camera& camera, const Vec3& to_light, const Vec3d& render_origin, const ShadowPreset& preset,
                f32 distance, const Aabb* casters, Array<ShadowCascade, kMaxShadowCascades>* out);

/// Returns a spot light's picture of its cone, which opens along the negative of its `direction`, or of the part within
/// [[renderer::kMaxSpotShadowAngle]].
///
/// - Param light: a spot light: its `position`, `direction`, `radius` and `outer_cone` are read.
/// - Param tile_size: the tile's side in texels.
/// - Param border: texels along each edge kept for the filter; the cone's edge ends inside them.
/// - Returns: the view.
/// - Aborts: the radius or the cone is not above 0, or the tile has no room inside its border.
ShadowView SpotShadowView(const Light& light, u32 tile_size, u32 border);

/// Returns one of a point light's six pictures, 90 degrees wide plus the border. The faces look along +X, -X, +Y, -Y,
/// +Z and -Z, in that order.
///
/// - Param light: a point light: its `position` and `radius` are read.
/// - Param face: 0 to 5.
/// - Param tile_size: the tile's side in texels.
/// - Param border: texels along each edge kept for the filter.
/// - Returns: the view.
/// - Aborts: `face` is out of range, the radius is not above 0, or the tile has no room inside its border.
ShadowView PointShadowView(const Light& light, u32 face, u32 tile_size, u32 border);

/// Returns what the lighting shaders need to look a point up in a view's tile.
///
/// - Param view: the view.
/// - Param tile: the texels of the depth texture it is drawn into.
/// - Param map_width: the texture's width in texels.
/// - Param map_height: its height.
/// - Param preset: the filter and the normal offset.
/// - Returns: the record; its `range.x` and `range.y` are 0, for the caller of a sun cascade to fill in.
/// - Aborts: the texture has no size or the tile is empty.
ShadowViewData MakeShadowViewData(const ShadowView& view, const rhi::ScissorRect& tile, u32 map_width, u32 map_height,
                                  const ShadowPreset& preset);

/// Returns the texels of the sun's map that a cascade is drawn into ([[renderer::SunMapExtent]]): left to right, then
/// the second row.
///
/// - Param preset: the preset.
/// - Param cascade: the cascade, nearest first.
/// - Returns: the tile.
/// - Fails: never.
rhi::ScissorRect SunTile(const ShadowPreset& preset, u32 cascade);

/// Returns the face of a point light that a direction falls into: that of its largest component, X before Y before Z
/// when two are equal. The shaders decide the same way.
///
/// - Param direction: from the light to the lit point; any length.
/// - Returns: 0 to 5, as for [[renderer::PointShadowView]]; 0 for the zero vector.
/// - Fails: never.
u32 ShadowFaceOf(const Vec3& direction);

/// Returns whether the camera sees any of the space a point light's face serves: its pyramid of 90 degrees out to the
/// light's radius.
///
/// - Param camera: the camera's frustum, its normals inward.
/// - Param light: a point light.
/// - Param face: 0 to 5, as for [[renderer::PointShadowView]].
/// - Returns: false only if no point of the pyramid is inside; true for some faces just outside a corner of the
///   frustum.
/// - Aborts: `face` is out of range.
bool PointFaceSeen(const Frustum& camera, const Light& light, u32 face);

}  // namespace vse::renderer
