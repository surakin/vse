#pragma once

//! The scene a frame is built from: a fixed-capacity list of objects and lights with stable ids. The renderer draws
//! from this list; programs that use the ECS fill it with `scene::MakeRenderSyncSystem` (module `engine/scene`), which
//! mirrors entities into it and touches it only for what changed. The renderer's own tests build it directly.

#include "containers/array.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "renderer/bounds.h"
#include "renderer/frustum.h"
#include "renderer/instance_set.h"
#include "renderer/instance_tree.h"
#include "renderer/mesh.h"
#include "renderer/terrain_material.h"
#include "renderer/terrain_source.h"
#include "types.h"

namespace vse::renderer
{

/// A generation-checked reference to an object in a [[renderer::RenderScene]], like an RHI handle: the all-zero value
/// is invalid, and an id whose object was removed no longer matches even if its slot is reused.
///
/// - Thread-safety: thread-safe plain value.
struct ObjectId
{
    /// The slot in the scene.
    u32 index = 0;
    /// The slot's generation when the id was made; 0 means invalid.
    u32 generation = 0;

    /// Returns whether this is not the invalid (all-zero) id; a valid-looking id can still be stale.
    /// - Fails: never.
    constexpr bool IsValid() const { return generation != 0; }
    /// Returns whether both ids name the same object.
    constexpr bool operator==(const ObjectId& o) const { return index == o.index && generation == o.generation; }
    /// Returns whether the ids differ.
    constexpr bool operator!=(const ObjectId& o) const { return !(*this == o); }
};

/// A generation-checked reference to a light in a [[renderer::RenderScene]]; see [[renderer::ObjectId]].
///
/// - Thread-safety: thread-safe plain value.
struct LightId
{
    /// The slot in the scene.
    u32 index = 0;
    /// The slot's generation when the id was made; 0 means invalid.
    u32 generation = 0;

