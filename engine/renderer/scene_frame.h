#pragma once

//! The frame of a lit scene: the material system, the per-frame buffers, the G-buffer, lighting and tonemap passes, an
//! optional text overlay, and the [[Renderer]] frame loop that runs them. One object per device. The C API's surfaces
//! draw worlds with it; the renderer demo and the tests use it too.

#include "containers/hash_map.h"
#include "containers/unique_ptr.h"
#include "renderer/antialiasing.h"
#include "renderer/shadow_atlas_map.h"
#include "renderer/shadow_casters.h"
#include "renderer/shadow_debug.h"
#include "renderer/shadow_pass.h"
#include "renderer/shadow_views.h"
#include "renderer/shadows.h"
#include "renderer/scale_pass.h"
#include "renderer/motion_background_pass.h"
#include "renderer/smaa_pass.h"
#include "renderer/temporal_pass.h"
#include "renderer/view_history.h"
#include "renderer/frame_data.h"
#include "renderer/gbuffer.h"
#include "renderer/lighting.h"
#include "renderer/sky.h"
#include "renderer/terrain_pass.h"
#include "renderer/material.h"
#include "renderer/renderer.h"
#include "renderer/text_renderer.h"
#include "containers/vector.h"
#include "string/string.h"
#include "string_view.h"
#include "text/font.h"
#include "text/glyph_atlas.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::jobs
{
class Scheduler;
}

namespace vse::renderer
{

/// What a [[renderer::SceneFrame]] is built from.
///
/// - Thread-safety: thread-compatible plain data.
struct SceneFrameSetup
{
    /// The device the frame draws on (required).
    rhi::Device* device = nullptr;
    /// The swapchain to present to, or null to render to a FrameTarget given to each Render call.
    rhi::Swapchain* swapchain = nullptr;
    /// The most objects and lights one frame writes.
    u32 max_objects = 1024;
    /// The most lights one frame writes.
    u32 max_lights = 1024;
    /// The most joint matrices one frame writes (skinned meshes' palettes), or 0: then `renderer.joint_palette_bytes`
    /// of `initial_settings` divided by 48, or 1024 without settings.
    u32 max_joint_matrices = 0;
    /// A G-buffer layer to show instead of the lit picture, or -1 for the lit picture.
    int gbuffer_layer = -1;
    /// The tonemap exposure.
    f32 exposure = 1.0f;
    /// The job scheduler the frame's passes record on, or null to record on the calling thread.
    jobs::Scheduler* scheduler = nullptr;
    /// The registry every device-owning part registers with so the frame survives a device reset, or null.
    DeviceResources* resources = nullptr;
    /// Rebuild pipelines in the reset (true) or when they are next used (false).
    bool prewarm_pipelines = false;
    /// The device host the renderer replaces the device through (for Renderer::ApplySettings and recovery), or null.
    rhi::DeviceHost* host = nullptr;
    /// What a replacement device is created with besides the settings.
    rhi::DeviceCreateInfo create_info;
    /// The settings the host's device was made from, or null.
    const RenderSettings* initial_settings = nullptr;
    /// The window the swapchain shows, for fullscreen, or null.
    os::Window* window = nullptr;
    /// What to do when the device is lost.
    RecoveryPolicy recovery;
    /// Called with the swapchain image of a frame that presents, before the present (BeforePresentFn), or null.
    BeforePresentFn before_present = nullptr;
    /// Passed to `before_present`.
    void* before_present_user = nullptr;
    /// The font file the text overlay draws with, or null for a frame without the overlay (`SetOverlay` then does
    /// nothing).
    const char* font_path = nullptr;
};

/// Lets a program put the 3D scene in a texture of its own and draw more over the frame's target (the UI demo: the
/// scene goes to a viewport's texture, then the UI pass draws the window).
///
/// - Thread-safety: thread-compatible plain data.
struct SceneFrameCompose
{
    /// Called while the graph is built, before the scene's passes: returns the target, size and format the scene is
    /// drawn to (false abandons the frame).
    bool (*scene_target)(const FrameContext& context, void* user, GraphResource* target, u32* width, u32* height,
                         rhi::Format* format) = nullptr;
    /// Called after the lighting and the sky, before the tone map: declares passes that add to the light accumulation
    /// target (`accum`), with the G-buffer's depth available as a depth attachment (particles, for one). Not called for
    /// a debug view of the G-buffer.
    void (*after_lighting)(const FrameContext& context, void* user, const GBufferTargets& targets,
                           GraphResource accum) = nullptr;
    /// Called after all of the frame's own passes: declares more passes over `context.target`.
    void (*after_scene)(const FrameContext& context, void* user) = nullptr;
    /// Asks for `GBufferTargets::motion`, for a pass that reads it; without motion support the resource stays invalid.
    bool motion = false;
    /// Passed to the callbacks.
    void* user = nullptr;
};

namespace detail
{

// The key of a cached label layout: the pixel size and the text (container audit Day 7: it was a bare 64-bit hash
// with a collision fallback). A `LabelKeyView` borrows the text, so a lookup makes no string.
struct LabelKey
{
    u32 pixel_size = 0;
    String<HeapAllocator> text{HeapAllocator::Default()};
};
struct LabelKeyView
{
    u32 pixel_size = 0;
    StringView text;
};
inline bool operator==(const LabelKey& a, const LabelKey& b)
{
    return a.pixel_size == b.pixel_size && a.text.View() == b.text.View();
}
inline bool operator==(const LabelKey& a, const LabelKeyView& b)
{
    return a.pixel_size == b.pixel_size && a.text.View() == b.text;
}
inline usize HashLabel(u32 pixel_size, StringView text)
{
    return HashCombine(Hash<u32>{}(pixel_size), Hash<StringView>{}(text));
}

}  // namespace detail

}  // namespace vse::renderer

