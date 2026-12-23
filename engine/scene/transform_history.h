#pragma once

//! Where drawn things were a tick ago, so that drawing can blend the last two ticks.

#include "animation/pose.h"
#include "containers/span.h"
#include "containers/vector.h"
#include "ecs/entity.h"
#include "ecs/transform.h"
#include "types.h"

namespace vse::ecs
{
class World;
}

namespace vse::scene
{

/// The world transforms and joint palettes of the previous tick.
///
/// Call `Record` before every tick, and give the history and the loop's `alpha` to the render sync through
/// [[scene::SceneLink]]. The render scene then gets the blend of the previous tick's state and the current one. It is
/// kept here and not on the entities: recording changes nothing a simulation can see, and nothing simulated reads a
/// blended value. An entity is blended from the second `Record` that sees it. Whatever moved it since the last
/// `Record` is blended, ticked or not: call `Snap` for a teleport, and for a value written outside a tick that should
/// show at once.
///
/// - Thread-safety: thread-compatible; `Record` and `Snap` not while a schedule runs.
/// - Ownership: owns the recorded values.
class TransformHistory
{
public:
    /// Keeps the current `WorldTransform` of every drawn entity (with a `RenderHandle`) and camera, and its joint
    /// palette, as the previous one.
    ///
    /// - Param world: the world about to be ticked.
    /// - Fails: never.
    void Record(ecs::World& world);

    /// Draws the entity where it is, without blending, for a teleport: the motion of the tick under way, or, when
    /// called between ticks (after something was drawn), of the next one too.
    ///
    /// - Param entity: the entity.
    /// - Fails: an invalid entity is ignored.
    void Snap(ecs::Entity entity);

    /// Never blends the entity: it is drawn where the world has it at each drawing, as long as it lives.
    ///
    /// For what a program places every frame, such as a weapon held before the camera. Unlike `Snap` this is no
    /// teleport: the entity keeps its motion from one frame to the next, which temporal anti-aliasing needs.
    ///
    /// - Param entity: the entity.
    /// - Fails: an invalid or stale entity is ignored.
    void Unblend(ecs::Entity entity);

    /// Says whether the entity is drawn without blending because `Snap` was called.
    ///
    /// - Param entity: the entity.
    /// - Returns: true until the blending starts again.
    /// - Fails: an invalid or unrecorded entity gives false.
    bool Snapped(ecs::Entity entity) const;
    /// Blends an entity's transform. An entity with no record (new, or snapped) is drawn as it is.
    ///
    /// - Param entity: the entity.
    /// - Param current: its transform now.
    /// - Param alpha: how far from the previous tick's (0) to the current one (1).
    /// - Returns: the blend.
    /// - Fails: never.
    ecs::WorldTransform Blend(ecs::Entity entity, const ecs::WorldTransform& current, f32 alpha);

    /// Blends an entity's joint palette.
    ///
    /// - Param entity: the entity.
    /// - Param current: its palette now.
    /// - Param alpha: as in `Blend`.
    /// - Returns: `current` when there is nothing to blend, else a palette in the history, good until the next call
    ///   for this entity or the next `Record`.
    /// - Ownership: the history keeps the storage.
    /// - Fails: never.
    Span<const animation::Mat3x4> BlendPalette(ecs::Entity entity, Span<const animation::Mat3x4> current, f32 alpha);

private:
    struct Entry
    {
        ecs::Entity entity;
        u64 record = 0;  // the `Record` that wrote `previous`
        ecs::WorldTransform previous;
        Vector<animation::Mat3x4> palette;
        Vector<animation::Mat3x4> blended;
        bool snap = false;          // draw as it is until the next `Record`
        bool snap_pending = false;  // and for the tick after it
        bool settled = false;       // the `Record` before this one saw it too
        bool unblended = false;     // never blended (`Unblend`)
    };
    Entry* Slot(ecs::Entity entity);
    const Entry* Find(ecs::Entity entity) const;
    void Keep(ecs::Entity entity, const ecs::WorldTransform& transform, Span<const animation::Mat3x4> palette);

    Vector<Entry> entries_;  // by entity index
    u64 records_ = 0;
    bool drawn_ = false;  // something was blended since the last `Record`
};

}  // namespace vse::scene