    /// Returns whether this is not the invalid (all-zero) id.
    /// - Fails: never.
    constexpr bool IsValid() const { return generation != 0; }
    /// Returns whether both ids name the same light.
    constexpr bool operator==(const LightId& o) const { return index == o.index && generation == o.generation; }
    /// Returns whether the ids differ.
    constexpr bool operator!=(const LightId& o) const { return !(*this == o); }
};

/// Bits for [[renderer::RenderObject::flags]].
namespace ObjectFlags
{
/// The object is skipped by culling and never drawn.
inline constexpr u32 kHidden = 1u << 0;
/// The object is drawn but casts no shadow (a weapon held in front of the camera).
inline constexpr u32 kNoShadow = 1u << 1;
/// The object casts a shadow but is not drawn (the player's own body seen from its eyes). With `kNoShadow` it does
/// neither.
inline constexpr u32 kShadowOnly = 1u << 2;
/// The bits that keep an object out of the picture: `kHidden` and `kShadowOnly`.
inline constexpr u32 kNotDrawn = kHidden | kShadowOnly;
}  // namespace ObjectFlags

/// What to give [[renderer::RenderScene::AddObject]].
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: `mesh` is borrowed and must outlive the object.
struct RenderObjectDesc
{
    /// The geometry; must not be null.
    const GpuMesh* mesh = nullptr;
    /// The material, an id assigned by the material system (0 is "none" until it exists).
    u32 material = 0;
    /// Object-space to world-space transform; affine.
    Mat4 transform = Mat4::Identity();
    /// `ObjectFlags` bits.
    u32 flags = 0;
    /// The joint palette of a skinned mesh: `joint_count` row-major 3x4 matrices (12 `f32` each, the animation
    /// runtime's `SkeletonInstance::palette`). Null for a rigid mesh. Borrowed: the memory must stay valid, and hold
    /// the pose to draw, until the frame that reads it has been prepared; the renderer copies it into the frame's
    /// palette buffer then and keeps no pointer to it afterwards.
    const f32* joint_matrices = nullptr;
    /// The number of matrices at `joint_matrices`; at most 256.
    u32 joint_count = 0;
    /// The weights of a mesh's morph targets, one per target from target 0; null for none, which
    /// draws the base shape. Borrowed like `joint_matrices`: valid until the frame that reads it has been prepared.
    const f32* morph_weights = nullptr;
    /// The number of weights at `morph_weights`; at most the mesh's target count.
    u32 morph_weight_count = 0;
    /// Scales the mesh's bind-pose bounds about their center for culling (1 = as authored). A pose can move vertices
    /// outside the bind-pose box; the game sets this above 1 for a clip that does.
    f32 skin_bounds_scale = 1.0f;
    /// The first index drawn (a range of the mesh: one material slot). With `index_count` 0 the whole mesh is drawn.
    u32 first_index = 0;
    /// The number of indices drawn from `first_index`; 0 draws every index of the mesh. The range must lie inside
    /// the mesh (`AddObject` aborts otherwise).
    u32 index_count = 0;
};

/// One object in a scene, as stored.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: `mesh` is borrowed.
struct RenderObject
{
    /// The geometry.
    const GpuMesh* mesh = nullptr;
    /// The material id.
    u32 material = 0;
    /// Object-space to world-space transform.
    Mat4 transform = Mat4::Identity();
    /// `ObjectFlags` bits.
    u32 flags = 0;
    /// World-space bounds, kept in step with `transform` by the scene.
    Bounds bounds;
    /// The joint palette of a skinned mesh: `joint_count` row-major 3x4 matrices (12 `f32` each, the animation
    /// runtime's `SkeletonInstance::palette`). Null for a rigid mesh. Borrowed: the memory must stay valid, and hold
    /// the pose to draw, until the frame that reads it has been prepared; the renderer copies it into the frame's
    /// palette buffer then and keeps no pointer to it afterwards.
    const f32* joint_matrices = nullptr;
    /// The number of matrices at `joint_matrices`; at most 256.
    u32 joint_count = 0;
    /// The weights of a mesh's morph targets, one per target from target 0; null for none, which
    /// draws the base shape. Borrowed like `joint_matrices`: valid until the frame that reads it has been prepared.
    const f32* morph_weights = nullptr;
    /// The number of weights at `morph_weights`; at most the mesh's target count.
    u32 morph_weight_count = 0;
    /// Scales the mesh's bind-pose bounds about their center for culling (1 = as authored). A pose can move vertices
    /// outside the bind-pose box; the game sets this above 1 for a clip that does.
    f32 skin_bounds_scale = 1.0f;
    /// The first index drawn; see [[renderer::RenderObjectDesc::first_index]].
    u32 first_index = 0;
    /// The number of indices drawn; 0 draws the whole mesh.
    u32 index_count = 0;
};

/// The kind of a light.
enum class LightType : u8
{
    Directional = 0,  ///< Infinitely far away; only `direction` matters.
    Point,            ///< A point with a radius of influence.
    Ambient,          ///< A uniform light from every direction; only `color` and `intensity` matter.
    Spot,             ///< A point light limited to a cone around `-direction`.
};

/// A light. Directional and ambient lights are lit by the fullscreen part of the deferred lighting pass, point lights
/// by light volumes (see [[renderer::LightingPass]]).
///
/// - Thread-safety: thread-compatible plain data.
struct Light
{
    /// Directional, point or ambient.
    LightType type = LightType::Directional;
    /// Linear RGB color; `intensity` scales it. For an ambient light this is the whole light.
    Vec3 color = Vec3(1, 1, 1);
    /// Scale applied to `color`; not negative.
    f32 intensity = 1.0f;
    /// For a directional light, the unit vector from the surface toward the light.
    Vec3 direction = Vec3(0, 1, 0);
    /// For a point light, the world position.
    Vec3 position = Vec3(0, 0, 0);
    /// For a point light, the distance at which its contribution reaches exactly zero (see
    /// [[renderer::PointLightAttenuation]]); greater than zero.
    f32 radius = 1.0f;
    /// For a spot light, the half-angle in radians inside which it is at full strength; at least 0, below `outer_cone`.
    ///
    /// A spot light shines along `-direction` (the direction from the surface toward the light, as for a directional
    /// light); its position and radius are a point light's.
    f32 inner_cone = 0.0f;
    /// For a spot light, the half-angle in radians beyond which it gives nothing; above `inner_cone`, at most pi/2.
    f32 outer_cone = 0.7853981634f;
    /// Whether the light casts shadows when the `shadows` render setting is on; an ambient light never does.
    bool casts_shadows = true;
};

/// A generation-checked reference to a terrain in a [[renderer::RenderScene]]; see [[renderer::ObjectId]].
///
/// - Thread-safety: thread-safe plain value.
struct TerrainId
{
    /// The slot in the scene.
    u32 index = 0;
    /// The slot's generation when the id was made; 0 means invalid.
    u32 generation = 0;