namespace vse
{

/// Hash function for the scene frame's label keys.
///
/// - Thread-safety: thread-safe (stateless).
template <> struct Hash<renderer::detail::LabelKey>
{
    /// Returns the hash of the pixel size and the text, equal to the view's.
    usize operator()(const renderer::detail::LabelKey& k) const
    {
        return renderer::detail::HashLabel(k.pixel_size, k.text.View());
    }
};
/// Hash function for a borrowed label key, equal to the owned key's for equal contents.
///
/// - Thread-safety: thread-safe (stateless).
template <> struct Hash<renderer::detail::LabelKeyView>
{
    /// Returns the hash of the pixel size and the text.
    usize operator()(const renderer::detail::LabelKeyView& k) const
    {
        return renderer::detail::HashLabel(k.pixel_size, k.text);
    }
};

}  // namespace vse

namespace vse::renderer
{

/// The shadows of a [[renderer::SceneFrame]]'s last frame.
///
/// - Thread-safety: thread-compatible plain data.
struct SceneShadowStats
{
    /// The sun's cascades drawn; 0 without shadows.
    u32 sun_cascades = 0;
    /// Directional lights that cast shadows but have no map, because an earlier one in the scene has it: they light
    /// everything.
    u32 suns_without_map = 0;
    /// Objects out of the picture whose data there is room for; 0 while shadows are off.
    u32 caster_room = 0;
    /// The objects that cast.
    ShadowCasterStats casters;
    /// What was drawn into the sun's map.
    ShadowPassStats sun;
    /// What was drawn into the atlas.
    ShadowPassStats atlas;
    /// Spot and point lights with tiles in the atlas.
    u32 atlas_lights = 0;
    /// Of those, the ones with a smaller tile than their size on screen asks for.
    u32 atlas_halved = 0;
    /// Spot and point lights in view that cast no shadow because the atlas or the views are full.
    u32 atlas_dropped = 0;
    /// Faces of point lights' tiles that the camera cannot see into, so nothing was drawn for them.
    u32 atlas_faces_unused = 0;
    /// Tiles the frame's lights use.
    u32 atlas_tiles = 0;
    /// Of those, the ones drawn this frame.
    u32 atlas_tiles_drawn = 0;
    /// Of those, the ones left as they were because nothing they show had changed.
    u32 atlas_tiles_kept = 0;
    /// Terrain tiles drawn into shadow views.
    u32 terrain_tiles = 0;
    /// Terrain tiles left out of them for lack of room: the farthest ones of the later views cast no shadow.
    u32 terrain_tiles_dropped = 0;
};

/// The frame of a lit scene: owns the material system, the per-frame buffers and the passes, and renders
/// [[renderer::RenderScene]]s with them.
///
/// - Thread-safety: owner-thread-only: every call on the thread that renders.
/// - Ownership: owns its parts; borrows the device, swapchain, scheduler and registry of the setup, which must outlive
/// it.
class SceneFrame
{
public:
    /// An empty frame; call [[renderer::SceneFrame::Create]].
    SceneFrame();
    /// Calls [[renderer::SceneFrame::Destroy]].
    ~SceneFrame();
    SceneFrame(const SceneFrame&) = delete;
    SceneFrame& operator=(const SceneFrame&) = delete;

