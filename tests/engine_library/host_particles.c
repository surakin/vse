/* Particles through the C API: a C program loads the minted effects of the particle blobs of fixtures, plays them in a
   world with no surface (the CPU simulator), bursts, stops, tunes and moves them, polls their events, reads their
   particles and a hash of them, and checks every refusal the API documents. Then it shows the world on an off-screen
   surface, where the GPU takes the simulation over when the device can, and takes it back when a second surface shows
   the world or the surfaces go. The hash is the one the C++ test (particles_api_test.cpp) gets from the same frames.
   Plain C. */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine/engine_c.h"
#include "host_surface_api.h"
#include "plain_pictures.h"

#define SPRAY_ID 0x9a7100000000ac01ull
#define POPS_ID 0x9a7100000000ac02ull
/* The hash of HashWalk: the same constant is in tests/engine_library/particles_api_test.cpp. */
#define EXPECTED_HASH 0x17b3570094413a8aull

static int g_failures = 0;
static const engine_api* g_api = NULL;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            printf("host_particles: line %d: CHECK failed: %s\n", __LINE__, #condition);                               \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

#define CHECK_STATUS(call, expected)                                                                                   \
    do                                                                                                                 \
    {                                                                                                                  \
        const engine_status got_ = (call);                                                                             \
        if (got_ != (expected))                                                                                        \
        {                                                                                                              \
            printf("host_particles: line %d: %s returned %d, expected %d\n", __LINE__, #call, (int)got_,               \
                   (int)(expected));                                                                                   \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

/* The engine reads the bytes until it is destroyed: they are not freed. */
static void AddBlob(engine_handle engine, uint64_t id, const char* path)
{
    engine_resource_add_info info;
    unsigned char* data = NULL;
    long length = 0;
    FILE* f = fopen(path, "rb");
    if (f != NULL)
    {
        fseek(f, 0, SEEK_END);
        length = ftell(f);
        fseek(f, 0, SEEK_SET);
        data = (unsigned char*)malloc((size_t)length);
        if (data != NULL && fread(data, 1, (size_t)length, f) != (size_t)length)
        {
            length = 0;
        }
        fclose(f);
    }
    CHECK(length > 0);
    memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    info.id = id;
    info.bytes = data;
    info.size = (size_t)length;
    CHECK_STATUS(g_api->resource_add(engine, &info), ENGINE_OK);
}

static void Frames(engine_handle engine, int count)
{
    engine_frame_info frame;
    int i;
    memset(&frame, 0, sizeof(frame));
    frame.struct_size = sizeof(frame);
    frame.delta_seconds = 1.0 / 60.0;
    for (i = 0; i < count; ++i)
    {
        CHECK_STATUS(g_api->frame(engine, &frame, NULL), ENGINE_OK);
    }
}

static engine_particle_effect Effect(uint64_t resource, double x)
{
    engine_particle_effect e;
    memset(&e, 0, sizeof(e));
    e.struct_size = sizeof(e);
    e.resource = resource;
    e.position[0] = x;
    return e;
}

static engine_particle_state State(engine_handle world, uint64_t key)
{
    engine_particle_state s;
    memset(&s, 0, sizeof(s));
    s.struct_size = sizeof(s);
    CHECK_STATUS(g_api->particles_get_state(world, key, &s), ENGINE_OK);
    return s;
}

static void Refusals(engine_handle world)
{
    engine_particle_effect e = Effect(SPRAY_ID, 0);
    engine_particle_effect bad;
    engine_particle_state state;
    engine_particle_event events[2];
    engine_particle one[1];
    double position[3] = {0, 0, 0};
    float rotation[4] = {0, 0, 0, 1};
    uint64_t key = 0;
    uint64_t plain = 0;
    uint64_t hash = 0;
    uint32_t count = 0;

    memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    memset(events, 0, sizeof(events));
    events[0].struct_size = events[1].struct_size = sizeof(engine_particle_event);

    CHECK_STATUS(g_api->particles_load(world, NULL, &key), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_load(world, &e, NULL), ENGINE_ERROR_INVALID_ARGUMENT);
    bad = e;
    bad.struct_size = 8;
    CHECK_STATUS(g_api->particles_load(world, &bad, &key), ENGINE_ERROR_STRUCT_SIZE);
    bad = e;
    bad.resource = 0;
    CHECK_STATUS(g_api->particles_load(world, &bad, &key), ENGINE_ERROR_INVALID_ARGUMENT);
    bad = e;
    bad.resource = 12345;
    CHECK_STATUS(g_api->particles_load(world, &bad, &key), ENGINE_ERROR_NOT_FOUND);
    bad = e;
    bad.flags = 0x80u;
    CHECK_STATUS(g_api->particles_load(world, &bad, &key), ENGINE_ERROR_INVALID_ARGUMENT);
    bad = e;
    bad.position[1] = NAN;
    CHECK_STATUS(g_api->particles_load(world, &bad, &key), ENGINE_ERROR_INVALID_ARGUMENT);
    bad = e;
    bad.rotation[0] = 7;
    CHECK_STATUS(g_api->particles_load(world, &bad, &key), ENGINE_ERROR_INVALID_ARGUMENT);
    bad = e;
    bad.scale = -1;
    CHECK_STATUS(g_api->particles_load(world, &bad, &key), ENGINE_ERROR_INVALID_ARGUMENT);
    bad = e;
    bad.entity = 0x100000001ull;
    CHECK_STATUS(g_api->particles_load(world, &bad, &key), ENGINE_ERROR_STALE_HANDLE);
    CHECK(key == 0);

    /* An entity without an effect. */
    CHECK_STATUS(g_api->entity_create(world, &plain), ENGINE_OK);
    CHECK_STATUS(g_api->particles_play(world, plain), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->particles_stop(world, plain), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->particles_burst(world, plain, 1), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->particles_unload(world, plain), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->particles_get_state(world, plain, &state), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->particles_get_particles(world, plain, one, 1, &count), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->particles_set_parameter(world, plain, ENGINE_PARTICLE_SCALE, 1), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->particles_set_transform(world, plain, position, NULL), ENGINE_ERROR_NOT_FOUND);

    CHECK_STATUS(g_api->particles_burst(world, plain, 0), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_burst(world, plain, 100000), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_set_parameter(world, plain, 99, 1), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_set_parameter(world, plain, ENGINE_PARTICLE_LOD_RATE, 2),
                 ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_set_transform(world, plain, NULL, rotation), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_get_state(world, plain, NULL), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_get_particles(world, plain, NULL, 1, &count), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_get_particles(world, plain, one, 1, NULL), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_poll_events(world, NULL, 1, &count, NULL), ENGINE_ERROR_INVALID_ARGUMENT);
    events[0].struct_size = 2;
    CHECK_STATUS(g_api->particles_poll_events(world, events, 2, &count, NULL), ENGINE_ERROR_STRUCT_SIZE);
    CHECK_STATUS(g_api->particles_set_simulation(world, 9), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_state_hash(world, NULL), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->particles_state_hash(world, &hash), ENGINE_OK);
    CHECK(hash == 0);
    CHECK_STATUS(g_api->entity_destroy(world, plain), ENGINE_OK);
    CHECK_STATUS(g_api->particles_play(world, plain), ENGINE_ERROR_STALE_HANDLE);
}

/* The same frames as the C++ test's: two effects in a new world with no surface. */
static uint64_t HashWalk(engine_handle engine)
{
    engine_handle world;
    engine_particle_effect e = Effect(SPRAY_ID, 0);
    uint64_t key = 0;
    uint64_t hash = 0;
    memset(&world, 0, sizeof(world));
    CHECK_STATUS(g_api->world_create(engine, &world), ENGINE_OK);
    CHECK_STATUS(g_api->particles_load(world, &e, &key), ENGINE_OK);
    e = Effect(POPS_ID, 3);
    CHECK_STATUS(g_api->particles_load(world, &e, &key), ENGINE_OK);
    Frames(engine, 30);
    CHECK_STATUS(g_api->particles_state_hash(world, &hash), ENGINE_OK);
    CHECK_STATUS(g_api->world_destroy(world), ENGINE_OK);
    return hash;
}

static void Headless(engine_handle engine, engine_handle world)
{
    engine_particle_effect e = Effect(SPRAY_ID, 0);
    engine_particle_state state;
    engine_particle particles[512];
    engine_particle_event events[64];
    double position[3] = {10, 0, 0};
    uint64_t spray = 0;
    uint64_t pops = 0;
    uint32_t count = 0;
    uint32_t remaining = 0;
    uint32_t deaths = 0;
    uint32_t finished = 0;
    uint32_t i;
    uint32_t before;

    CHECK_STATUS(g_api->particles_load(world, &e, &spray), ENGINE_OK);
    e = Effect(POPS_ID, 3);
    e.flags = ENGINE_PARTICLE_ONCE;
    CHECK_STATUS(g_api->particles_load(world, &e, &pops), ENGINE_OK);
    Frames(engine, 30);
    state = State(world, spray);
    CHECK(state.status == ENGINE_PARTICLE_PLAYING && state.emitters == 1 && state.gpu_emitters == 0);
    CHECK(state.live >= 50 && state.live <= 70 && state.playing == 1 && state.age > 0.4f);

    CHECK_STATUS(g_api->particles_get_particles(world, spray, NULL, 0, &count), ENGINE_OK);
    CHECK(count == state.live);
    CHECK_STATUS(g_api->particles_get_particles(world, spray, particles, 8, &count), ENGINE_ERROR_TOO_LARGE);
    CHECK_STATUS(g_api->particles_get_particles(world, spray, particles, 512, &count), ENGINE_OK);
    CHECK(count >= 50 && particles[0].color[0] == 1.0f && particles[0].color[1] == 0.0f &&
          particles[0].lifetime == 1.0f && particles[0].size > 0.39f && fabsf(particles[0].position[0]) < 2.0f);

    /* The one-shot reported its deaths and its end, and its entity is gone. */
    for (i = 0; i < 64; ++i)
    {
        events[i].struct_size = sizeof(engine_particle_event);
    }
    do
    {
        CHECK_STATUS(g_api->particles_poll_events(world, events, 8, &count, &remaining), ENGINE_OK);
        for (i = 0; i < count; ++i)
        {
            CHECK(events[i].entity == pops && fabsf(events[i].position[0] - 3.0f) < 0.1f);
            deaths += events[i].kind == ENGINE_PARTICLE_EVENT_DEATH ? 1 : 0;
            finished += events[i].kind == ENGINE_PARTICLE_EVENT_FINISHED ? 1 : 0;
        }
    } while (remaining != 0);
    CHECK(deaths == 20 && finished == 1);
    memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    CHECK_STATUS(g_api->particles_get_state(world, pops, &state), ENGINE_ERROR_STALE_HANDLE);

    before = State(world, spray).live;
    CHECK_STATUS(g_api->particles_burst(world, spray, 40), ENGINE_OK);
    CHECK_STATUS(g_api->particles_stop(world, spray), ENGINE_OK);
    Frames(engine, 1);
    state = State(world, spray);
    CHECK(state.playing == 0 && state.live >= before + 30);
    Frames(engine, 90);
    CHECK(State(world, spray).live == 0);
    CHECK_STATUS(g_api->particles_play(world, spray), ENGINE_OK);
    CHECK_STATUS(g_api->particles_set_transform(world, spray, position, NULL), ENGINE_OK);
    CHECK_STATUS(g_api->particles_set_parameter(world, spray, ENGINE_PARTICLE_TIME_SCALE, 2), ENGINE_OK);
    Frames(engine, 40);
    CHECK_STATUS(g_api->particles_get_particles(world, spray, particles, 512, &count), ENGINE_OK);
    CHECK(count > 20 && fabsf(particles[count - 1].position[0] - 10.0f) < 2.0f);

    /* Loaded again on the same entity, paused: it says so at once and nothing spawns. */
    e = Effect(SPRAY_ID, 0);
    e.entity = spray;
    e.flags = ENGINE_PARTICLE_PAUSED;
    CHECK_STATUS(g_api->particles_load(world, &e, &spray), ENGINE_OK);
    CHECK(State(world, spray).playing == 0);
    Frames(engine, 10);
    CHECK(State(world, spray).playing == 0 && State(world, spray).live == 0);
    CHECK_STATUS(g_api->particles_play(world, spray), ENGINE_OK);
    Frames(engine, 10);
    CHECK(State(world, spray).live > 5);

    /* Taken off the entity: its particles live out, the entity stays. */
    CHECK_STATUS(g_api->particles_unload(world, spray), ENGINE_OK);
    Frames(engine, 90);
    memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    CHECK_STATUS(g_api->particles_get_state(world, spray, &state), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->entity_destroy(world, spray), ENGINE_OK);
}

static engine_surface_info OffscreenInfo(void)
{
    engine_surface_info info;
    memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    info.kind = ENGINE_SURFACE_OFFSCREEN;
    info.width = 160;
    info.height = 120;
    info.scale = 1.0f;
    info.flags = host_surface_api_flags();
    return info;
}

/* The pixels of the surface's next frame that are mostly red. */
static int RedPixels(engine_handle engine, engine_handle surface)
{
    engine_handle ticket;
    engine_pixels pixels;
    unsigned x;
    unsigned y;
    int count = 0;
    memset(&ticket, 0, sizeof(ticket));
    memset(&pixels, 0, sizeof(pixels));
    pixels.struct_size = sizeof(pixels);
    CHECK_STATUS(g_api->surface_read_pixels(surface, &ticket), ENGINE_OK);
    Frames(engine, 1);
    CHECK_STATUS(g_api->pixels_finish(ticket, &pixels), ENGINE_OK);
    CHECK_STATUS(g_api->pixels_destroy(ticket), ENGINE_OK);
    for (y = 0; y < pixels.height; ++y)
    {
        for (x = 0; x < pixels.width; ++x)
        {
            const unsigned char* p = (const unsigned char*)pixels.data.data + (size_t)y * pixels.stride + (size_t)x * 4;
            count += (p[0] > 100 && p[1] < 60 && p[2] < 60) ? 1 : 0;
        }
    }
    if (pixels.data.data != NULL)
    {
        engine_buffer_release(&pixels.data);
    }
    return count;
}

/* Particles are drawn by the Vulkan and Direct3D 12 backends; Metal draws none. */
#ifdef HOST_PARTICLES_NO_DRAW
#define DRAWN(engine, surface) (void)RedPixels(engine, surface)
#else
#define DRAWN(engine, surface) CHECK(RedPixels(engine, surface) > 50)
#endif

static void Surfaces(engine_handle engine)
{
    engine_handle world;
    engine_handle first;
    engine_handle second;
    engine_handle elsewhere;
    engine_surface_info info = OffscreenInfo();
    engine_particle_effect e = Effect(SPRAY_ID, 0);
    engine_particle_state state;
    engine_particle particles[4];
    uint64_t key = 0;
    uint32_t count = 0;
    uint32_t gpu = 0;

    memset(&world, 0, sizeof(world));
    memset(&first, 0, sizeof(first));
    memset(&second, 0, sizeof(second));
    memset(&elsewhere, 0, sizeof(elsewhere));
    /* The thread sanitizer reports inside graphics drivers: that run stays headless. */
    if (getenv("HOST_PARTICLES_SKIP") != NULL || g_api->surface_create(engine, &info, &first) != ENGINE_OK)
    {
        printf("host_particles: the surface part is skipped\n");
        return;
    }
    CHECK_STATUS(g_api->world_create(engine, &world), ENGINE_OK);
    CHECK_STATUS(g_api->surface_set_world(first, world), ENGINE_OK);
    CHECK_STATUS(g_api->particles_load(world, &e, &key), ENGINE_OK);
    Frames(engine, 40);
    state = State(world, key);
    gpu = state.gpu_emitters;
    printf("host_particles: %s\n", gpu != 0 ? "the surface simulates on its GPU" : "no GPU simulation here");
    CHECK(state.live >= 50);
    DRAWN(engine, first);
    CHECK_STATUS(g_api->particles_get_particles(world, key, particles, 4, &count),
                 gpu != 0 ? ENGINE_ERROR_UNSUPPORTED : ENGINE_ERROR_TOO_LARGE);

    /* The one surface's camera culls: beyond the effect's distance it sleeps, and wakes again. */
    CHECK_STATUS(g_api->particles_set_parameter(world, key, ENGINE_PARTICLE_CULL_DISTANCE, 1), ENGINE_OK);
    Frames(engine, 3);
    CHECK(State(world, key).status == ENGINE_PARTICLE_SLEEPING);
    /* Out of sight it still is what it is: its emitters are counted and its particles answered for. */
    CHECK(State(world, key).emitters > 0);
    CHECK_STATUS(g_api->particles_get_particles(world, key, particles, 4, &count),
                 gpu != 0 ? ENGINE_ERROR_UNSUPPORTED : ENGINE_ERROR_TOO_LARGE);
    CHECK_STATUS(g_api->particles_set_parameter(world, key, ENGINE_PARTICLE_CULL_DISTANCE, 200),
                 ENGINE_OK); /* the default */
    Frames(engine, 3);
    CHECK(State(world, key).status == ENGINE_PARTICLE_PLAYING);

    /* The surface turns to another world: this one is culled by no camera any more. */
    CHECK_STATUS(g_api->particles_set_parameter(world, key, ENGINE_PARTICLE_CULL_DISTANCE, 1), ENGINE_OK);
    Frames(engine, 3);
    CHECK_STATUS(g_api->world_create(engine, &elsewhere), ENGINE_OK);
    CHECK_STATUS(g_api->surface_set_world(first, elsewhere), ENGINE_OK);
    Frames(engine, 3);
    CHECK(State(world, key).status == ENGINE_PARTICLE_PLAYING);
    CHECK_STATUS(g_api->surface_set_world(first, world), ENGINE_OK);
    CHECK_STATUS(g_api->world_destroy(elsewhere), ENGINE_OK);
    CHECK_STATUS(g_api->particles_set_parameter(world, key, ENGINE_PARTICLE_CULL_DISTANCE, 200), ENGINE_OK);
    Frames(engine, 3);

    /* The host asks for the CPU and back. */
    CHECK_STATUS(g_api->particles_set_simulation(world, ENGINE_PARTICLES_CPU), ENGINE_OK);
    Frames(engine, 2);
    state = State(world, key);
    CHECK(state.gpu_emitters == 0 && state.live >= 50);
    DRAWN(engine, first);
    CHECK_STATUS(g_api->particles_set_simulation(world, ENGINE_PARTICLES_AUTO), ENGINE_OK);
    Frames(engine, 2);
    CHECK(State(world, key).gpu_emitters == gpu);

    /* A second surface on the world: the CPU, which both can draw; alone again: back. */
    CHECK_STATUS(g_api->surface_create(engine, &info, &second), ENGINE_OK);
    CHECK_STATUS(g_api->surface_set_world(second, world), ENGINE_OK);
    Frames(engine, 3);
    CHECK(State(world, key).gpu_emitters == 0);
    DRAWN(engine, first);
    DRAWN(engine, second);
    CHECK_STATUS(g_api->surface_destroy(second), ENGINE_OK);
    Frames(engine, 3);
    CHECK(State(world, key).gpu_emitters == gpu);

    /* A rebind remakes the device's objects: the effect keeps its particles. */
    info.width = 200;
    CHECK_STATUS(g_api->surface_rebind(first, &info), ENGINE_OK);
    Frames(engine, 3);
    state = State(world, key);
    CHECK(state.gpu_emitters == gpu && state.live >= 50);
    DRAWN(engine, first);

    /* The surface goes: the effect carries on on the CPU. */
    CHECK_STATUS(g_api->surface_destroy(first), ENGINE_OK);
    Frames(engine, 3);
    state = State(world, key);
    CHECK(state.gpu_emitters == 0 && state.live >= 50);

    /* The world goes while a surface simulates it. */
    CHECK_STATUS(g_api->surface_create(engine, &info, &first), ENGINE_OK);
    CHECK_STATUS(g_api->surface_set_world(first, world), ENGINE_OK);
    Frames(engine, 3);
    CHECK_STATUS(g_api->world_destroy(world), ENGINE_OK);
    Frames(engine, 2);
    CHECK_STATUS(g_api->surface_destroy(first), ENGINE_OK);
}

int main(void)
{
    engine_create_info create;
    engine_handle engine;
    engine_handle world;
    uint64_t hash = 0;

    if (engine_get_api(ENGINE_ABI_VERSION_MAJOR, ENGINE_ABI_VERSION_MINOR, sizeof(engine_api), &g_api) != ENGINE_OK)
    {
        printf("host_particles: no function table\n");
        return 2;
    }
    memset(&create, 0, sizeof(create));
    create.struct_size = sizeof(create);
    create.flags = ENGINE_CREATE_LOG_SUPPRESS_CONSOLE;
    {
        /* The `particles.*` settings are the engine's: a host gives them like any other. */
        static engine_setting_entry settings[2];
        static const engine_setting_entry plain = PLAIN_PICTURES_ENTRY;
        settings[1] = plain;
        settings[0].key.data = "particles.quality";
        settings[0].key.length = 17;
        settings[0].value.data = "high";
        settings[0].value.length = 4;
        create.settings = settings;
        create.setting_count = 2;
    }
    memset(&engine, 0, sizeof(engine));
    memset(&world, 0, sizeof(world));
    CHECK_STATUS(g_api->create(&create, &engine), ENGINE_OK);
    AddBlob(engine, SPRAY_ID, FIXTURES "/spray.particles.blob");
    AddBlob(engine, POPS_ID, FIXTURES "/pops.particles.blob");
    CHECK_STATUS(g_api->world_create(engine, &world), ENGINE_OK);
    Refusals(world);
    hash = HashWalk(engine);
    printf("host_particles: hash=%016llx\n", (unsigned long long)hash);
    CHECK(hash == EXPECTED_HASH);
    CHECK(HashWalk(engine) == hash);
    Headless(engine, world);
    Surfaces(engine);
    CHECK_STATUS(g_api->world_destroy(world), ENGINE_OK);
    CHECK_STATUS(g_api->particles_state_hash(world, &hash), ENGINE_ERROR_STALE_HANDLE);
    CHECK_STATUS(g_api->particles_set_simulation(world, ENGINE_PARTICLES_AUTO), ENGINE_ERROR_STALE_HANDLE);
    CHECK_STATUS(g_api->destroy(engine), ENGINE_OK);
    if (g_failures == 0)
    {
        printf("host_particles: ok\n");
        return 0;
    }
    printf("host_particles: %d failure(s)\n", g_failures);
    return 1;
}