    /// Returns whether this is not the invalid (all-zero) id.
    /// - Fails: never.
    constexpr bool IsValid() const { return generation != 0; }
    /// Returns whether both ids name the same terrain.
    constexpr bool operator==(const TerrainId& o) const { return index == o.index && generation == o.generation; }
    /// Returns whether the ids differ.
    constexpr bool operator!=(const TerrainId& o) const { return !(*this == o); }
};

/// What a terrain in a scene is: its data, its surface and where it stands.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: shares the source and the material's textures.
struct TerrainObject
{
    TerrainSourcePtr source;        ///< The height map's data; must be valid.
    TerrainMaterial material;       ///< The surface.
    Mat4 world = Mat4::Identity();  ///< Terrain space to world space: a translation and a turn about y
                                    ///< ([[renderer::TerrainWorldValid]]).
    u32 flags = 0;                  ///< `ObjectFlags` bits; `kNotDrawn` skips the terrain.
};

/// A generation-checked reference to an instanced mesh in a [[renderer::RenderScene]]; see [[renderer::ObjectId]].
///
/// - Thread-safety: thread-safe plain value.
struct InstancedId
{
    /// The slot in the scene.
    u32 index = 0;
    /// The slot's generation when the id was made; 0 means invalid.
    u32 generation = 0;

    /// Returns whether this is not the invalid (all-zero) id.
    /// - Fails: never.
    constexpr bool IsValid() const { return generation != 0; }
    /// Returns whether both ids name the same instanced mesh.
    constexpr bool operator==(const InstancedId& o) const { return index == o.index && generation == o.generation; }
    /// Returns whether the ids differ.
    constexpr bool operator!=(const InstancedId& o) const { return !(*this == o); }
};

/// The meshes and the material slots a tree entry of an [[renderer::InstancedObject]] can name.
inline constexpr u32 kMaxSceneTreeMeshes = 16;

/// An instanced mesh in a scene: one mesh and material drawn at every instance of a set, or a hierarchy of instanced
/// nodes (an [[renderer::InstanceTree]]) drawn with the meshes and materials its nodes name.
///
/// The set's own transform is a place, a unit rotation and a uniform scale (`position`, `rotation`, `scale`); the
/// instances are in the set's space, so moving the entity that owns the set moves them all without touching the set.
/// Each frame the visible instances are culled, composed with that transform and written to the frame's instance
/// buffer, and drawn in one draw.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: shares `set` (do not edit it while a frame is being prepared); `mesh` is borrowed and must outlive the
///   object.
struct InstancedObject
{
    InstanceSetPtr set;             ///< The instances; null for a tree entry; the scene keeps a share.
    const GpuMesh* mesh = nullptr;  ///< The geometry (a rigid mesh without vertex colors); must not be null for a set.
    u32 material = 0;               ///< A material made with `GBufferOptions::instanced`.
    /// A hierarchy to draw instead of a set (exactly one of `set` and `tree` is set); the scene keeps a share. Its
    /// world transforms must be current ([[renderer::InstanceTree::UpdateWorldTransforms]]) when a frame is prepared.
    InstanceTreePtr tree;
    /// The geometry of tree mesh `i`, for `i` below the tree's mesh count (at most `kMaxSceneTreeMeshes`): rigid, in
    /// the standard layout, without vertex colors; borrowed, as `mesh` is.
    Array<const GpuMesh*, kMaxSceneTreeMeshes> tree_meshes = {};
    /// The material (made with `GBufferOptions::instanced`) of material slot `i`, for the slots below
    /// `kMaxSceneTreeMeshes`; a node naming a higher slot is not drawn.
    Array<u32, kMaxSceneTreeMeshes> tree_materials = {};
    Vec3 position = Vec3(0, 0, 0);  ///< Where the set's origin is, in scene space.
    Quaternion rotation;            ///< The set's rotation; a unit quaternion.
    f32 scale = 1.0f;               ///< The set's uniform scale; above 0.
    f32 max_distance = 0.0f;        ///< Instances farther than this (in scene space) are not drawn; 0 for no limit.
    f32 min_size_ratio = 0.0f;  ///< Instances smaller than this fraction of their distance are not drawn; 0 for none.
    u32 flags = 0;              ///< `ObjectFlags` bits; `kNotDrawn` skips the set.
};

/// The most lights a scene or a [[renderer::FrameResources]] can hold: 16384.
///
/// A light is 48 bytes in the light buffer, so that is 768 KiB per frame slot. Asking for more aborts; a frame with
/// more visible lights than the buffer holds reports the excess in [[renderer::LightSummary::dropped]] and logs an
/// error.
inline constexpr u32 kMaxLights = 16384;

/// How many objects and lights a scene can hold.
///
/// - Thread-safety: thread-compatible plain data.
struct RenderSceneDesc
{
    /// Capacity for objects, at least 1.
    u32 max_objects = 1024;
    /// Capacity for lights, from 1 to [[renderer::kMaxLights]].
    u32 max_lights = 64;
    /// Capacity for terrains; 0 for a scene with none.
    u32 max_terrains = 8;
    /// Capacity for instanced meshes; 0 for a scene with none.
    u32 max_instanced = 64;
};

/// A fixed-capacity list of objects and lights.
///
/// Storage is allocated once at construction, so adding and removing never allocates or moves anything and slot
/// numbers stay valid for the life of an object. Objects are found by [[renderer::ObjectId]]; the frame iterates slots
/// (see [[renderer::RenderScene::SlotCount]]) and skips the dead ones.
///
/// - Thread-safety: thread-compatible; reading from several threads at once is fine while nobody writes.
/// - Ownership: owns its storage; the meshes the objects point at are borrowed and must outlive them.
class RenderScene
{
public:
    /// Allocates the storage.
    ///
    /// - Param desc: capacities; both at least 1.
    /// - Aborts: a capacity is 0.
    explicit RenderScene(const RenderSceneDesc& desc);
    /// Frees the object and light lists.
    ~RenderScene();
    RenderScene(const RenderScene&) = delete;
    RenderScene& operator=(const RenderScene&) = delete;