    /// Creates everything. Returns false, logging why, if a part could not be created (the G-buffer formats are
    /// unsupported, a shader or a pipeline fails).
    ///
    /// - Fails: returns false, with the reason logged.
    bool Create(const SceneFrameSetup& setup);
    /// Points the frame at the device and swapchain a reset made; the parts rebuilt themselves through the registry.
    ///
    /// - Ownership: both are borrowed.
    void Rebind(rhi::Device* device, rhi::Swapchain* swapchain);
    /// Releases everything; idle the device first. The destructor calls it.
    void Destroy();

    /// The renderer, for ApplySettings and its statistics; null before Create.
    ///
    /// - Fails: never.
    /// - Ownership: owned by the frame.
    Renderer* GetRenderer() { return renderer_.Get(); }
    /// The material system; null before Create.
    ///
    /// - Fails: never.
    /// - Ownership: owned by the frame.
    MaterialSystem* Materials() { return materials_.Get(); }
    /// The G-buffer pipeline templates materials are made from.
    const GBufferTemplates& Templates() const { return templates_; }

    /// Sets the compose hooks (see FrameCompose); call before the first Render.
    void SetCompose(const SceneFrameCompose& compose) { compose_ = compose; }
    /// Draws over the finished frame, after the compose hooks: the place of an interface. It is apart from
    /// `SetCompose`, so that a program's own hooks and its interface do not take each other off.
    ///
    /// - Param overlay: declares passes over `context.target`, or null for none.
    /// - Param user: passed to `overlay`.
    /// - Fails: never.
    /// - Ownership: borrows `user` until the overlay is replaced.
    void SetFrameOverlay(void (*overlay)(const FrameContext& context, void* user), void* user)
    {
        overlay_ = overlay;
        overlay_user_ = user;
    }
    /// Sets the clock the next frame's FrameData carries.
    void SetTime(f32 seconds, f32 delta_seconds)
    {
        time_ = seconds;
        delta_ = delta_seconds;
    }
    /// Sets the exposure of the tone map and the linear colour behind the scene for the next frames.
    ///
    /// - Param exposure: positive.
    /// - Param background: linear RGB, not negative.
    /// - Param sky_reflection: how much of the background the lit surfaces reflect, not negative; 0 reflects nothing.
    /// - Fails: never.
    void SetEnvironment(f32 exposure, const Vec3& background, f32 sky_reflection = 0.0f)
    {
        exposure_ = exposure;
        SkySettings sky;
        sky.mode = SkyMode::Color;
        sky.color = background;
        SetSky(sky, sky_reflection);
    }
    /// Sets the exposure of the tone map for the next frames, leaving the sky as it is.
    ///
    /// - Param exposure: positive.
    /// - Fails: never.
    void SetExposure(f32 exposure) { exposure_ = exposure; }
    /// Sets the sky for the next frames: a flat colour (the lit surfaces reflect it as `SetEnvironment` says), a
    /// procedural gradient with a sun, or nothing. A per-frame value: no pipeline or resource is rebuilt.
    ///
    /// Mode `Color` clears the accumulation target to `settings.color`; `Procedural` clears it to black and draws the
    /// sky where the depth buffer holds the far plane; `None` clears to black. A procedural sky's reflection colour is
    /// its horizon colour times its exposure.
    ///
    /// - Param settings: valid settings ([[renderer::SkySettingsValid]]).
    /// - Param sky_reflection: how much of the sky the lit surfaces reflect, not negative.
    /// - Aborts: the settings are invalid.
    void SetSky(const SkySettings& settings, f32 sky_reflection = 0.0f);
    /// Says the camera jumped: the temporal filter starts again and nothing has motion from before. Call it for a
    /// teleport of the camera; a resize, a change of scale or method and a device reset do so by themselves.
    ///
    /// - Fails: never.
    void CutHistory();
    /// Draws the frames from now on with the anti-aliasing method and render scale of `wanted`, without a device or
    /// pipeline rebuild; the temporal filter starts again when either changes.
    ///
    /// - Param wanted: the settings the two values are read from.
    /// - Fails: never; before `Create` it does nothing.
    void FollowSettings(const RenderSettings& wanted);
    /// Sets how the scene's terrains choose their tiles (the ranges at which the levels change and morph). The first
    /// range is raised for a terrain whose cell size would make it too small for the one-level neighbour rule.
    ///
    /// - Param settings: `first_range` above 0, `morph_fraction` in [0, 1), `max_distance` not negative.
    /// - Aborts: a setting is out of range.
    void SetTerrainSelect(const TerrainSelectSettings& settings);
    /// Returns the terrain tile settings in force: the ones last set with `SetTerrainSelect`, or until then the
    /// `terrain_*` render settings of the renderer (read at each call, so `Renderer::ApplySettings` changes them).
    /// - Fails: never.
    TerrainSelectSettings TerrainSelect() const;
    /// The terrain tiles drawn in the last prepared frame, all terrains together.
    /// - Fails: never.
    u32 TerrainTilesDrawn() const { return terrain_ ? terrain_->DrawnTiles() : 0; }
    /// The terrain tiles chosen in the last prepared frame that did not fit and were not drawn (the farthest go first).
    /// - Fails: never.
    u32 TerrainTilesDropped() const { return terrain_ ? terrain_->DroppedTiles() : 0; }
    /// Returns the sky last set.
    /// - Fails: never.
    const SkySettings& Sky() const { return sky_settings_; }
    /// Renders one frame of `scene` seen by `camera`. See Renderer::RenderFrame.
    FrameStatus Render(const RenderScene* scene, const Camera* camera, const FrameTarget* offscreen);

