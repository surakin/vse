#pragma once

//! The particle system of an ECS world: it gives every entity with a `ParticleEmitter` the emitters of its effect in a
//! `ParticleWorld`, moves them with the entity, puts them to sleep out of sight and steps the world.

#include "asset/resource_manager.h"
#include "containers/span.h"
#include "containers/vector.h"
#include "ecs/entity.h"
#include "ecs/world.h"
#include "math/geometry.h"
#include "math/vector.h"
#include "particles/particle_components.h"
#include "particles/particle_loader.h"
#include "particles/particle_world.h"
#include "types.h"

namespace vse::particles
{

/// What happened to an emitter entity, told at the end of an update.
enum class ParticleSystemEventKind : u8
{
    LoadFailed = 0,  ///< Its effect could not be loaded.
    Refused = 1,     ///< The world refused an emitter.
    Ended = 2,       ///< It was killed out of sight.
};

/// An event of an emitter entity.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleSystemEvent
{
    ParticleSystemEventKind kind = ParticleSystemEventKind::LoadFailed;  ///< What happened.
    ecs::Entity entity;                                                  ///< The entity.
};

/// One emitter to draw.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: `entry` is borrowed from the system, valid until the next `Update`.
struct ParticleInstance
{
    ecs::Entity entity;                   ///< The entity.
    ParticleHandle handle;                ///< The emitter in the particle world.
    const EmitterEntry* entry = nullptr;  ///< Its look, blend and assets; the description as scaled is in the world.
};

/// Drives particle emitters from components.
///
/// An `Update` does, with entities in id order: it picks up the entities that carry a `ParticleEmitter` and a
/// `WorldTransform` (loading the effect, making its emitters; making them again when the asset, seed or scale changed),
/// drops the ones that are gone (killing or draining them), runs their commands, moves them, decides by the view which
/// sleep, sets their rate by distance, steps the particle world, and writes `ParticleState`, `ParticleBounds` and the
/// emitter's `playing` and `age`. Loading an effect is synchronous.
///
/// - Thread-safety: thread-compatible; owner thread only, and not from a job.
/// - Ownership: borrows the particle world and the resource manager, which must outlive it; it destroys the emitters it
///   made when it is destroyed.
class ParticleSystem
{
public:
    /// Makes the system.
    ///
    /// - Param world: the particle world it fills and steps; not null.
    /// - Param manager: loads effects (with `RegisterParticleLoader` done); not null.
    /// - Ownership: both are borrowed.
    /// - Aborts: a null argument.
    /// - Fails: never.
    ParticleSystem(ParticleWorld* world, asset::ResourceManager* manager);
    /// Destroys the emitters it made.
    ~ParticleSystem();
    ParticleSystem(const ParticleSystem&) = delete;
    ParticleSystem& operator=(const ParticleSystem&) = delete;

    /// Gives the camera that culling and level of detail are about. Without one everything is in sight and near.
    ///
    /// - Param frustum: the view volume in world space.
    /// - Param eye: the camera's position.
    /// - Fails: never.
    void SetView(const Frustum& frustum, const Vec3& eye);

    /// Forgets the camera.
    ///
    /// - Fails: never.
    void ClearView() { has_view_ = false; }

    /// Returns the entity an emitter the system made belongs to, or an invalid one.
    ///
    /// - Param handle: the emitter.
    /// - Fails: as returned.
    ecs::Entity EntityOf(ParticleHandle handle) const;

    /// Returns what to add to a position of that emitter's particles to have it in the world: where a local-space
    /// emitter is, else zero.
    ///
    /// - Param handle: the emitter.
    /// - Fails: never.
    Vec3 OriginOf(ParticleHandle handle) const;

    /// Drops an entity's emitters and their particles, so that the next update makes its effect anew from the
    /// component as it then is.
    ///
    /// - Param entity: the entity; one the system does not know is ignored.
    /// - Fails: never.
    void Remake(ecs::Entity entity);