    /// Adds an object and computes its world bounds.
    ///
    /// - Param desc: the object.
    /// - Returns: its id, or the invalid id (nothing added) if the scene is full.
    /// - Fails: reported through the return value.
    /// - Aborts: `desc.mesh` is null or empty.
    ObjectId AddObject(const RenderObjectDesc& desc);

    /// Removes an object; its id and every copy of it become stale.
    ///
    /// - Param id: a live object.
    /// - Aborts: `id` is invalid or stale.
    void RemoveObject(ObjectId id);

    /// Moves an object and recomputes its world bounds.
    ///
    /// - Param id: a live object.
    /// - Param transform: the new object-space to world-space transform; affine.
    /// - Aborts: `id` is invalid or stale.
    void SetTransform(ObjectId id, const Mat4& transform);

    /// Marks an object as moved without a path: its next frame has no motion of its own (a teleport).
    ///
    /// - Param id: the object.
    /// - Aborts: the id is invalid or stale.
    void ResetMotion(ObjectId id);

    /// Names a slot's object for as long as its motion continues.
    ///
    /// - Param slot: a live object slot.
    /// - Returns: a value that changes when the slot gets another object and on `ResetMotion`.
    /// - Aborts: the slot is out of range.
    u64 ObjectMotionKey(u32 slot) const;

    /// Names a slot's instanced object.
    ///
    /// - Param slot: a live instanced slot.
    /// - Returns: a value that changes when the slot gets another instanced object.
    /// - Aborts: the slot is out of range.
    u64 InstancedMotionKey(u32 slot) const;

    /// Says where the scene's coordinates are measured from, for a scene that moves its origin with the camera. Motion
    /// vectors take the difference from the previous frame into account.
    ///
    /// - Param origin: the origin, in the host's world.
    /// - Fails: never.
    void SetRenderOrigin(const Vec3d& origin) { render_origin_ = origin; }

    /// Returns what `SetRenderOrigin` last said; zero at first.
    ///
    /// - Fails: never.
    Vec3d RenderOrigin() const { return render_origin_; }
    /// Replaces an object's flag bits.
    ///
    /// - Param id: a live object.
    /// - Param flags: `ObjectFlags` bits.
    /// - Aborts: `id` is invalid or stale.
    void SetFlags(ObjectId id, u32 flags);