    /// The text overlay: `greeting` at 32 px and `status` at 14 px below it, drawn after the tonemap while
    /// `on` is true. Needs `FrameSetup::font_path`. Returns false when the frame has no overlay (no font was given or
    /// it could not be opened).
    ///
    /// - Fails: returns false when the frame has no overlay.
    bool SetOverlay(bool on, StringView greeting, StringView status);
    /// True when the overlay's font opened.
    ///
    /// - Fails: never.
    bool OverlayAvailable() const { return font_.IsOpen(); }
    /// True while the overlay is drawn.
    ///
    /// - Fails: never.
    bool OverlayOn() const { return overlay_on_; }
    /// The overlay's display scale: its sizes and margins are multiplied by it (a window's `ContentScale`, 2 on a 200%
    /// display; 1 for screenshots).
    void SetOverlayScale(f32 scale) { overlay_scale_ = scale > 0.0f ? scale : 1.0f; }
    /// What the overlay drew: its renderer's counters.
    TextStats OverlayStats() const { return text_.Stats(); }

    /// Sets whether a tile of a spot or point light whose light and casters did not change is left as it was; on at
    /// first. The picture is the same either way: off draws every tile every frame, for comparing and measuring.
    ///
    /// - Param keep: whether to keep them.
    /// - Fails: never.
    void SetShadowTileKeeping(bool keep) { keep_shadow_tiles_ = keep; }

    /// Returns the texture of the spot and point lights' shadows, for tests and tools that read it back.
    ///
    /// - Param tiles: receives the texels the last frame's lights use; cleared first. Must not be null.
    /// - Returns: the texture, in `ShaderRead` state between frames; invalid while no light ever cast.
    /// - Fails: never.
    /// - Ownership: the texture stays the frame's; `tiles` is borrowed for the call.
    rhi::TextureHandle ShadowAtlas(Vector<rhi::ScissorRect>* tiles) const;

