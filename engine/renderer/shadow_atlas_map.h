#pragma once

//! The depth texture spot and point lights' shadows share, and the plan of its tiles.

#include "renderer/device_resources.h"
#include "renderer/shadow_atlas.h"
#include "renderer/shadow_cache.h"
#include "renderer/shadows.h"
#include "rhi/rhi.h"

namespace vse::renderer
{

/// Owns the atlas texture. It is made when a light first needs it, kept from frame to frame, and made again, with every
/// tile forgotten, after a device reset or a change of the preset's sizes.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: owns the texture; borrows the device.
class ShadowAtlasMap final : public Recreatable
{
public:
    /// Makes the owner; the texture is made by `Ensure`.
    ///
    /// - Param device: the device; must not be null.
    /// - Aborts: `device` is null.
    /// - Ownership: borrowed until `Release`.
    explicit ShadowAtlasMap(rhi::Device* device);
    /// Destroys the texture.
    ~ShadowAtlasMap() override;
    ShadowAtlasMap(const ShadowAtlasMap&) = delete;
    ShadowAtlasMap& operator=(const ShadowAtlasMap&) = delete;

    /// Registers the owner with a registry so it survives a device reset.
    ///
    /// - Param resources: the registry; null does nothing.
    /// - Returns: true if registered or `resources` is null.
    /// - Fails: returns false if the registry refused.
    /// - Ownership: the registry is borrowed.
    bool RegisterWith(DeviceResources* resources) { return registration_.Attach(resources, this, tiers::kPasses); }

    /// Destroys the texture and forgets the tiles.
    void Release() override;
    /// Takes the new device; the texture is made at the next `Ensure`.
    ///
    /// - Param device: the new device.
    /// - Returns: true.
    /// - Fails: never.
    /// - Ownership: borrowed until `Release`.
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return device_ != nullptr; }
    const char* RecreatableName() const override { return "shadow atlas"; }

    /// Makes the texture and the plan for a preset's sizes, unless they are as the preset wants them.
    ///
    /// - Param preset: its `atlas_size` and `max_tile_size`.
    /// - Returns: whether there is a texture.
    /// - Fails: returns false if the device has no room for it; logged once, and not tried again until `Drop`, a
    ///   device reset or other sizes.
    bool Ensure(const ShadowPreset& preset);

    /// Destroys the texture and forgets the tiles; the next `Ensure` makes them again.
    /// - Fails: never.
    void Drop();

    /// Returns the texture; invalid before `Ensure`.
    /// - Fails: never.
    rhi::TextureHandle Texture() const { return texture_; }

    /// Returns the texture's format; `Undefined` without one.
    /// - Fails: never.
    rhi::Format Format() const { return format_; }

    /// Returns the plan of the tiles.
    /// - Fails: never.
    ShadowAtlasPlan& Tiles() { return plan_; }

    /// Returns what the tiles were drawn from. `Drop` and a device reset forget it.
    /// - Fails: never.
    ShadowTileCache& Drawn() { return cache_; }

    /// Returns whether the texture was drawn into since it was made, so that its contents can be kept.
    /// - Fails: never.
    bool HasContents() const { return has_contents_; }

    /// Says that the texture is drawn into this frame.
    /// - Fails: never.
    void SetHasContents() { has_contents_ = true; }

    /// Says that the texture does not hold what was declared for it, as when the pass never ran: nothing is kept.
    /// - Fails: never.
    void ForgetContents()
    {
        cache_.Clear();
        has_contents_ = false;
    }

private:
    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    rhi::TextureHandle texture_;
    rhi::Format format_ = rhi::Format::Undefined;
    u32 failed_size_ = 0;  // the side that found no room; 0 for none
    ShadowAtlasPlan plan_;
    ShadowTileCache cache_;
    bool has_contents_ = false;
};

}  // namespace vse::renderer
