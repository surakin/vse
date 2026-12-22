// The script demo's world (Phase 27 Day 475). See demo_world.h.
#include "demo_world.h"
#include "log/log.h"
#include "log/output.h"
#include "containers/hash.h"

#include "asset/resource_id.h"
#include "containers/array.h"
#include "cstr/cstr.h"
#include "cstr/mem_ops.h"
#include "ecs/transform.h"
#include "lang/scalar.h"
#include "os/console.h"
#include "os/os.h"
#include "physics/joint_sync.h"
#include "physics/sync.h"
#include "physics/system.h"
#include "script/backend_registry.h"
#include "script/component_bindings.h"
#include "script/entity_bindings.h"
#include "script/luajit/luajit_backend.h"
#include "script/merge_services.h"
#include "script_media/audio_bindings.h"
#include "script_media/input_bindings.h"
#include "script_physics/physics_events.h"
#include "simulation/system_stages.h"
#include "simulation/tick.h"
#include "storage/builtin_components.h"

namespace script_demo
{

namespace
{

// The demo's own log channel: its diagnostics (a script that did not load, a reload that failed) are log lines, the
// frame statistics are program output.
LogChannel LogDemo("script_demo", LogVerbosity::Info);

constexpr f32 kStep = 1.0f / 60.0f;

physics::RigidBody BodyOf(physics::BodyType type, f32 mass)
{
    physics::RigidBody body;
    body.type = type;
    body.mass = mass;
    return body;
}

physics::Collider BallOf(f32 radius, u8 layer, bool trigger)
{
    physics::Collider collider;
    collider.shape = physics::Shape::MakeSphere(radius);
    collider.layer = layer;
    collider.is_trigger = trigger;
    return collider;
}

ecs::LocalTransform At(f32 x, f32 y, f32 z)
{
    ecs::LocalTransform t;
    t.position = Vec3(x, y, z);
    return t;
}

u64 Mix(u64 h, u64 word)
{
    return Fnv1a64Builder(h).AddWord(word).Value();
}

u64 BitsOf(f32 value)
{
    u32 bits = 0;
    MemCopy(&bits, &value, sizeof(bits));
    return bits;
}

SharedBytesPtr Bytes(StringView text)
{
    return CopyShared(ByteSpan(reinterpret_cast<const byte*>(text.Data()), text.Length()));
}

// The player's keys: two axes, the arrows and W, A, S, D (W and Up go toward -z, away from the camera).
void FillInputMap(script_media::InputMap* map)
{
    using script_media::InputBinding;
    using Pair = Array<InputBinding, 2>;
    const Pair left = {InputBinding::OfKey(os::Key::A), InputBinding::OfKey(os::Key::Left)};
    const Pair right = {InputBinding::OfKey(os::Key::D), InputBinding::OfKey(os::Key::Right)};
    const Pair up = {InputBinding::OfKey(os::Key::W), InputBinding::OfKey(os::Key::Up)};
    const Pair down = {InputBinding::OfKey(os::Key::S), InputBinding::OfKey(os::Key::Down)};
    const auto span = [](const Pair& p) { return Span<const InputBinding>(p.Data(), p.Size()); };
    ENGINE_ASSERT(map->AddAxis(StringView("move_x"), span(left), span(right)), "the input map refused move_x");
    ENGINE_ASSERT(map->AddAxis(StringView("move_z"), span(up), span(down)), "the input map refused move_z");
}

// The pickups' chime: a short mono tone that fades out, made at the mixer's rate.
audio::AudioClipPtr MakeChime(u32 sample_rate)
{
    const u32 frames = sample_rate / 5;  // 0.2 s
    Vector<f32> samples;
    samples.Resize(frames);
    const f32 rate = static_cast<f32>(sample_rate);
    for (u32 i = 0; i < frames; ++i)
    {
        const f32 t = static_cast<f32>(i) / rate;
        const f32 fade = 1.0f - static_cast<f32>(i) / static_cast<f32>(frames);
        samples[i] = 0.4f * fade * fade * (Sin(6.2831853f * 880.0f * t) + 0.5f * Sin(6.2831853f * 1320.0f * t));
    }
    audio::ClipDesc desc;
    desc.format.sample_rate = sample_rate;
    desc.format.layout = audio::ChannelLayout::Mono;
    desc.format.format = audio::SampleFormat::F32;
    desc.frame_count = frames;
    audio::AudioClipPtr clip;
    if (audio::AudioClip::CreateCopy(desc, Span<const f32>(samples.Data(), samples.Size()), "chime", &clip) !=
        audio::ClipStatus::Ok)
    {
        return audio::AudioClipPtr();
    }
    return clip;
}

// The engine's tick with what the game adds to it: the keys before the scripts, the sounds after them, and the times
// the overlay shows. It holds the engine's stages and forwards to them.
template <class Before, class After> class DemoStages final : public sim::TickStages
{
public:
    DemoStages(sim::SystemStages& engine, const Before& before_scripts, const After& after_scripts)
        : engine_(engine), before_scripts_(before_scripts), after_scripts_(after_scripts)
    {
    }
    void Scripts(const sim::TickTime& time) override
    {
        before_scripts_();
        engine_.Scripts(time);
        after_scripts_();
        scripts_done = os::MonotonicTimeNanos();
    }
    void PhysicsFollow(const sim::TickTime& time) override { engine_.PhysicsFollow(time); }
    void Schedule(const sim::TickTime& time) override { engine_.Schedule(time); }
    void PhysicsSettle(const sim::TickTime& time) override { engine_.PhysicsSettle(time); }
    void PhysicsEvents(const sim::TickTime& time) override { engine_.PhysicsEvents(time); }

    u64 scripts_done = 0;

private:
    sim::SystemStages& engine_;
    const Before& before_scripts_;
    const After& after_scripts_;
};

}  // namespace

DemoWorld::DemoWorld(const DemoOptions& options)
    : options_(options), catalog_(&registry_), backend_(script::luajit::CreateLuaJitBackend()),
      physics_(world_.SetResource(physics::PhysicsWorld()))
{
    ENGINE_ASSERT(storage::RegisterBuiltinComponents(&registry_).Ok(), "the builtin components did not register");
    ENGINE_ASSERT(script_physics::RegisterPhysicsComponents(&registry_), "the physics components did not register");
    script_physics::RegisterPhysicsValidators(&catalog_);
    ENGINE_ASSERT(script::RegisterStandardBindings(&bindings_), "the standard bindings did not register");
    ENGINE_ASSERT(script_physics::RegisterPhysicsBindings(&bindings_), "the physics bindings did not register");
    if (options_.mixer != nullptr)
    {
        ENGINE_ASSERT(script_media::RegisterAudioComponents(&registry_), "the audio components did not register");
        ENGINE_ASSERT(script_media::RegisterAudioBindings(&bindings_), "the audio bindings did not register");
        chime_ = MakeChime(options_.sample_rate);
        audio_services_.mixer = options_.mixer;
        audio_services_.clips.resolve = &DemoWorld::ResolveClip;
        audio_services_.clips.user = this;
        audio_services_.voices = &voices_;
        audio_services_.sample_rate = options_.sample_rate;
    }
    if (options_.input)
    {
        ENGINE_ASSERT(script_media::RegisterInputBindings(&bindings_), "the input bindings did not register");
        FillInputMap(&input_map_);
        input_services_.snapshot = &snapshot_;
    }
    String<HeapAllocator> why(HeapAllocator::Default());
    ENGINE_ASSERT(layers_.Parse(StringView("default,world,player,pickup"), &why), "the layer names did not parse");
    services_.world = &physics_;
    services_.layers = &layers_;

    script::ScriptRuntimeConfig config;
    config.backend = backend_.Get();
    config.bindings = &bindings_;
    config.partitions = options_.partitions;
    config.components = &catalog_;
    config.random_seed = options_.seed;
    config.budget.instructions = 5000000;
    runtime_ = MakeUnique<script::ScriptRuntime>(config);
    runtime_->Services().extensions[script::kServicePhysics] = &services_;
    ENGINE_ASSERT(script_physics::RegisterPhysicsCommandKinds(&runtime_->Kinds()),
                  "the command kinds did not register");
    if (options_.mixer != nullptr)
    {
        runtime_->Services().extensions[script::kServiceAudio] = &audio_services_;
        ENGINE_ASSERT(script_media::RegisterAudioCommandKinds(&runtime_->Kinds()),
                      "the audio command kinds did not register");
    }
    if (options_.input)
    {
        runtime_->Services().extensions[script::kServiceInput] = &input_services_;
    }
    if (options_.minted != nullptr)
    {
        // The minted blob, through the resource manager: a module keyed by its id, as `ScriptAssets` adds every script.
        assets_ = MakeUnique<script::ScriptAssets>(&runtime_->Scripts(), options_.minted);
        asset::LoadFailure failure;
        const asset::Status status = assets_->Add(asset::ResourceId::FromValue(kDemoScriptId), &failure);
        if (!status.Ok())
        {
            LogF(LogDemo, LogVerbosity::Error, "the minted script %s did not load", kDemoScriptKey);
            ok_ = false;
        }
    }
    else
    {
        // The built-in copy, as a module under the same key, so that hot reload names it alike.
        const StringView text(BuiltInScript());
        runtime_->Scripts().AddModule(StringView(kDemoScriptKey), StringView(kDemoScriptKey), Bytes(text), 0,
                                      text.Length(), StringView(), true);
    }
    reloader_ = MakeUnique<script::ScriptReloader>(&runtime_->Scripts(), backend_.Get(), true);
    runtime_->Events().Subscribe(StringView("pickup_collected"), &DemoWorld::OnPickup, this);

    physics::StepConfig step;
    step.gravity = Vec3(0.0f, -9.81f, 0.0f);
    step.allow_sleep = false;
    ENGINE_ASSERT(physics_.SetStepConfig(step) == physics::BodyStatus::Ok, "the step configuration was refused");

    // The floor: a wide static box, its top at y = 0, on the `world` layer.
    {
        physics::Collider floor;
        floor.shape = physics::Shape::MakeBox(Vec3(60.0f, 1.0f, 60.0f));
        floor.layer = 1;
        world_.Create(BodyOf(physics::BodyType::Static, 0.0f), floor, At(0.0f, -1.0f, 0.0f));
    }
    // The crowd: a grid of balls above the floor, behaviors in turn.
    static const char* const kBehaviors[] = {"wander", "flock", "flee"};
    u32 side = 1;
    while (side * side < options_.entities)
    {
        ++side;
    }
    const f32 spacing = 1.2f;
    for (u32 i = 0; i < options_.entities; ++i)
    {
        const f32 x = (static_cast<f32>(i % side) - static_cast<f32>(side) * 0.5f) * spacing;
        const f32 z = (static_cast<f32>(i / side) - static_cast<f32>(side) * 0.5f) * spacing;
        const ecs::Entity e = world_.Create(BodyOf(physics::BodyType::Dynamic, 1.0f), BallOf(0.4f, 0, false),
                                            At(x, 0.5f, z));
        world_.Add(e, script::ScriptComponent(StringView(kBehaviors[i % 3])));
        visuals_.Push(Visual{e, static_cast<VisualKind>(i % 3)});
    }
    entity_count_ = options_.entities;
    // The player: a kinematic ball the script walks along a square.
    ecs::Entity player;
    {
        player = world_.Create(BodyOf(physics::BodyType::Kinematic, 0.0f), BallOf(0.5f, 2, false),
                               At(-8.0f, 0.5f, 8.0f));
        world_.Add(player, script::ScriptComponent(StringView("player")));
        visuals_.Push(Visual{player, VisualKind::Player});
    }
    // Pickups: trigger balls on a ring.
    for (u32 i = 0; i < 16; ++i)
    {
        const f32 x = (static_cast<f32>(i % 4) - 1.5f) * 6.0f;
        const f32 z = (static_cast<f32>(i / 4) - 1.5f) * 6.0f;
        const ecs::Entity e = world_.Create(BodyOf(physics::BodyType::Static, 0.0f), BallOf(1.5f, 3, true),
                                            At(x, 0.5f, z));
        script::Value params = script::Value::MakeMap();
        params.Set("id", script::Value::FromInt(static_cast<i64>(i)));
        params.Set("player", script::Value::FromEntity(player));
        world_.Add(e, script::ScriptComponent(StringView("pickup"), Move(params)));
        visuals_.Push(Visual{e, VisualKind::Pickup});
    }
    // The planner and the marker it moves.
    marker_ = world_.Create(ecs::LocalTransform());
    visuals_.Push(Visual{marker_, VisualKind::Marker});
    {
        const ecs::Entity e = world_.Create(ecs::LocalTransform());
        u32 width = 1;
        while (width * width < options_.field_cells)
        {
            ++width;
        }
        script::Value params = script::Value::MakeMap();
        params.Set("cells", script::Value::FromInt(static_cast<i64>(options_.field_cells)));
        params.Set("width", script::Value::FromInt(static_cast<i64>(width)));
        params.Set("marker", script::Value::FromEntity(marker_));
        world_.Add(e, script::ScriptComponent(StringView("planner"), Move(params)));
    }
    physics::SyncBodies(world_, physics_);
    schedule_.Add(physics::MakePhysicsStepSystem(physics::StepMode::OnePerRun).InStage(ecs::kUpdate));
    ENGINE_ASSERT(schedule_.Build().ok, "the schedule did not build");
}

DemoWorld::~DemoWorld() = default;

void DemoWorld::OnPickup(void* user, const script::EventRecord&)
{
    ++static_cast<DemoWorld*>(user)->pickups_;
}

audio::AudioClipConstPtr DemoWorld::ResolveClip(void* user, StringView name)
{
    DemoWorld* self = static_cast<DemoWorld*>(user);
    return name == StringView("chime") ? audio::AudioClipConstPtr(self->chime_) : audio::AudioClipConstPtr();
}

void DemoWorld::Frame(jobs::Scheduler* scheduler, const os::InputState* keys)
{
    physics::StepConfig step = physics_.GetStepConfig();
    const u32 threads = scheduler != nullptr ? static_cast<u32>(scheduler->ParticipantCount()) : 1u;
    if (step.threads != threads)
    {
        step.threads = threads;
        physics_.SetStepConfig(step);
    }
    physics_.SetScheduler(scheduler);  // every frame: the caller may pass another scheduler, or none
    sim::TickWorld systems;
    systems.world = &world_;
    systems.schedule = &schedule_;
    systems.scripts = runtime_.Get();
    systems.scheduler = scheduler;
    sim::SystemStages engine(systems);
    const auto capture = [this, keys]()
    {
        if (options_.input)
        {
            snapshot_.Capture(frames_ + 1, keys != nullptr ? *keys : no_keys_, StringView(), input_map_);
            script_media::EmitInputEvents(snapshot_, runtime_.Get());
        }
    };
    const auto sounds = [this]()
    {
        if (options_.mixer != nullptr)
        {
            script_media::PumpAudioEvents(options_.mixer, &voices_, runtime_.Get());
        }
    };
    DemoStages stages(engine, capture, sounds);
    const u64 t0 = os::MonotonicTimeNanos();
    sim::Tick(stages, sim::TickTime{static_cast<f64>(kStep), 1000000000ull / 60, true});
    world_.EndFrame();
    const u64 t1 = stages.scripts_done;
    const u64 t2 = os::MonotonicTimeNanos();
    last_script_seconds_ = static_cast<f64>(t1 - t0) * 1.0e-9;
    last_physics_seconds_ = static_cast<f64>(t2 - t1) * 1.0e-9;
    ++frames_;
}

bool DemoWorld::Reload(StringView text)
{
    bool deferred = false;
    return ApplyReload(StringView(kDemoScriptKey), Bytes(text), text.Length(), &deferred);
}

bool DemoWorld::ApplyReload(StringView key, SharedBytesPtr bytes, usize size, bool* deferred)
{
    Vector<script::ModuleReplacement> changes;
    script::ModuleReplacement r;
    r.key = String<HeapAllocator>(HeapAllocator::Default(), key);
    r.bytes = Move(bytes);
    r.size = size;
    changes.Push(Move(r));
    script::ReloadReport report;
    const script::Outcome outcome = reloader_->Reload(
        Span<const script::ModuleReplacement>(changes.Data(), changes.Size()), ++reload_tick_ + frames_, &report);
    *deferred = report.deferred.Size() != 0;
    if (!outcome.IsOk())
    {
        LogF(LogDemo, LogVerbosity::Error, "reload failed: %s", outcome.message.CStr());
    }
    else if (!report.applied)
    {
        LogF(LogDemo, LogVerbosity::Warn, "reload not applied: %u compile failures, %u deferred, run failure '%s'",
             static_cast<unsigned>(report.compile_failures.Size()), static_cast<unsigned>(report.deferred.Size()),
             report.run_failure.message.CStr());
    }
    return outcome.IsOk() && report.applied && report.compile_failures.Size() == 0;
}

bool DemoWorld::WatchDirectory(StringView directory)
{
    watcher_ = MakeUnique<script::ScriptDevWatcher>(directory);
    if (!watcher_->Active())
    {
        watcher_.Reset();
        return false;
    }
    watcher_->Watch(asset::ResourceId::FromValue(kDemoScriptId));
    return true;
}

u32 DemoWorld::PollReload()
{
    if (watcher_.Get() == nullptr)
    {
        return 0;
    }
    Vector<script::DevChange> changes;
    watcher_->Poll(&changes);
    u32 applied = 0;
    for (usize i = 0; i < changes.Size(); ++i)
    {
        const script::DevChange& change = changes[i];
        if (change.text.Get() == nullptr)
        {
            continue;
        }
        const usize size = change.text->Bytes().Size();
        bool deferred = false;
        if (ApplyReload(StringView(kDemoScriptKey), change.text, size, &deferred))
        {
            ++applied;
            ++file_reloads_;
            LogF(LogDemo, LogVerbosity::Info, "reloaded the script from its file (%llu bytes)",
                 static_cast<unsigned long long>(size));
        }
        if (!deferred)
        {
            watcher_->Applied(change);  // a refused text is not tried again until the file changes; a deferred one is
        }
    }
    return applied;
}

Vec3 DemoWorld::MarkerPosition() const
{
    const ecs::LocalTransform* t = static_cast<const ecs::World&>(world_).Get<ecs::LocalTransform>(marker_);
    return t != nullptr ? t->position.Narrow() : Vec3(0.0f, 0.0f, 0.0f);
}

u64 DemoWorld::StateHash() const
{
    bool valid = false;
    u64 h = physics_.StateHash(&valid);
    h = Mix(h, valid ? 1u : 0u);
    const Vec3 m = MarkerPosition();
    h = Mix(h, BitsOf(m.x));
    h = Mix(h, BitsOf(m.y));
    h = Mix(h, BitsOf(m.z));
    h = Mix(h, pickups_);
    h = Mix(h, runtime_->Stats().updates);
    h = Mix(h, runtime_->Stats().errors);
    return h;
}

}  // namespace script_demo