    /// Opens the font the labels draw with from the bytes of a font file (copied) and makes the text renderer, when
    /// the frame has none yet (a frame made with `font_path` already has).
    ///
    /// - Returns: true when labels can be drawn.
    /// - Fails: returns false (logging) for bytes that are no font or a device without the text shaders.
    bool OpenLabelFont(ByteSpan data);
    /// True when labels can be drawn.
    ///
    /// - Fails: never.
    bool LabelsAvailable() const { return font_.IsOpen() && text_.Live(); }
    /// Forgets the labels of the previous frame; call it before `AddLabel`.
    ///
    /// - Fails: never.
    void BeginLabels();
    /// Adds a label to the frame: `utf8` at `pixel_size` in `color` (packed RGBA, red lowest), its anchor point at
    /// pixel (`x`, `y`) of the target; `anchor` 0 centres the text horizontally on x, 1 starts it there, 2 ends it
    /// there; the text's vertical middle is on y. Drawn after the tonemap, over the picture.
    ///
    /// - Returns: true when the label was queued.
    /// - Fails: returns false when no font is open or 1024 labels are queued already.
    bool AddLabel(StringView utf8, f32 x, f32 y, u32 pixel_size, u32 color, u32 anchor);
    /// Labels waiting for the next frame.
    ///
    /// - Fails: never.
    u32 LabelsQueued() const { return static_cast<u32>(labels_.Size()); }
    /// Glyphs that were the font's `.notdef` in the labels drawn so far.
    ///
    /// - Fails: never.
    u64 LabelMissingGlyphs() const { return label_missing_; }
    /// The renderer's last error text, or "not created".
    ///
    /// - Fails: never.
    /// - Ownership: owned by the renderer; valid until the next frame.
    const char* LastError() const { return renderer_ ? renderer_->LastError() : "not created"; }
    /// The renderer's statistics.
    RendererStats Stats() const { return renderer_ ? renderer_->Stats() : RendererStats{}; }
    /// The transient pool's counters.
    TransientPoolStats PoolStats() const { return renderer_ ? renderer_->Pool().Stats() : TransientPoolStats{}; }
    /// What the last frame drew.
    const GBufferStats& GBufferStatistics() const { return gbuffer_stats_; }
    /// The lights of the last frame.
    const LightSummary& Lights() const { return light_summary_; }
    /// The shadows of the last frame.
    ///
    /// - Fails: never.
    const SceneShadowStats& Shadows() const { return shadow_stats_; }
    /// The point-light draws the last frame recorded.
    u32 PointDraws() const { return lighting_ ? lighting_->PointDrawsRecorded() : 0; }
    /// Rejected objects of the last frame (see GBufferPass::Prepare).
    ///
    /// - Fails: never.
    bool LastGBufferOk() const { return gbuffer_ok_; }

private:
    const text::TextLayout* LabelLayout(StringView text, const text::TextStyle& style, u64 frame);
    void DropUnusedLabels(u64 frame);
    static bool Build(const FrameContext& context, void* user);

    rhi::Device* CurrentDevice() const;  // null when there is no device to use