    /// Runs one update. `ParticleControl`'s `Play` starts a one-shot effect from its beginning.
    ///
    /// - Param world: the ECS world; not iterated by the caller.
    /// - Param dt: the time since the last update, in seconds; finite and not negative.
    /// - Aborts: called while the world is being iterated.
    /// - Fails: a `dt` that is not finite or is negative steps nothing.
    void Update(ecs::World& world, f32 dt);

    /// As `Update(world, dt)`, with the time the particles advance given in whole nanoseconds: a host with a fixed
    /// clock passes the tick's, so that no rounding of `dt` adds or loses a step.
    ///
    /// - Param world: the ECS world.
    /// - Param dt: the time for the entities' own values (age, movement), in seconds.
    /// - Param nanos: the time for the particles.
    /// - Aborts: as `Update(world, dt)`.
    /// - Fails: as `Update(world, dt)`.
    void Update(ecs::World& world, f32 dt, u64 nanos);

    /// Returns the events of the last update.
    ///
    /// - Ownership: borrowed until the next update.
    /// - Fails: never.
    Span<const ParticleSystemEvent> Events() const
    {
        return Span<const ParticleSystemEvent>(events_.Data(), events_.Size());
    }

    /// Returns the emitters in sight after the last update, in entity order.
    ///
    /// - Ownership: borrowed until the next update.
    /// - Fails: never.
    Span<const ParticleInstance> Visible() const
    {
        return Span<const ParticleInstance>(visible_.Data(), visible_.Size());
    }

    /// Lists the emitters of one entity's effect, in sight or not, in the effect's order.
    ///
    /// - Param entity: the entity; one the system does not play has none.
    /// - Param out: the list, emptied first.
    /// - Ownership: the entries are borrowed until the next `Update`, `Remake` or destruction.
    /// - Aborts: `out` is null.
    /// - Fails: never.
    void Emitters(ecs::Entity entity, Vector<ParticleInstance>* out) const;

private:
    struct Tracked
    {
        ecs::Entity entity;
        ParticleEmitter made;  // the values the emitters were made with
        asset::Handle<ParticleBlobView> effect;
        Vector<ParticleHandle> emitters;
        ParticleEntityStatus status = ParticleEntityStatus::NoAsset;
        Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 low = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 high = Vec3(0.0f, 0.0f, 0.0f);
        SharedBytesPtr bytes;      // the effect's blob as the emitters were made from it (a reload brings another)
        f32 reach_speed = 0.0f;    // how much the emitter's own velocity can widen the box, seconds
        bool owns_bounds = false;  // the system added the entity's SpatialBounds
        f32 unseen = 0.0f;         // seconds out of sight
        f32 slept = 0.0f;
        f32 shrink_in = 0.0f;  // seconds the box stays larger than the scale asks, after it was lowered
        bool looping = false;
        bool played = false;  // has spawned or been asked to: a one-shot that never started is not done
        u32 done_updates = 0;
        bool orphan = false;  // the entity is gone, the particles drain
        bool remake = false;  // `Remake` was asked: the next update makes the emitters
    };

    void Make(ecs::World& world, Tracked* t, const ParticleEmitter& component);
    bool Retune(ecs::World& world, Tracked* t, const ParticleEmitter& component);
    void Measure(Tracked* t, const ParticleEmitter& component, const Mat4& matrix);
    void DestroyEmitters(Tracked* t);
    void RemoveFinished(ecs::World& world);
    struct Owner
    {
        u32 generation = 0;
        ecs::Entity entity;
        Vec3 origin = Vec3(0.0f, 0.0f, 0.0f);  // of a local-space emitter, kept after it is gone for its last events
    };
    Vector<Owner> owners_;  // by the emitter's slot
    static bool Reloaded(const Tracked& t);
    static void Forget(ecs::World& world, const Tracked& t);
    void Drive(ecs::World& world, Tracked* t, f32 dt);

    ParticleWorld* world_;
    asset::ResourceManager* manager_;
    Vector<Tracked> tracked_;  // sorted by entity
    Vector<Tracked> draining_;
    Vector<ParticleInstance> visible_;
    Vector<ParticleSystemEvent> events_;
    Frustum frustum_;
    Vec3 eye_ = Vec3(0.0f, 0.0f, 0.0f);
    bool has_view_ = false;
};

}  // namespace vse::particles