    /// Replaces the borrowed joint palette of a skinned object (see [[renderer::RenderObjectDesc::joint_matrices]]) and
    /// bounds it by the pose, as [[renderer::RenderScene::UpdatePoseBounds]].
    ///
    /// - Param id: a live object whose mesh has a skin stream.
    /// - Param matrices: `count` 3x4 matrices, or null to draw nothing until a palette is set.
    /// - Param count: from 1 to 256 when `matrices` is not null.
    /// - Aborts: `id` is invalid or stale, or the mesh is rigid.
    /// - Thread-safety: thread-compatible.
    void SetJointMatrices(ObjectId id, const f32* matrices, u32 count);

    /// Bounds a skinned object by its palette as it is now ([[renderer::GpuMesh::PosedBounds]] under its transform);
    /// call it after the palette's matrices change in place (the scene borrows them and cannot see that). The palette
    /// is read here, in [[renderer::RenderScene::AddObject]] and in [[renderer::RenderScene::SetJointMatrices]] only;
    /// `SetTransform` reuses the bounds they computed.
    /// `scene::RenderSync` calls it for every skinned entity each frame. Without joint bounds, a palette or a usable
    /// pose, the object keeps its bind-pose bounds (scaled by `skin_bounds_scale`). A rigid object is left alone.
    ///
    /// - Param id: a live object.
    /// - Aborts: `id` is invalid or stale.
    /// - Thread-safety: thread-compatible.
    void UpdatePoseBounds(ObjectId id);

    /// Replaces the borrowed morph weights of an object (see [[renderer::RenderObjectDesc::morph_weights]]).
    ///
    /// - Param id: a live object.
    /// - Param weights: `count` weights from target 0, or null for the base shape.
    /// - Param count: at most the mesh's morph target count when `weights` is not null.
    /// - Aborts: `id` is invalid or stale, or `count` is above the mesh's target count.
    /// - Thread-safety: thread-compatible.
    void SetMorphWeights(ObjectId id, const f32* weights, u32 count);

    /// Looks an object up.
    ///
    /// - Param id: any id.
    /// - Returns: the object, or null if `id` is invalid or stale. The pointer stays valid until the object is removed.
    /// - Fails: reported through the return value.
    /// - Ownership: borrowed from the scene.
    const RenderObject* FindObject(ObjectId id) const;

    /// Returns the number of live objects.
    u32 ObjectCount() const { return object_count_; }
    /// Returns the capacity for objects.
    u32 ObjectCapacity() const { return object_capacity_; }
    /// Returns the number of slots ever used: slot numbers below this may hold an object (see
    /// [[renderer::RenderScene::SlotAlive]]).
    u32 SlotCount() const { return slots_used_; }
    /// Returns whether a slot holds a live object.
    /// - Aborts: `slot` is not below [[renderer::RenderScene::SlotCount]].
    bool SlotAlive(u32 slot) const;
    /// Returns the object in a live slot.
    /// - Aborts: `slot` is out of range or dead.
    const RenderObject& ObjectAt(u32 slot) const;

    /// Adds a light.
    ///
    /// - Param light: the light; a point light needs a positive radius.
    /// - Returns: its id, or the invalid id if the scene is full.
    /// - Fails: reported through the return value.
    /// - Aborts: a point light has a radius that is not positive, or an intensity below zero, or any value of the light
    /// is not finite.
    LightId AddLight(const Light& light);

    /// Removes a light; its id becomes stale.
    ///
    /// - Param id: a live light.
    /// - Aborts: `id` is invalid or stale.
    void RemoveLight(LightId id);

    /// Replaces a light.
    ///
    /// - Param id: a live light.
    /// - Param light: the new values, checked as for [[renderer::RenderScene::AddLight]].
    /// - Aborts: `id` is invalid or stale, or `light` is invalid.
    void SetLight(LightId id, const Light& light);

    /// Looks a light up.
    ///
    /// - Param id: any id.
    /// - Returns: the light, or null if `id` is invalid or stale.
    /// - Fails: reported through the return value.
    /// - Ownership: borrowed from the scene; valid until the light is removed.
    const Light* FindLight(LightId id) const;