    rhi::Device* device_ = nullptr;
    UniquePtr<MaterialSystem> materials_;
    UniquePtr<FrameResources> frame_;
    UniquePtr<GBufferPass> gbuffer_;
    UniquePtr<LightingPass> lighting_;
    UniquePtr<TonemapPass> tonemap_;
    UniquePtr<ScalePass> scale_;
    UniquePtr<SmaaPass> smaa_;
    UniquePtr<MotionBackgroundPass> motion_background_;
    UniquePtr<TemporalPass> temporal_;
    UniquePtr<ViewHistories> views_;
    u64 view_frame_ = 0;
    GraphResource reactive_;
    static void ClearReactive(const PassExecuteContext& context, void* user);
    bool reported_smaa_ = false;
    bool reported_taa_ = false;
    AntiAliasing reported_antialiasing_ = AntiAliasing::Off;  // the last request the fallback was logged for
    ShadowQuality reported_shadows_ = ShadowQuality::Off;     // likewise for shadows
    bool reported_scale_ = false;                             // that the render scale is ignored was logged
    UniquePtr<SkyPass> sky_;
    // Resolves the shadow settings and gives the frame's buffers the room they need; false: no shadows this frame.
    bool ResolveFrameShadows(const FrameContext& context, ShadowPreset* preset);
    // The sun's cascades, their casters and what the lighting shader reads of them. After the G-buffer's Prepare.
    void AddSunViews(const RenderScene& scene, const Camera& camera, const ShadowPreset& preset, f32 distance,
                     Vector<ShadowViewData>* data);
    // The spot and point lights the camera sees, with one tile of the atlas each or six. `height`: the picture's, which
    // sizes them.
    void AddLocalViews(const RenderScene& scene, const Camera& camera, const FrameData& frame,
                       const ShadowPreset& preset, u32 height, Vector<ShadowViewData>* data);
    // Every shadow view of the frame and their casters. After the G-buffer's Prepare and the terrains'.
    void PrepareShadows(const RenderScene& scene, const Camera& camera, const FrameData& frame,
                        const ShadowPreset& preset, f32 distance, u32 height);
    // Declares the pass that draws the atlas's tiles; returns the atlas, invalid when no light has a tile.
    GraphResource AddAtlas(const FrameContext& context, const ShadowPreset& preset);
    static void AppendTerrain(const TerrainDraw& draw, const Vec3& camera, Span<const TerrainTile> tiles,
                              ShadowSignature* out);
    // Declares the pass that draws the sun's map; returns the map, invalid when no light has one.
    GraphResource AddSunMap(const FrameContext& context, const ShadowPreset& preset);
    bool ShowsShadows() const { return gbuffer_layer_ == static_cast<int>(GBufferLayer::Shadows); }
    UniquePtr<ShadowCasters> shadow_casters_;
    UniquePtr<ShadowPass> sun_pass_;
    UniquePtr<ShadowDebugView> shadow_debug_;
    Vector<ShadowView> shadow_views_;  // the frame's views, in the order the shaders index them
    Vector<ShadowTile> sun_tiles_;
    UniquePtr<ShadowPass> atlas_pass_;
    UniquePtr<ShadowAtlasMap> atlas_map_;
    Vector<ShadowTile> atlas_tiles_;
    Vector<u32> atlas_lights_;  // the slots of the lights the frame draws
    Vector<AtlasRequest> atlas_requests_;
    Vector<ShadowSignature> signatures_;  // one for each of shadow_views_; a light's are filled
    Vector<ShadowTile> atlas_draw_tiles_;
    u64 atlas_recordings_ = 0;  // what atlas_pass_ will have recorded if every pass declared ran
    bool keep_shadow_tiles_ = true;
    Vector<AtlasGrant> atlas_grants_;
    bool reported_atlas_full_ = false;
    Vector<LightShadow> light_shadows_;
    SceneShadowStats shadow_stats_;
    bool
        shadow_room_failed_ = false;  // the buffers could not grow: not tried again until the setting or device changes
    bool reported_suns_ = false;      // that a sun has no map was logged; again after a frame without
    UniquePtr<TerrainPass> terrain_;
    TerrainSelectSettings terrain_select_;
    bool terrain_select_set_ = false;  // SetTerrainSelect was called: the render settings no longer decide
    Vector<TerrainTile> tile_scratch_;
    Vector<u32> refused_terrains_;  // slots the camera's pass would not take this frame: they cast nothing either
    bool reported_shadow_tiles_ = false;
    void PrepareTerrains(const RenderScene& scene, const Camera& camera, u64 frame_index);
    // How one terrain is drawn from the camera: `local` the camera in terrain space.
    TerrainSelectSettings TerrainDrawOf(const TerrainObject& object, const Camera& camera, Vec3* local,
                                        TerrainDraw* draw) const;
    // The terrain tiles of every shadow view, after PrepareTerrains and the casters.
    void PrepareShadowTerrains(const RenderScene& scene, const Camera& camera);
    // What holds everything that casts, for a sun on a device without depth clamp.
    static Aabb ShadowCasterBounds(const RenderScene& scene);
    GpuTexturePtr environment_cube_;  // the procedural sky's cube, for the lighting pass
    bool environment_tried_ = false;  // the cube was built (or tried) from `environment_source_`
    SkySettings environment_source_;  // the settings it was made from
    SkySettings sky_settings_;
    f32 sky_reflection_ = 0.0f;
    UniquePtr<GBufferDebugView> debug_view_;
    UniquePtr<Renderer> renderer_;
    GBufferTemplates templates_;
    GBufferStats gbuffer_stats_;
    LightSummary light_summary_;
    text::FontLibrary font_library_;
    text::Font font_;
    text::GlyphAtlas atlas_;
    TextRenderer text_;
    struct Label
    {
        f32 x = 0;
        f32 y = 0;
        u32 pixel_size = 16;
        u32 color = 0xFFFFFFFFu;
        u32 anchor = 0;
        u32 text_begin = 0;
        u32 text_length = 0;
    };
    Vector<Label> labels_;
    Vector<char> label_text_;
    // The layouts of the labels drawn last frame: a host adds its labels again every frame, and most are unchanged
    // (container audit Days 6 and 7: every label was laid out every frame). Entries a frame does not use are dropped
    // after it, so the cache holds at most one frame's labels.
    struct CachedLabel
    {
        text::TextLayout layout;
        u32 missing = 0;  // glyphs the font lacks
        u64 used_frame = 0;
    };
    HashMap<detail::LabelKey, CachedLabel, HeapAllocator> label_cache_{HeapAllocator::Default()};
    u64 label_frame_ = 0;
    u64 label_missing_ = 0;
    DeviceResources* resources_ = nullptr;
    bool overlay_on_ = false;
    f32 overlay_scale_ = 1.0f;
    Vector<char> greeting_;
    Vector<char> status_;
    bool gbuffer_ok_ = true;
    int gbuffer_layer_ = -1;
    f32 exposure_ = 1.0f;
    SceneFrameCompose compose_;
    void (*overlay_)(const FrameContext& context, void* user) = nullptr;
    void* overlay_user_ = nullptr;
    f32 time_ = 0.0f;
    f32 delta_ = 0.0f;
};

}  // namespace vse::renderer
