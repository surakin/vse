#include "renderer/scene_frame.h"
#include "renderer/instance_write.h"

#include "algorithm.h"
#include "containers/hash.h"

#include "lang/scalar.h"
#include "cstr/cstr.h"

#include "io/path.h"
#include "rhi/rhi_log.h"

namespace vse::renderer
{

namespace
{

Mat4 Translation(const Vec3& by)
{
    Mat4 m = Mat4::Identity();
    m.col[3] = Vec4(by.x, by.y, by.z, 1.0f);
    return m;
}

}  // namespace

SceneFrame::SceneFrame() = default;
SceneFrame::~SceneFrame()
{
    Destroy();
}

// The renderer knows the device of now: null once a failed reset left none, when device_ names a destroyed one.
rhi::Device* SceneFrame::CurrentDevice() const
{
    return renderer_ ? renderer_->GetDevice() : device_;
}

void SceneFrame::Destroy()
{
    rhi::Device* device = CurrentDevice();
    if (device != nullptr)
    {
        device->WaitIdle();  // frames may still be in flight
    }
    // Reverse order of creation: the renderer (and its pooled textures) first, then the passes, then what they borrow.
    renderer_.Reset();
    text_.Destroy();
    font_.Close();
    overlay_on_ = false;
    labels_.Clear();
    label_text_.Clear();
    label_cache_.Clear();
    debug_view_.Reset();
    sky_.Reset();
    terrain_.Reset();
    shadow_debug_.Reset();
    sun_pass_.Reset();
    atlas_pass_.Reset();
    atlas_map_.Reset();
    reported_atlas_full_ = false;
    shadow_casters_.Reset();
    shadow_stats_ = SceneShadowStats{};
    shadow_room_failed_ = false;
    reported_shadows_ = ShadowQuality::Off;
    tonemap_.Reset();
    scale_.Reset();
    smaa_.Reset();
    motion_background_.Reset();
    temporal_.Reset();
    views_.Reset();
    lighting_.Reset();
    gbuffer_.Reset();
    frame_.Reset();
    materials_.Reset();
    templates_ = GBufferTemplates{};
    gbuffer_stats_ = GBufferStats{};
    light_summary_ = LightSummary{};
    device_ = nullptr;
}

bool SceneFrame::Create(const SceneFrameSetup& setup)
{
    Destroy();
    char error[256];
    if (!CheckGBufferFormats(setup.device, error, sizeof(error)))
    {
        rhi::RhiLogV(LogVerbosity::Error, "scene frame: %s", error);
        return false;
    }
    device_ = setup.device;
    resources_ = setup.resources;
    gbuffer_layer_ = setup.gbuffer_layer;
    exposure_ = setup.exposure;
    MaterialSystemDesc md;
    md.resources = setup.resources;
    md.prewarm_pipelines = setup.prewarm_pipelines;
    materials_ = MakeUnique<MaterialSystem>(setup.device, md);
    // The joint palette's room: the setup's, else the setting (48 bytes a matrix; it was not read before 2026-11-20, so
    // every program had 1024 matrices and a character of several skinned meshes was partly not drawn).
    u32 joints = setup.max_joint_matrices;
    if (joints == 0)
    {
        joints = 1024;
        if (setup.initial_settings != nullptr)
        {
            const i64 bytes = setup.initial_settings->GetInt(settings::kJointPaletteBytes);
            const i64 matrices = bytes / 48;
            joints = matrices < 1 ? 1u
                                  : (matrices > static_cast<i64>(kMaxJointMatrices) ? kMaxJointMatrices
                                                                                    : static_cast<u32>(matrices));
        }
    }
    frame_ = MakeUnique<FrameResources>(setup.device, setup.max_objects, setup.max_lights, joints);
    if (!frame_->RegisterWith(setup.resources) || !materials_->Valid() || !frame_->Valid())
    {
        rhi::RhiLogV(LogVerbosity::Error, "scene frame: could not create the material system or the frame buffers");
        Destroy();
        return false;
    }
    templates_ = CreateGBufferTemplates(materials_.Get());
    gbuffer_ = MakeUnique<GBufferPass>(setup.device, materials_.Get(), frame_.Get());
    lighting_ = MakeUnique<LightingPass>(setup.device, materials_.Get(), frame_.Get());
    tonemap_ = MakeUnique<TonemapPass>(setup.device);
    scale_ = MakeUnique<ScalePass>(setup.device);
    smaa_ = MakeUnique<SmaaPass>(setup.device);
    motion_background_ = MakeUnique<MotionBackgroundPass>(setup.device);
    temporal_ = MakeUnique<TemporalPass>(setup.device);
    views_ = MakeUnique<ViewHistories>(setup.device);
    sky_ = MakeUnique<SkyPass>(setup.device, materials_.Get(), frame_.Get());
    terrain_ = MakeUnique<TerrainPass>(setup.device, materials_.Get(), frame_.Get());
    shadow_casters_ = MakeUnique<ShadowCasters>(materials_.Get(), frame_.Get());
    sun_pass_ = MakeUnique<ShadowPass>(setup.device, materials_.Get(), frame_.Get());
    atlas_pass_ = MakeUnique<ShadowPass>(setup.device, materials_.Get(), frame_.Get());
    atlas_map_ = MakeUnique<ShadowAtlasMap>(setup.device);
    debug_view_ = MakeUnique<GBufferDebugView>(setup.device);
    shadow_debug_ = MakeUnique<ShadowDebugView>(setup.device);
    const bool registered = lighting_->RegisterWith(setup.resources) && tonemap_->RegisterWith(setup.resources) &&
                            sky_->RegisterWith(setup.resources) && terrain_->RegisterWith(setup.resources) &&
                            scale_->RegisterWith(setup.resources) && smaa_->RegisterWith(setup.resources) &&
                            motion_background_->RegisterWith(setup.resources) &&
                            temporal_->RegisterWith(setup.resources) && views_->RegisterWith(setup.resources) &&
                            sun_pass_->RegisterWith(setup.resources) && atlas_pass_->RegisterWith(setup.resources) &&
                            atlas_map_->RegisterWith(setup.resources) && debug_view_->RegisterWith(setup.resources) &&
                            shadow_debug_->RegisterWith(setup.resources);
    if (!registered || !templates_.plain.IsValid() || !templates_.colored.IsValid() || !lighting_->Valid() ||
        !tonemap_->Valid() || !debug_view_->Valid())
    {
        rhi::RhiLogV(LogVerbosity::Error, "scene frame: could not create the render passes");
        Destroy();
        return false;
    }
    RendererDesc rd;
    rd.device = setup.device;
    rd.swapchain = setup.swapchain;
    rd.scheduler = setup.scheduler;
    rd.resources = setup.resources;
    rd.host = setup.host;
    rd.create_info = setup.create_info;
    rd.initial_settings = setup.initial_settings;
    rd.window = setup.window;
    rd.recovery = setup.recovery;
    rd.before_present = setup.before_present;
    rd.before_present_user = setup.before_present_user;
    rd.build = &SceneFrame::Build;
    rd.build_user = this;
    renderer_ = MakeUnique<Renderer>(rd);
    if (setup.font_path != nullptr)
    {
        // The overlay is optional: a missing font or a device without the text shaders leaves the frame without it,
        // with the reason logged.
        text::FontOptions fo;
        if (font_library_.IsInitialized() || font_library_.Initialize().Ok())
        {
            const text::Status opened = text::Font::OpenFile(
                font_library_, io::Path(StringView(setup.font_path, CStrLength(setup.font_path))), fo, &font_);
            if (opened.Ok() &&
                !text_.Create(setup.device, &atlas_, TextRendererDesc{rhi::Format::RGBA8_SRGB, 4096}, setup.resources))
            {
                font_.Close();
            }
            else if (!opened.Ok())
            {
                rhi::RhiLogV(LogVerbosity::Warn, "scene frame: the overlay font '%s' did not open: %s", setup.font_path,
                             opened.message);
            }
        }
    }
    return true;
}

bool SceneFrame::OpenLabelFont(ByteSpan data)
{
    rhi::Device* device = CurrentDevice();
    if (device == nullptr)
    {
        return false;
    }
    if (font_.IsOpen())
    {
        return text_.Live();
    }
    if (!font_library_.IsInitialized() && !font_library_.Initialize().Ok())
    {
        return false;
    }
    const text::Status opened = text::Font::Open(font_library_, data, text::FontOptions{}, &font_);
    if (!opened.Ok())
    {
        rhi::RhiLogV(LogVerbosity::Warn, "scene frame: the label font did not open: %s", opened.message);
        return false;
    }
    if (!text_.Create(device, &atlas_, TextRendererDesc{rhi::Format::RGBA8_SRGB, 8192}, resources_))
    {
        font_.Close();
        return false;
    }
    return true;
}

const text::TextLayout* SceneFrame::LabelLayout(StringView text, const text::TextStyle& style, u64 frame)
{
    if (CachedLabel* c = label_cache_.Find(detail::LabelKeyView{style.pixel_size, text}))
    {
        c->used_frame = frame;
        label_missing_ += c->missing;
        return &c->layout;
    }
    CachedLabel c;
    if (!text::Layout(text, style, text::LayoutOptions{}, &c.layout).Ok())
    {
        return nullptr;
    }
    for (usize g = 0; g < c.layout.glyphs.Size(); ++g)
    {
        c.missing += c.layout.glyphs[g].glyph == 0 ? 1u : 0u;
    }
    c.used_frame = frame;
    label_missing_ += c.missing;
    detail::LabelKey key;
    key.pixel_size = style.pixel_size;
    key.text.Append(text);
    return &label_cache_.Emplace(Move(key), Move(c)).value->layout;
}

void SceneFrame::DropUnusedLabels(u64 frame)
{
    // Collect, then remove: the map is not changed while it is walked. The views point into keys that stay until their
    // own removal, which looks them up first.
    Vector<detail::LabelKeyView> unused;
    for (const auto& [key, label] : label_cache_)
    {
        if (label.used_frame != frame)
        {
            unused.Push(detail::LabelKeyView{key.pixel_size, key.text.View()});
        }
    }
    for (const detail::LabelKeyView& key : unused)
    {
        label_cache_.Remove(key);
    }
}

void SceneFrame::BeginLabels()
{
    labels_.Clear();
    label_text_.Clear();
}

bool SceneFrame::AddLabel(StringView utf8, f32 x, f32 y, u32 pixel_size, u32 color, u32 anchor)
{
    if (!LabelsAvailable() || labels_.Size() >= 1024)
    {
        return false;
    }
    Label label;
    label.x = x;
    label.y = y;
    label.pixel_size = pixel_size;
    label.color = color;
    label.anchor = anchor;
    label.text_begin = static_cast<u32>(label_text_.Size());
    label.text_length = static_cast<u32>(utf8.Length());
    label_text_.Append(utf8.Data(), utf8.Length());
    labels_.Push(label);
    return true;
}

bool SceneFrame::SetOverlay(bool on, StringView greeting, StringView status)
{
    if (!font_.IsOpen())
    {
        return false;
    }
    overlay_on_ = on;
    greeting_.Clear();
    greeting_.Append(greeting.Data(), greeting.Length());
    status_.Clear();
    status_.Append(status.Data(), status.Length());
    return true;
}

void SceneFrame::Rebind(rhi::Device* device, rhi::Swapchain* swapchain)
{
    if (!renderer_)
    {
        return;
    }
    device_ = device;
    shadow_room_failed_ = false;
    CutHistory();
    if (!environment_cube_)
    {
        environment_tried_ = false;  // a new device may make the cube a failed build could not
    }
    renderer_->Rebind(device, swapchain);
}

void SceneFrame::SetSky(const SkySettings& settings, f32 sky_reflection)
{
    ENGINE_ASSERT(SkySettingsValid(settings), "SceneFrame::SetSky: the sky settings are invalid");
    sky_settings_ = settings;
    sky_reflection_ = sky_reflection;
    if (!lighting_)
    {
        return;
    }
    // What the lit surfaces reflect and what the accumulation target clears to behind a flat colour.
    Vec3 reflected = settings.color;
    Vec3 background = settings.color;
    GpuTexturePtr environment;
    if (settings.mode == SkyMode::None)
    {
        reflected = background = Vec3(0.0f, 0.0f, 0.0f);
    }
    else if (settings.mode == SkyMode::Procedural || settings.mode == SkyMode::Cube)
    {
        reflected = settings.horizon * settings.exposure;
        background = Vec3(0.0f, 0.0f, 0.0f);
        if (settings.mode == SkyMode::Cube && settings.cube && settings.cube->Valid() &&
            settings.cube->Desc().dimension == rhi::TextureDimension::Cube)
        {
            environment = settings.cube;
        }
        else
        {
            // The procedural sky's cube, made again only when its gradient changes.
            if (!environment_tried_ || !SkyEnvironmentSame(settings, environment_source_))
            {
                environment_cube_ = MakeSkyEnvironmentCube(device_, resources_, settings);
                environment_source_ = settings;
                environment_tried_ = true;  // a failed build is not repeated every frame
            }
            environment = environment_cube_;
        }
    }
    lighting_->SetBackground(background);
    lighting_->SetSkyReflection(sky_reflection);
    lighting_->SetSkyReflectionColor(reflected);
    lighting_->SetEnvironmentCube(
        environment, settings.ambient_intensity,
        settings.mode == SkyMode::Cube && environment.Get() == settings.cube.Get() ? settings.rotation : 0.0f);
}

void SceneFrame::CutHistory()
{
    if (views_)
    {
        views_->Cut();
    }
}

void SceneFrame::FollowSettings(const RenderSettings& wanted)
{
    if (renderer_ && renderer_->TakeSceneSettings(wanted))
    {
        CutHistory();
    }
}

void SceneFrame::SetTerrainSelect(const TerrainSelectSettings& settings)
{
    ENGINE_ASSERT(IsFinite(settings.first_range) && settings.first_range > 0.0f && settings.morph_fraction >= 0.0f &&
                      settings.morph_fraction < 1.0f && settings.max_distance >= 0.0f,
                  "SceneFrame::SetTerrainSelect: a setting is out of range");
    terrain_select_ = settings;
    terrain_select_set_ = true;
}

TerrainSelectSettings SceneFrame::TerrainSelect() const
{
    if (terrain_select_set_ || !renderer_)
    {
        return terrain_select_;
    }
    const RenderSettings& values = renderer_->Settings();
    TerrainSelectSettings select;
    select.first_range = values.GetFloat(settings::kTerrainFirstRange);
    select.morph_fraction = values.GetFloat(settings::kTerrainMorphFraction);
    select.max_distance = values.GetFloat(settings::kTerrainMaxDistance);
    return select;
}

FrameStatus SceneFrame::Render(const RenderScene* scene, const Camera* camera, const FrameTarget* offscreen)
{
    return renderer_->RenderFrame(scene, camera, offscreen);
}

void SceneFrame::PrepareTerrains(const RenderScene& scene, const Camera& camera, u64 frame_index)
{
    terrain_->BeginFrame(frame_index);
    refused_terrains_.Clear();
    for (u32 slot = 0; slot < scene.TerrainSlotCount(); ++slot)
    {
        if (!scene.TerrainSlotAlive(slot))
        {
            continue;
        }
        const TerrainObject& object = scene.TerrainAt(slot);
        if ((object.flags & ObjectFlags::kNotDrawn) != 0)
        {
            continue;
        }
        const TerrainSource& source = *object.source;
        TerrainDraw draw;
        Vec3 local;
        const TerrainSelectSettings select = TerrainDrawOf(object, camera, &local, &draw);
        const Frustum frustum = Frustum::FromViewProjection(camera.ViewProjection() * object.world);
        tile_scratch_.Clear();
        source.tiles.Select(local, &frustum, select, &tile_scratch_);
        terrain_->CountDropped(source.tiles.KeepNearest(local, terrain_->TileRoom(), &tile_scratch_));
        const bool taken = terrain_->Add(draw, Span<const TerrainTile>(tile_scratch_.Data(), tile_scratch_.Size()));
        if (!taken && tile_scratch_.Size() != 0)
        {
            refused_terrains_.Push(slot);
        }
    }
}

void SceneFrame::PrepareShadowTerrains(const RenderScene& scene, const Camera& camera)
{
    for (u32 slot = 0; slot < scene.TerrainSlotCount(); ++slot)
    {
        if (!scene.TerrainSlotAlive(slot))
        {
            continue;
        }
        const TerrainObject& object = scene.TerrainAt(slot);
        bool refused = false;
        for (const u32 other : refused_terrains_)
        {
            refused = refused || other == slot;
        }
        if (refused || (object.flags & (ObjectFlags::kHidden | ObjectFlags::kNoShadow)) != 0)
        {
            continue;
        }
        TerrainDraw draw;
        Vec3 local;
        const TerrainSelectSettings select = TerrainDrawOf(object, camera, &local, &draw);
        for (u32 view = 0; view < shadow_views_.Size() && view < kMaxShadowTerrainViews; ++view)
        {
            if (shadow_views_[view].unused)
            {
                continue;
            }
            // Chosen from the camera's place, culled by the view: the levels are those the camera draws.
            const Frustum& in_scene = shadow_views_[view].frustum;
            Frustum frustum;
            const Mat4& w = object.world;
            for (u32 i = 0; i < 6; ++i)
            {
                const Plane& p = in_scene.planes[i];
                const Vec3& n = p.normal;
                frustum.planes[i].normal = Vec3(w.col[0][0] * n.x + w.col[0][1] * n.y + w.col[0][2] * n.z,
                                                w.col[1][0] * n.x + w.col[1][1] * n.y + w.col[1][2] * n.z,
                                                w.col[2][0] * n.x + w.col[2][1] * n.y + w.col[2][2] * n.z);
                frustum.planes[i].d = n.Dot(Vec3(w.col[3][0], w.col[3][1], w.col[3][2])) + p.d;
            }
            tile_scratch_.Clear();
            object.source->tiles.Select(local, &frustum, select, &tile_scratch_);
            terrain_->CountDroppedShadow(
                object.source->tiles.KeepNearest(local, terrain_->ShadowTileRoom(), &tile_scratch_));
            const bool added = terrain_->AddShadow(
                view, draw, Span<const TerrainTile>(tile_scratch_.Data(), tile_scratch_.Size()), local);
            if (added && shadow_views_[view].perspective)
            {
                AppendTerrain(draw, local, Span<const TerrainTile>(tile_scratch_.Data(), tile_scratch_.Size()),
                              &signatures_[view]);
            }
        }
    }
    shadow_stats_.terrain_tiles = terrain_->ShadowTiles();
    shadow_stats_.terrain_tiles_dropped = terrain_->DroppedShadowTiles();
    if (shadow_stats_.terrain_tiles_dropped != 0 && !reported_shadow_tiles_)
    {
        rhi::RhiLogV(LogVerbosity::Warn,
                     "scene frame: no room for %u terrain tiles in the shadow views: parts of the terrain cast nothing",
                     shadow_stats_.terrain_tiles_dropped);
    }
    reported_shadow_tiles_ = shadow_stats_.terrain_tiles_dropped != 0;
}

TerrainSelectSettings SceneFrame::TerrainDrawOf(const TerrainObject& object, const Camera& camera, Vec3* local,
                                                TerrainDraw* draw) const
{
    const TerrainSource& source = *object.source;
    // The camera in terrain space: the world matrix is a turn about y and a translation, so its inverse is the
    // transposed turn.
    const Mat4& w = object.world;
    const Vec3 d = camera.position - Vec3(w.col[3][0], w.col[3][1], w.col[3][2]);
    *local = Vec3(w.col[0][0] * d.x + w.col[0][1] * d.y + w.col[0][2] * d.z,
                  w.col[1][0] * d.x + w.col[1][1] * d.y + w.col[1][2] * d.z,
                  w.col[2][0] * d.x + w.col[2][1] * d.y + w.col[2][2] * d.z);
    TerrainSelectSettings select = TerrainSelect();
    select.first_range = FMax(select.first_range, 3.0f * static_cast<f32>(kTerrainTileCells) * source.cell_size);
    // the morph the seams need (a setting above it would open cracks between tiles of different levels)
    select.morph_fraction = FMin(select.morph_fraction, TerrainMaxMorphFraction(select.first_range, source.cell_size));
    draw->height = source.height;
    draw->samples_x = source.samples_x;
    draw->samples_z = source.samples_z;
    draw->cell_size = source.cell_size;
    draw->range_min = source.range_min;
    draw->range_max = source.range_max;
    draw->world = w;
    draw->material = object.material;
    draw->select = select;
    return select;
}

bool SceneFrame::ResolveFrameShadows(const FrameContext& context, ShadowPreset* preset)
{
    const RenderSettings& settings = renderer_->Settings();
    const ShadowQuality wanted = static_cast<ShadowQuality>(settings.GetEnum(settings::kShadows));
    const ResolvedShadows shadows = ResolveShadows(wanted, context.device->Caps());
    if (wanted != reported_shadows_)
    {
        reported_shadows_ = wanted;
        shadow_room_failed_ = false;
        char name[16] = {};
        settings.ValueToString(settings::kShadows, name, sizeof(name));
        if (shadows.quality != wanted)
        {
            rhi::RhiLogV(LogVerbosity::Warn, "scene frame: shadows '%s' are not available; drawing without", name);
        }
        else if (shadows.reduced)
        {
            rhi::RhiLogV(LogVerbosity::Warn,
                         "scene frame: shadows '%s' use smaller maps here: cascades of %u and an atlas of %u texels",
                         name, shadows.preset.cascade_size, shadows.preset.atlas_size);
        }
    }
    *preset = shadows.preset;
    // The other debug layers show the G-buffer, which has no shadows.
    const bool on = shadows.quality != ShadowQuality::Off && (gbuffer_layer_ < 0 || ShowsShadows()) &&
                    sun_pass_->Valid() && atlas_pass_->Valid();
    // Every object may be out of the picture and cast into it, so the casters get as much room as what is drawn.
    const u32 joints = frame_->MaxJointMatrices();
    if (!on || shadow_room_failed_)
    {
        frame_->SetCasterRoom(0, 0);  // makes missing buffers again too; Build checks that there are some
        atlas_map_->Drop();
        return false;
    }
    if (!frame_->SetCasterRoom(frame_->MaxObjects(), Min(joints, kMaxJointMatrices - joints)))
    {
        shadow_room_failed_ = true;
        rhi::RhiLogV(LogVerbosity::Warn, "scene frame: no memory for the shadow casters; drawing without shadows");
        return false;
    }
    return true;
}

// What holds an instanced object in scene space, from its chunks' or roots' boxes (never one instance at a time).
static Aabb InstancedBounds(const InstancedObject& object)
{
    Aabb local = Aabb::Empty();
    const auto grow = [&local](const Vec3d& origin, const Aabb& box, f32 margin)
    {
        if (!box.IsEmpty())
        {
            const Vec3 o(static_cast<f32>(origin.x), static_cast<f32>(origin.y), static_cast<f32>(origin.z));
            const Vec3 m(margin, margin, margin);
            local = Union(local, Aabb{o + box.min - m, o + box.max + m});
        }
    };
    if (object.tree.Get() != nullptr)
    {
        const InstanceTree& tree = *object.tree.Get();
        for (u32 r = 0; r < tree.RootCount(); ++r)
        {
            const InstanceTreeNode& node = tree.Node(tree.RootIndex(r));
            grow(node.origin, node.subtree_bounds, 0.0f);
        }
    }
    else if (object.set.Get() != nullptr && object.mesh != nullptr)
    {
        for (u32 chunk = 0; chunk < object.set->ChunkCount(); ++chunk)
        {
            const InstanceChunkInfo info = object.set->Chunk(chunk);
            grow(info.origin, info.box, InstanceMeshRadius(*object.mesh) * info.max_scale);
        }
    }
    Aabb out = Aabb::Empty();
    for (u32 corner = 0; corner < 8 && !local.IsEmpty(); ++corner)
    {
        const Vec3 p((corner & 1) != 0 ? local.max.x : local.min.x, (corner & 2) != 0 ? local.max.y : local.min.y,
                     (corner & 4) != 0 ? local.max.z : local.min.z);
        const Vec3 q = object.position + object.rotation.RotateVector(p * object.scale);
        out = Union(out, Aabb{q, q});
    }
    return out;
}

Aabb SceneFrame::ShadowCasterBounds(const RenderScene& scene)
{
    constexpr u32 kSkip = ObjectFlags::kHidden | ObjectFlags::kNoShadow;
    Aabb around = Aabb::Empty();
    for (u32 slot = 0; slot < scene.SlotCount(); ++slot)
    {
        if (scene.SlotAlive(slot) && (scene.ObjectAt(slot).flags & kSkip) == 0)
        {
            around = Union(around, scene.ObjectAt(slot).bounds.box);
        }
    }
    const auto add = [&around](const Aabb& box, const Mat4& world)
    {
        for (u32 corner = 0; corner < 8 && !box.IsEmpty(); ++corner)
        {
            const Vec3 p((corner & 1) != 0 ? box.max.x : box.min.x, (corner & 2) != 0 ? box.max.y : box.min.y,
                         (corner & 4) != 0 ? box.max.z : box.min.z);
            const Vec4 q = world * Vec4(p.x, p.y, p.z, 1.0f);
            around = Union(around, Aabb{Vec3(q.x, q.y, q.z), Vec3(q.x, q.y, q.z)});
        }
    };
    for (u32 slot = 0; slot < scene.TerrainSlotCount(); ++slot)
    {
        if (scene.TerrainSlotAlive(slot) && (scene.TerrainAt(slot).flags & kSkip) == 0)
        {
            const TerrainObject& object = scene.TerrainAt(slot);
            const TerrainSource& source = *object.source;
            const Vec3 far_corner(static_cast<f32>(source.samples_x - 1) * source.cell_size, source.range_max,
                                  static_cast<f32>(source.samples_z - 1) * source.cell_size);
            add(Aabb{Vec3(0.0f, source.range_min, 0.0f), far_corner}, object.world);
        }
    }
    for (u32 slot = 0; slot < scene.InstancedSlotCount(); ++slot)
    {
        if (scene.InstancedSlotAlive(slot) && (scene.InstancedAt(slot).flags & kSkip) == 0)
        {
            const Aabb box = InstancedBounds(scene.InstancedAt(slot));
            around = box.IsEmpty() ? around : Union(around, box);
        }
    }
    return around;
}

void SceneFrame::AddSunViews(const RenderScene& scene, const Camera& camera, const ShadowPreset& preset, f32 distance,
                             Vector<ShadowViewData>* data)
{
    u32 sun = 0;
    bool found = false;
    for (u32 slot = 0; slot < scene.LightSlotCount(); ++slot)
    {
        if (!scene.LightSlotAlive(slot))
        {
            continue;
        }
        const Light& light = scene.LightAt(slot);
        if (light.type != LightType::Directional || !light.casts_shadows || !(light.intensity > 0.0f) ||
            !(light.color.LengthSquared() > 0.0f) || !(light.direction.LengthSquared() > 0.0f))
        {
            continue;
        }
        if (found)
        {
            ++shadow_stats_.suns_without_map;
            continue;
        }
        found = true;
        sun = slot;
    }
    if (shadow_stats_.suns_without_map != 0 && !reported_suns_)
    {
        rhi::RhiLogV(LogVerbosity::Warn,
                     "scene frame: only the first directional light has a shadow map; %u more cast no shadow",
                     shadow_stats_.suns_without_map);
    }
    reported_suns_ = shadow_stats_.suns_without_map != 0;
    if (!found)
    {
        return;
    }
    Aabb around = Aabb::Empty();
    const bool clamp = renderer_->GetDevice()->Caps().depth_clamp;
    if (!clamp)  // else the map's near side need not reach the casters: they are flattened onto it
    {
        around = ShadowCasterBounds(scene);
    }
    Array<ShadowCascade, kMaxShadowCascades> cascades;
    const u32 count = SunCascades(camera, scene.LightAt(sun).direction, scene.RenderOrigin(), preset, distance,
                                  clamp ? nullptr : &around, &cascades);
    if (count == 0)
    {
        return;
    }
    u32 width = 0;
    u32 height = 0;
    SunMapExtent(preset, &width, &height);
    for (u32 i = 0; i < count; ++i)
    {
        const ShadowTile tile{i, SunTile(preset, i)};
        shadow_views_.Push(cascades[i].view);
        sun_tiles_.Push(tile);
        ShadowViewData view = MakeShadowViewData(cascades[i].view, tile.rect, width, height, preset);
        view.range.x = cascades[i].blend_distance;
        view.range.y = cascades[i].far_distance;
        data->Push(view);
    }
    light_shadows_.Push(LightShadow{sun, 0, count});
    shadow_stats_.sun_cascades = count;
}

void SceneFrame::AddLocalViews(const RenderScene& scene, const Camera& camera, const FrameData& frame,
                               const ShadowPreset& preset, u32 height, Vector<ShadowViewData>* data)
{
    const Frustum frustum = Frustum::FromViewProjection(frame.view_projection);
    // Pixels a metre covers at a distance of one metre.
    const f32 focal = 0.5f * static_cast<f32>(height) / Tan(0.5f * camera.fov_y);
    atlas_requests_.Clear();
    // Only the lights the light buffer holds: a tile for one that is not drawn would be taken from one that is.
    frame_->LocalLightSlots(scene, frame, &atlas_lights_);
    for (const u32 slot : atlas_lights_)
    {
        const Light& light = scene.LightAt(slot);
        const bool spot = light.type == LightType::Spot && light.outer_cone > 0.0f;
        if ((!spot && light.type != LightType::Point) || !light.casts_shadows || !(light.intensity > 0.0f) ||
            !(light.color.LengthSquared() > 0.0f) || !(light.radius > 0.0f))
        {
            continue;
        }
        const f32 squared = (light.position - camera.position).LengthSquared();
        const f32 outside = squared - light.radius * light.radius;
        AtlasRequest request;
        request.light = slot;
        request.tiles = spot ? 1 : kPointShadowFaces;
        request.radius_pixels = outside > 0.0f ? light.radius / Sqrt(outside) * focal : 1.0e9f;  // inside it: all
        atlas_requests_.Push(request);
    }
    if (atlas_requests_.Empty())
    {
        return;
    }
    if (!atlas_map_->Ensure(preset))
    {
        shadow_stats_.atlas_dropped = static_cast<u32>(atlas_requests_.Size());
        return;
    }
    ShadowAtlasPlan& plan = atlas_map_->Tiles();
    const u32 views_left = kMaxShadowViews - static_cast<u32>(shadow_views_.Size());
    const AtlasPlanStats planned = plan.Plan(Span<const AtlasRequest>(atlas_requests_.Data(), atlas_requests_.Size()),
                                             &atlas_grants_, views_left);
    const u32 border = ShadowBorder(preset);
    for (const AtlasGrant& grant : atlas_grants_)  // the most important first
    {
        const Light& light = scene.LightAt(grant.light);
        const u32 first = static_cast<u32>(shadow_views_.Size());
        for (u32 face = 0; face < grant.tiles; ++face)  // a spot light has one
        {
            ShadowView view = light.type == LightType::Spot ? SpotShadowView(light, grant.size, border)
                                                            : PointShadowView(light, face, grant.size, border);
            view.unused = light.type == LightType::Point && !PointFaceSeen(frustum, light, face);
            // An unseen face keeps its tile: it is cleared like the others, and nothing is drawn into it.
            shadow_stats_.atlas_faces_unused += view.unused ? 1u : 0u;
            atlas_tiles_.Push(ShadowTile{first + face, grant.rects[face]});
            shadow_views_.Push(view);
            data->Push(MakeShadowViewData(view, grant.rects[face], plan.AtlasSize(), plan.AtlasSize(), preset));
        }
        light_shadows_.Push(LightShadow{grant.light, first, grant.tiles});
        // The sun's views, before these, have none.
        signatures_.Resize(shadow_views_.Size());
        for (u32 face = 0; face < grant.tiles; ++face)
        {
            ShadowSignature& signature = signatures_[first + face];
            signature.Clear();
            signature.origin = scene.RenderOrigin();
            if (shadow_views_[first + face].unused)
            {
                signature.Add(0);  // an empty tile, wherever the light is
                continue;
            }
            signature.Add(1);
            signature.places.Push(light.position);
            signature.Add(static_cast<u32>(light.type));
            signature.Add(face);
            signature.AddFloat(light.radius);
            if (light.type == LightType::Spot)
            {
                signature.AddBytes(&light.direction, sizeof(light.direction));
                signature.AddFloat(light.outer_cone);
            }
            signature.Add(border);
            signature.Add(static_cast<u32>(atlas_map_->Format()));
            signature.Add(static_cast<u32>(preset.depth_bias));
            signature.AddFloat(preset.depth_bias_slope);
        }
        ++shadow_stats_.atlas_lights;
    }
    shadow_stats_.atlas_halved = planned.halved;
    shadow_stats_.atlas_dropped = planned.dropped;
}

rhi::TextureHandle SceneFrame::ShadowAtlas(Vector<rhi::ScissorRect>* tiles) const
{
    tiles->Clear();
    for (const ShadowTile& tile : atlas_tiles_)
    {
        tiles->Push(tile.rect);
    }
    return atlas_map_ ? atlas_map_->Texture() : rhi::TextureHandle{};
}

void SceneFrame::AppendTerrain(const TerrainDraw& draw, const Vec3& camera, Span<const TerrainTile> tiles,
                               ShadowSignature* out)
{
    const rhi::TextureHandle height = draw.height->Handle();
    out->AddBytes(&height, sizeof(height));
    out->Add(draw.samples_x);
    out->Add(draw.samples_z);
    out->AddFloat(draw.cell_size);
    out->AddFloat(draw.range_min);
    out->AddFloat(draw.range_max);
    out->AddFloat(draw.select.first_range);
    out->AddFloat(draw.select.morph_fraction);
    out->AddFloat(draw.select.max_distance);
    out->AddBytes(&draw.world.col[0], 3 * sizeof(draw.world.col[0]));
    out->places.Push(Vec3(draw.world.col[3].x, draw.world.col[3].y, draw.world.col[3].z));
    out->AddBytes(&camera, sizeof(camera));  // the tiles' morph follows the camera
    out->AddBytes(tiles.Data(), tiles.Size() * sizeof(TerrainTile));
}

void SceneFrame::PrepareShadows(const RenderScene& scene, const Camera& camera, const FrameData& frame,
                                const ShadowPreset& preset, f32 distance, u32 height)
{
    Vector<ShadowViewData> data;
    AddSunViews(scene, camera, preset, distance, &data);
    if (!ShowsShadows())  // that layer draws the sun's map only
    {
        AddLocalViews(scene, camera, frame, preset, height, &data);
    }
    if (shadow_stats_.atlas_dropped != 0 && !reported_atlas_full_)
    {
        rhi::RhiLogV(LogVerbosity::Warn, "scene frame: no room for the shadows of %u lights, the least important first",

                     shadow_stats_.atlas_dropped);
    }
    reported_atlas_full_ = shadow_stats_.atlas_dropped != 0;
    if (shadow_views_.Empty())
    {
        return;
    }
    shadow_casters_->Gather(scene, Span<const ShadowView>(shadow_views_.Data(), shadow_views_.Size()), gbuffer_.Get());
    PrepareShadowTerrains(scene, camera);
    for (const ShadowTile& tile : atlas_tiles_)
    {
        shadow_casters_->AppendSignature(tile.view, scene, &signatures_[tile.view]);
    }
    frame_->WriteShadowViews(Span<const ShadowViewData>(data.Data(), data.Size()));
    shadow_stats_.casters = shadow_casters_->Stats();
}

GraphResource SceneFrame::AddAtlas(const FrameContext& context, const ShadowPreset& preset)
{
    if (atlas_tiles_.Empty())
    {
        return {};
    }
    if (atlas_pass_->Recordings() < atlas_recordings_)  // a declared pass never ran: the tiles are not what they say
    {
        atlas_map_->ForgetContents();
    }
    atlas_recordings_ = atlas_pass_->Recordings();
    const bool can_keep = atlas_pass_->CanKeepContents(atlas_map_->Format(), preset.depth_bias,
                                                       preset.depth_bias_slope);
    atlas_draw_tiles_.Clear();
    for (const ShadowTile& tile : atlas_tiles_)
    {
        const bool same = atlas_map_->Drawn().Keep(tile.rect, signatures_[tile.view]);
        if (!same || !keep_shadow_tiles_ || !can_keep)
        {
            atlas_draw_tiles_.Push(tile);
        }
    }
    for (const ShadowTile& tile : atlas_tiles_)
    {
        shadow_stats_.atlas_tiles += shadow_views_[tile.view].unused ? 0u : 1u;
    }
    for (const ShadowTile& tile : atlas_draw_tiles_)
    {
        shadow_stats_.atlas_tiles_drawn += shadow_views_[tile.view].unused ? 0u : 1u;
    }
    shadow_stats_.atlas_tiles_kept = shadow_stats_.atlas_tiles - shadow_stats_.atlas_tiles_drawn;
    const bool contents = atlas_map_->HasContents() && can_keep;
    ShadowTarget target;
    target.format = atlas_map_->Format();
    target.width = atlas_map_->Tiles().AtlasSize();
    target.height = target.width;
    target.depth = context.graph->ImportTexture("shadow_atlas", atlas_map_->Texture(),
                                                contents ? rhi::ResourceState::ShaderRead
                                                         : rhi::ResourceState::Undefined,
                                                rhi::ResourceState::ShaderRead, false);
    if (atlas_draw_tiles_.Empty())
    {
        return target.depth;
    }
    target.keep_contents = contents;  // without any, every tile is new: the whole texture is cleared
    target.depth_bias = preset.depth_bias;
    target.depth_bias_slope = preset.depth_bias_slope;
    target.name = "light_shadows";
    atlas_pass_->AddToGraph(context.graph, target, *context.scene, *shadow_casters_, gbuffer_.Get(),
                            Span<const ShadowView>(shadow_views_.Data(), shadow_views_.Size()),
                            Span<const ShadowTile>(atlas_draw_tiles_.Data(), atlas_draw_tiles_.Size()), terrain_.Get());
    ++atlas_recordings_;
    atlas_map_->SetHasContents();
    shadow_stats_.atlas = atlas_pass_->Stats();
    for (const rhi::ScissorRect& tile : atlas_pass_->RefusedTiles())  // something is missing: draw those again
    {
        atlas_map_->Drawn().Forget(tile);
    }
    return target.depth;
}

GraphResource SceneFrame::AddSunMap(const FrameContext& context, const ShadowPreset& preset)
{
    if (sun_tiles_.Empty())
    {
        return {};
    }
    ShadowTarget target;
    target.format = ShadowMapFormat(*context.device);
    SunMapExtent(preset, &target.width, &target.height);
    rhi::TextureDesc map;
    map.width = target.width;
    map.height = target.height;
    map.format = target.format;
    map.usage = rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled;
    map.debug_name = "sun_shadow_map";
    target.depth = context.graph->CreateTexture("sun_shadow_map", map);
    target.depth_bias = preset.depth_bias;
    target.depth_bias_slope = preset.depth_bias_slope;
    target.name = "sun_shadows";
    sun_pass_->AddToGraph(context.graph, target, *context.scene, *shadow_casters_, gbuffer_.Get(),
                          Span<const ShadowView>(shadow_views_.Data(), shadow_views_.Size()),
                          Span<const ShadowTile>(sun_tiles_.Data(), sun_tiles_.Size()), terrain_.Get());
    shadow_stats_.sun = sun_pass_->Stats();
    return target.depth;
}

void SceneFrame::ClearReactive(const PassExecuteContext& context, void* user)
{
    const SceneFrame* self = static_cast<const SceneFrame*>(user);
    rhi::RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = context.graph->ResolvedTexture(self->reactive_);
    rd.color[0].load = rhi::LoadOp::Clear;  // the clear color is zero
    context.list->BeginRendering(rd);
    context.list->EndRendering();
}

bool SceneFrame::Build(const FrameContext& context, void* user)
{
    SceneFrame* self = static_cast<SceneFrame*>(user);
    if (context.scene == nullptr || context.camera == nullptr)
    {
        return false;
    }
    self->materials_->BeginFrame(context.frame_index);
    self->materials_->FlushMaterials();
    self->shadow_stats_ = SceneShadowStats{};
    self->shadow_views_.Clear();
    self->sun_tiles_.Clear();
    self->atlas_tiles_.Clear();
    self->light_shadows_.Clear();
    ShadowPreset shadow_preset;
    const bool shadows = self->ResolveFrameShadows(context, &shadow_preset);
    if (!self->frame_->Valid())
    {
        return false;  // logged: the buffers could not be made again
    }
    self->shadow_stats_.caster_room = self->frame_->MaxCasters();
    self->frame_->BeginFrame(context.frame_index);
    // The scene goes to the compose hook's target (a viewport's texture) when there is one, else to the frame's target.
    GraphResource scene_target = context.target;
    u32 scene_width = context.width;
    u32 scene_height = context.height;
    rhi::Format scene_format = context.format;
    if (self->compose_.scene_target != nullptr &&
        !self->compose_.scene_target(context, self->compose_.user, &scene_target, &scene_width, &scene_height,
                                     &scene_format))
    {
        return false;
    }
    const RenderSettings& wanted = self->renderer_->Settings();
    const AntiAliasing requested = static_cast<AntiAliasing>(wanted.GetEnum(settings::kAntiAliasing));
    const AntiAliasing method = ResolveAntiAliasing(requested, context.device->Caps());
    if (requested != self->reported_antialiasing_)
    {
        self->reported_antialiasing_ = requested;
        if (method != requested)
        {
            char name[16] = {};
            wanted.ValueToString(settings::kAntiAliasing, name, sizeof(name));
            RenderSettings drawn = wanted;
            drawn.SetEnum(settings::kAntiAliasing, static_cast<u32>(method));
            char instead[16] = {};
            drawn.ValueToString(settings::kAntiAliasing, instead, sizeof(instead));
            rhi::RhiLogV(LogVerbosity::Warn, "scene frame: anti-aliasing '%s' is not available; drawing with '%s'",
                         name, instead);
        }
    }
    // The scene is drawn at the render scale and, if that is another size, filtered to the output after tone mapping.
    const u32 output_width = scene_width;
    const u32 output_height = scene_height;
    const f32 render_scale = wanted.GetFloat(settings::kRenderScale);
    const u32 limit = context.device->Caps().max_texture_dimension_2d;
    bool scaled = false;
    if (render_scale != 1.0f && !self->scale_->Valid() && !self->reported_scale_)
    {
        self->reported_scale_ = true;
        rhi::RhiLogV(LogVerbosity::Warn, "scene frame: this backend has no scale filter; render_scale is ignored");
    }
    if (render_scale != 1.0f && self->scale_->Valid())
    {
        scene_width = ScaledExtent(output_width, render_scale, limit);
        scene_height = ScaledExtent(output_height, render_scale, limit);
        scaled = scene_width != output_width || scene_height != output_height;
    }
    FrameData data = MakeFrameData(*context.camera, scene_width, scene_height, self->time_, self->delta_,
                                   context.frame_index);
    // Each view has its own history. The image of a frame drawn another way says nothing about this one.
    u64 view_key = context.view;
    if (scene_target.index != context.target.index)
    {
        view_key = context.view | (u64{1} << 63);  // the compose hook's own picture, whatever texture holds it
    }
    ViewHistory* view = self->views_->View(view_key, ++self->view_frame_);
    if (view->image_valid && !(view->write && view->write->done))
    {
        view->DropImage();  // the frame that was to write it never ran
    }
    // The debug view shows the G-buffer as one sample a pixel.
    const u32 samples = self->gbuffer_layer_ < 0 ? SamplesOf(method) : 1;
    const bool wanted_temporal = method == AntiAliasing::Taa && self->gbuffer_layer_ < 0 && self->temporal_->Valid();
    // Motion is asked for by the temporal filter or by a pass of the program's; the debug view does without.
    const bool motion = (self->compose_.motion || wanted_temporal) && self->gbuffer_layer_ < 0 && samples == 1 &&
                        context.device->Caps().max_color_attachments >= 5 && self->motion_background_->Valid() &&
                        (!self->terrain_->Valid() || self->terrain_->CanWriteMotion());
    const bool temporal = wanted_temporal && motion && self->views_->EnsureImages(view, scene_width, scene_height);
    if (!temporal)
    {
        self->views_->DropImages(view);
        if (method == AntiAliasing::Taa && self->gbuffer_layer_ < 0 && !self->reported_taa_)
        {
            self->reported_taa_ = true;
            rhi::RhiLogV(LogVerbosity::Warn,
                         "scene frame: the temporal filter cannot run; drawing without anti-aliasing");
        }
    }
    Vec3 origin_shift(0.0f, 0.0f, 0.0f);
    Mat4 background_reproject = Mat4::Identity();
    Vec2 jitter_offset(0.0f, 0.0f);
    if (motion)
    {
        const Vec3d origin = context.scene->RenderOrigin();
        Vec3 previous_position = context.camera->position;
        const bool known = view->has_camera && view->motion.scene == context.scene;
        if (known)
        {
            const Vec3d moved = origin - view->origin;
            origin_shift = Vec3(static_cast<f32>(moved.x), static_cast<f32>(moved.y), static_cast<f32>(moved.z));
            // The previous camera, in this frame's coordinates.
            data.previous_view_projection = view->view_projection * Translation(origin_shift);
            previous_position = view->camera_position - origin_shift;
        }
        else
        {
            view->DropImage();
        }
        // The background is infinitely far: only the camera's turn moves it.
        background_reproject = data.previous_view_projection *
                               Translation(previous_position - context.camera->position) * data.inverse_view_projection;
        view->view_projection = data.motion_view_projection;
        view->camera_position = context.camera->position;
        view->origin = origin;
    }
    view->has_camera = motion;
    self->gbuffer_->SetMotion(motion ? &view->motion : nullptr, origin_shift);
    self->gbuffer_->SetSamples(samples);
    if (temporal)
    {
        // Each frame samples another place in every pixel. Motion and culling use the camera without the offset.
        // The first frame has nothing to blend with, so it is drawn without the offset: one picture on its own is the
        // picture without the filter.
        const Vec2 jitter = view->jitter_index == 0 ? Vec2(0.0f, 0.0f) : TemporalJitter(view->jitter_index - 1);
        ++view->jitter_index;
        const Vec3 offset(2.0f * jitter.x / static_cast<f32>(scene_width),
                          2.0f * jitter.y / static_cast<f32>(scene_height), 0.0f);
        jitter_offset = Vec2(offset.x, offset.y);
        data.projection = Translation(offset) * data.projection;
        data.view_projection = Translation(offset) * data.view_projection;
        data.inverse_view_projection = data.inverse_view_projection * Translation(offset * -1.0f);
    }
    self->frame_->WriteFrameData(data);
    self->gbuffer_->SetViewPosition(context.camera->position);
    self->gbuffer_ok_ = self->gbuffer_->Prepare(*context.scene,
                                                Frustum::FromViewProjection(context.camera->ViewProjection()));
    if (!self->gbuffer_ok_)
    {
        rhi::RhiLogV(LogVerbosity::Warn, "scene frame: some objects were not drawn: %s", self->gbuffer_->LastError());
    }
    self->gbuffer_stats_ = self->gbuffer_->Stats();
    self->PrepareTerrains(*context.scene, *context.camera, context.frame_index);
    if (shadows)
    {
        self->PrepareShadows(*context.scene, *context.camera, data, shadow_preset,
                             wanted.GetFloat(settings::kShadowDistance), scene_height);
    }
    self->light_summary_ = self->lighting_->Prepare(
        *context.scene, data, Span<const LightShadow>(self->light_shadows_.Data(), self->light_shadows_.Size()));
    self->sky_->Prepare(self->sky_settings_);
    self->frame_->Flush();

    GBufferTargets targets = self->gbuffer_->AddToGraph(context.graph, scene_width, scene_height);
    targets.jitter = jitter_offset;
    self->terrain_->AddToGraph(context.graph, targets);
    if (targets.motion.IsValid())
    {
        self->motion_background_->AddToGraph(context.graph, targets.depth, targets.motion, scene_width, scene_height,
                                             background_reproject);
        rhi::TextureDesc mask;
        mask.width = scene_width;
        mask.height = scene_height;
        mask.format = kGBufferReactiveFormat;
        mask.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled;
        mask.debug_name = "reactive_mask";
        targets.reactive = context.graph->CreateTexture("reactive_mask", mask);
        self->reactive_ = targets.reactive;
        context.graph->AddPass("reactive_clear", &SceneFrame::ClearReactive, self)
            .Write(targets.reactive, GraphUsage::ColorAttachment);
    }
    // The debug view shows the G-buffer's values, so no filter touches it.
    const bool wants_smaa = method == AntiAliasing::Smaa && self->gbuffer_layer_ < 0;
    const bool filtered = wants_smaa && self->smaa_->Prepare(scene_format);
    if (wants_smaa && !filtered && !self->reported_smaa_)
    {
        self->reported_smaa_ = true;
        rhi::RhiLogV(LogVerbosity::Warn, "scene frame: the smaa filter could not be made; drawing without");
    }
    rhi::TextureDesc picture_desc;
    picture_desc.width = scene_width;
    picture_desc.height = scene_height;
    picture_desc.format = scene_format;
    picture_desc.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled;
    GraphResource picture = scene_target;  // what the tone map or the debug view writes
    if (scaled || filtered)
    {
        picture_desc.debug_name = "scene_picture";
        picture = context.graph->CreateTexture("scene_picture", picture_desc);
    }
    if (self->ShowsShadows())
    {
        ShadowDebugInput input;
        input.sun_map = self->AddSunMap(context, shadow_preset);
        if (input.sun_map.IsValid())
        {
            SunMapExtent(shadow_preset, &input.map_width, &input.map_height);
            input.views = self->frame_->ShadowViewRegion();
            input.sun = self->light_shadows_[0];
            input.to_light = context.scene->LightAt(input.sun.slot).direction.Normalized();
        }
        self->shadow_debug_->AddToGraph(context.graph, targets, data, input, picture, scene_format);
    }
    else if (self->gbuffer_layer_ >= 0)
    {
        self->debug_view_->SetInverseViewProjection(data.inverse_view_projection);
        self->debug_view_->AddToGraph(context.graph, targets, static_cast<GBufferLayer>(self->gbuffer_layer_), picture,
                                      scene_format, context.camera->near_plane, context.camera->far_plane);
    }
    else
    {
        const GraphResource sun_map = self->AddSunMap(context, shadow_preset);
        const GraphResource atlas = self->AddAtlas(context, shadow_preset);
        const GraphResource accum = self->lighting_->AddToGraph(context.graph, targets, scene_width, scene_height,
                                                                sun_map, atlas);
        self->sky_->AddToGraph(context.graph, targets, accum);
        if (self->compose_.after_lighting != nullptr)
        {
            GBufferTargets lit = targets;
            if (sun_map.IsValid() || atlas.IsValid())
            {
                lit.shadows.views = self->frame_->ShadowViewRegion();
                lit.shadows.sun_map = sun_map;
                lit.shadows.atlas = atlas;
                lit.shadows.lights = {self->light_shadows_.Data(), self->light_shadows_.Size()};
            }
            self->compose_.after_lighting(context, self->compose_.user, lit, accum);
        }
        GraphResource light = accum;
        if (temporal)
        {
            const TemporalInputs inputs{accum, targets.motion, targets.reactive, scene_width, scene_height};
            light = self->temporal_->AddToGraph(context.graph, inputs, view);
        }
        self->tonemap_->AddToGraph(context.graph, light, picture, scene_format, self->exposure_);
    }
    if (filtered)
    {
        GraphResource smoothed = scene_target;
        if (scaled)
        {
            picture_desc.debug_name = "smoothed_picture";
            smoothed = context.graph->CreateTexture("smoothed_picture", picture_desc);
        }
        self->smaa_->AddToGraph(context.graph, picture, smoothed, scene_width, scene_height, scene_format);
        picture = smoothed;
    }
    if (scaled)
    {
        self->scale_->AddToGraph(context.graph, picture, scene_width, scene_height, scene_target, output_width,
                                 output_height, scene_format);
    }
    const bool has_labels = self->labels_.Size() != 0;
    if ((self->overlay_on_ || has_labels) && self->font_.IsOpen() && self->text_.Live())
    {
        // After the passes that wrote the target (the tonemap or the debug view), over their picture.
        // Sizes and margins in logical pixels, times the display scale (TextStyle sizes are device pixels).
        const f32 scale = self->overlay_scale_;
        auto px = [scale](f32 logical) { return static_cast<u32>(LRound(logical * scale)); };
        text::TextStyle big;
        big.font = &self->font_;
        big.pixel_size = px(32);
        big.color = 0xFFFFFFFFu;
        text::TextStyle small = big;
        small.pixel_size = px(14);
        small.color = 0xFFC8C8C8u;
        self->text_.BeginFrame();
        if (self->overlay_on_)
        {
            self->text_.Draw(StringView(self->greeting_.Data(), self->greeting_.Size()), big, text::LayoutOptions{},
                             static_cast<f32>(px(16)), static_cast<f32>(px(12)));
            self->text_.Draw(StringView(self->status_.Data(), self->status_.Size()), small, text::LayoutOptions{},
                             static_cast<f32>(px(16)), static_cast<f32>(px(52)));
        }
        const u64 frame = ++self->label_frame_;
        for (usize i = 0; i < self->labels_.Size(); ++i)
        {
            const Label& label = self->labels_[i];
            text::TextStyle style = big;
            style.pixel_size = label.pixel_size;
            style.color = label.color;
            const StringView text(self->label_text_.Data() + label.text_begin, label.text_length);
            const text::TextLayout* layout = self->LabelLayout(text, style, frame);
            if (layout == nullptr)
            {
                continue;
            }
            const f32 width = layout->width;
            const f32 left = label.anchor == 1 ? label.x : label.anchor == 2 ? label.x - width : label.x - width * 0.5f;
            self->text_.Add(*layout, style, Floor(left + 0.5f), Floor(label.y - layout->height * 0.5f + 0.5f));
        }
        self->DropUnusedLabels(frame);
        self->text_.AddToGraph(context.graph, context.target, context.format, context.width, context.height);
    }
    if (self->compose_.after_scene != nullptr)
    {
        self->compose_.after_scene(context, self->compose_.user);
    }
    if (self->overlay_ != nullptr)
    {
        self->overlay_(context, self->overlay_user_);
    }
    return true;
}

}  // namespace vse::renderer