    /// Returns the number of live lights.
    u32 LightCount() const { return light_count_; }
    /// Returns the number of light slots ever used.
    u32 LightSlotCount() const { return light_slots_used_; }
    /// Returns whether a light slot is live.
    /// - Aborts: `slot` is not below [[renderer::RenderScene::LightSlotCount]].
    bool LightSlotAlive(u32 slot) const;
    /// Returns the light in a live slot.
    /// - Aborts: `slot` is out of range or dead.
    const Light& LightAt(u32 slot) const;

    /// Adds a terrain.
    ///
    /// - Param terrain: the terrain; its source must be valid and its world a valid placement.
    /// - Returns: its id, or the invalid id if the scene holds `max_terrains` already.
    /// - Fails: reported through the return value.
    /// - Aborts: the source is null or not valid, or the world is not [[renderer::TerrainWorldValid]].
    /// - Ownership: shares the source and the textures.
    TerrainId AddTerrain(const TerrainObject& terrain);

    /// Removes a terrain; its id becomes stale.
    ///
    /// - Param id: a live terrain.
    /// - Aborts: `id` is invalid or stale.
    void RemoveTerrain(TerrainId id);

    /// Replaces a terrain (a reloaded height map, a moved terrain, a new material); the id stays.
    ///
    /// - Param id: a live terrain.
    /// - Param terrain: the new values, checked as for [[renderer::RenderScene::AddTerrain]].
    /// - Aborts: `id` is invalid or stale, or `terrain` is invalid.
    /// - Ownership: shares the source and the textures.
    void SetTerrain(TerrainId id, const TerrainObject& terrain);

    /// Looks a terrain up.
    ///
    /// - Param id: any id.
    /// - Returns: the terrain, or null if `id` is invalid or stale.
    /// - Fails: reported through the return value.
    /// - Ownership: borrowed from the scene; valid until the terrain is removed or replaced.
    const TerrainObject* FindTerrain(TerrainId id) const;

    /// Returns the number of live terrains.
    u32 TerrainCount() const { return terrain_count_; }
    /// Returns the number of terrain slots ever used.
    u32 TerrainSlotCount() const { return terrain_slots_used_; }
    /// Returns whether a terrain slot is live.
    /// - Aborts: `slot` is not below [[renderer::RenderScene::TerrainSlotCount]].
    bool TerrainSlotAlive(u32 slot) const;
    /// Returns the terrain in a live slot.
    /// - Aborts: `slot` is out of range or dead.
    const TerrainObject& TerrainAt(u32 slot) const;

    /// Adds an instanced mesh.
    ///
    /// - Param object: the instanced mesh; its set and mesh must not be null and its scale must be above 0.
    /// - Returns: its id, or the invalid id if the scene holds `max_instanced` already.
    /// - Fails: reported through the return value.
    /// - Aborts: the set or mesh is null, or the scale or rotation is not finite and valid.
    /// - Ownership: shares the set; borrows the mesh.
    InstancedId AddInstanced(const InstancedObject& object);

    /// Removes an instanced mesh; its id becomes stale.
    ///
    /// - Param id: a live instanced mesh.
    /// - Aborts: `id` is invalid or stale.
    void RemoveInstanced(InstancedId id);

    /// Replaces an instanced mesh (a moved set, a new material); the id stays.
    ///
    /// - Param id: a live instanced mesh.
    /// - Param object: the new values, checked as for [[renderer::RenderScene::AddInstanced]].
    /// - Aborts: `id` is invalid or stale, or `object` is invalid.
    void SetInstanced(InstancedId id, const InstancedObject& object);

    /// Looks an instanced mesh up.
    ///
    /// - Returns: the instanced mesh, or null if `id` is invalid or stale.
    /// - Ownership: borrowed from the scene; valid until it is removed or replaced.
    const InstancedObject* FindInstanced(InstancedId id) const;
    /// Returns the number of live instanced meshes.
    u32 InstancedCount() const { return instanced_count_; }
    /// Returns the number of instanced slots ever used.
    u32 InstancedSlotCount() const { return instanced_slots_used_; }
    /// Returns whether an instanced slot is live.
    /// - Aborts: `slot` is not below [[renderer::RenderScene::InstancedSlotCount]].
    bool InstancedSlotAlive(u32 slot) const;
    /// Returns the instanced mesh in a live slot.
    /// - Aborts: `slot` is out of range or dead.
    const InstancedObject& InstancedAt(u32 slot) const;

    /// Finds the objects that may be in a view: live, without a flag of `skip`, and not culled by the frustum.
    ///
    /// - Param frustum: the view volume, in world space.
    /// - Param out_slots: receives the slot numbers in increasing order.
    /// - Param capacity: size of `out_slots`; at least [[renderer::RenderScene::SlotCount]].
    /// - Param skip: `ObjectFlags` bits that leave an object out. The default is what is not drawn; a shadow view
    /// leaves out `kHidden | kNoShadow` instead.
    /// - Returns: the number of slots written.
    /// - Aborts: `out_slots` is null or `capacity` is below the slot count.
    /// - Ownership: `out_slots` is borrowed for the call.
    u32 Cull(const Frustum& frustum, u32* out_slots, u32 capacity, u32 skip = ObjectFlags::kNotDrawn) const;

    /// How [[renderer::RenderScene::Cull]] finds the visible objects.
    enum class CullMode : u8
    {
        Bvh = 0,  ///< Through a bounding-volume hierarchy of the objects' boxes (the default): cost follows what is
                  ///< visible.
        Flat,     ///< A scan of every slot: the reference, kept to compare the two paths.
    };
    /// Chooses how `Cull` works. Both give the same slots in the same (increasing) order.
    /// - Fails: never.
    void SetCullMode(CullMode mode) { cull_mode_ = mode; }
    /// The current cull mode.
    /// - Fails: never.
    CullMode GetCullMode() const { return cull_mode_; }
    /// Rebalances the culling hierarchy a little (call between frames when many objects moved); a no-op in `Flat` mode.
    /// - Param budget: how much work to do (see [[spatial::SpatialSet::Optimize]]).
    /// - Fails: never.
    void OptimizeCulling(u32 budget);

private:
    struct ObjectSlot
    {
        RenderObject object;
        Bounds local;  // the object-space bounds last computed (the pose's, read only while the palette is valid)
        u32 generation = 1;
        u32 next_free = 0;
        bool alive = false;
        u32 motion_epoch = 0;
    };
    struct LightSlot
    {
        Light light;
        u32 generation = 1;
        u32 next_free = 0;
        bool alive = false;
    };
    struct TerrainSlot
    {
        TerrainObject terrain;
        u32 generation = 1;
        u32 next_free = 0;
        bool alive = false;
    };
    struct InstancedSlot
    {
        InstancedObject object;
        u32 generation = 1;
        u32 next_free = 0;
        bool alive = false;
    };
    static constexpr u32 kNoSlot = 0xffffffffu;
    struct CullIndex;
    void IndexObject(u32 slot);
    void UnindexObject(u32 slot);
    // Puts the object's world bounds (its `local` bounds under its transform) in the object and the cull index.
    void MoveBounds(u32 slot);
    u32 CullFlat(const Frustum& frustum, u32* out_slots, u32 skip) const;
    u32 CullBvh(const Frustum& frustum, u32* out_slots, u32 skip) const;

    Vec3d render_origin_ = Vec3d(0, 0, 0);
    Vector<ObjectSlot> objects_;
    Vector<LightSlot> lights_;
    Vector<TerrainSlot> terrains_;
    u32 terrain_capacity_ = 0;
    u32 terrain_count_ = 0;
    u32 terrain_slots_used_ = 0;
    u32 free_terrain_ = kNoSlot;
    Vector<InstancedSlot> instanced_;
    u32 instanced_capacity_ = 0;
    u32 instanced_count_ = 0;
    u32 instanced_slots_used_ = 0;
    u32 free_instanced_ = kNoSlot;
    u32 object_capacity_ = 0;
    u32 light_capacity_ = 0;
    u32 object_count_ = 0;
    u32 light_count_ = 0;
    u32 slots_used_ = 0;
    u32 light_slots_used_ = 0;
    u32 free_object_ = kNoSlot;
    u32 free_light_ = kNoSlot;
    CullMode cull_mode_ = CullMode::Bvh;
    UniquePtr<CullIndex> cull_index_;
    u32 unindexed_ = 0;  // live objects whose box could not go in the hierarchy (not finite): Cull looks at them one by
                         // one
};

}  // namespace vse::renderer
