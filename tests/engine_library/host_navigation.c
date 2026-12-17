/* Navigation through the C API: a C program loads a navigation blob (the minted arena of fixtures/arena.nav), asks
   for a path, a nearest point and a ray, makes twelve agents, walks them across the arena through the gap in its wall,
   polls their events, reads their state and a hash of it, and checks every refusal the API documents. The hash is the
   one the C++ test (nav_api_test.cpp) gets from the same walk, written there too. Plain C. */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine/engine_c.h"

#define AGENTS 12u
#define FRAMES 2400
/* The hash of the walk below: the same constant is in tests/engine_library/nav_api_test.cpp. */
#define EXPECTED_HASH 0xba7d464d56375b58ull

static int g_failures = 0;
static const engine_api* g_api = NULL;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            printf("host_navigation: line %d: CHECK failed: %s\n", __LINE__, #condition);                              \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

#define CHECK_STATUS(call, expected)                                                                                   \
    do                                                                                                                 \
    {                                                                                                                  \
        const engine_status got_ = (call);                                                                             \
        if (got_ != (expected))                                                                                        \
        {                                                                                                              \
            printf("host_navigation: line %d: %s returned %d, expected %d\n", __LINE__, #call, (int)got_,              \
                   (int)(expected));                                                                                   \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

static unsigned char* ReadFixture(size_t* size)
{
    FILE* f = fopen(NAV_FIXTURE, "rb");
    unsigned char* data;
    long length;
    if (f == NULL)
    {
        printf("host_navigation: cannot open %s\n", NAV_FIXTURE);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    length = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = (unsigned char*)malloc((size_t)length);
    if (data == NULL || fread(data, 1, (size_t)length, f) != (size_t)length)
    {
        fclose(f);
        free(data);
        return NULL;
    }
    fclose(f);
    *size = (size_t)length;
    return data;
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

static void SetTransform(engine_handle world, uint64_t key, double x, double y, double z)
{
    engine_transform t;
    memset(&t, 0, sizeof(t));
    t.struct_size = sizeof(t);
    t.position[0] = x;
    t.position[1] = y;
    t.position[2] = z;
    t.rotation[3] = 1.0f;
    t.scale[0] = t.scale[1] = t.scale[2] = 1.0f;
    CHECK_STATUS(g_api->component_set(world, key, ENGINE_COMPONENT_TRANSFORM, &t), ENGINE_OK);
}

static engine_nav_query Query(float sx, float sy, float sz, float ex, float ey, float ez)
{
    engine_nav_query q;
    memset(&q, 0, sizeof(q));
    q.struct_size = sizeof(q);
    q.start[0] = sx;
    q.start[1] = sy;
    q.start[2] = sz;
    q.end[0] = ex;
    q.end[1] = ey;
    q.end[2] = ez;
    return q;
}

static void Refusals(engine_handle world, const unsigned char* blob, size_t size)
{
    engine_nav_query q = Query(2, 1, 2, 38, 1, 38);
    engine_nav_query bad = q;
    engine_nav_agent agent;
    engine_nav_agent_state state;
    engine_nav_event events[2];
    float points[6];
    float point[3] = {1, 1, 1};
    float half[3] = {2, 4, 2};
    float fraction = 0;
    uint32_t count = 0;
    uint32_t remaining = 0;
    uint64_t hash = 0;
    uint64_t entity = 0;
    int partial = 0;
    int found = 0;
    int hit = 0;

    memset(&agent, 0, sizeof(agent));
    agent.struct_size = sizeof(agent);
    memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    memset(events, 0, sizeof(events));
    events[0].struct_size = events[1].struct_size = sizeof(engine_nav_event);

    /* No mesh yet. */
    CHECK_STATUS(g_api->nav_find_path(world, &q, points, 2, &count, &partial), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->nav_nearest_point(world, &q, half, point, &found), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->nav_raycast(world, &q, point, &fraction, &hit), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->nav_state_hash(world, &hash), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->nav_unload(world), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->nav_poll_events(world, events, 2, &count, &remaining), ENGINE_OK);
    CHECK(count == 0);

    /* The blob. */
    CHECK_STATUS(g_api->nav_load(world, NULL, size), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->nav_load(world, blob, 0), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->nav_load(world, blob, (size_t)1 << 30), ENGINE_ERROR_TOO_LARGE);
    CHECK_STATUS(g_api->nav_load(world, blob, 16), ENGINE_ERROR_CORRUPT);
    CHECK_STATUS(g_api->nav_load(world, blob, size - 1), ENGINE_ERROR_CORRUPT);
    CHECK_STATUS(g_api->nav_load(world, blob, size), ENGINE_OK);

    /* Queries. */
    CHECK_STATUS(g_api->nav_find_path(world, NULL, points, 2, &count, &partial), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->nav_find_path(world, &q, points, 2, NULL, &partial), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->nav_find_path(world, &q, NULL, 2, &count, &partial), ENGINE_ERROR_INVALID_ARGUMENT);
    bad.struct_size = 8;
    CHECK_STATUS(g_api->nav_find_path(world, &bad, points, 2, &count, &partial), ENGINE_ERROR_STRUCT_SIZE);
    bad = q;
    bad.agent_type = 9;
    CHECK_STATUS(g_api->nav_find_path(world, &bad, points, 2, &count, &partial), ENGINE_ERROR_INVALID_ARGUMENT);
    bad = q;
    bad.start[0] = NAN;
    CHECK_STATUS(g_api->nav_find_path(world, &bad, points, 2, &count, &partial), ENGINE_ERROR_INVALID_ARGUMENT);
    bad = q;
    bad.end[1] = 1.0e9f;
    CHECK_STATUS(g_api->nav_find_path(world, &bad, points, 2, &count, &partial), ENGINE_ERROR_INVALID_ARGUMENT);
    bad = q;
    bad.start[0] = 500;
    CHECK_STATUS(g_api->nav_find_path(world, &bad, points, 2, &count, &partial), ENGINE_ERROR_NOT_FOUND);
    /* A path around the wall has more corners than two: the first two are written and the call says so. */
    CHECK_STATUS(g_api->nav_find_path(world, &q, points, 2, &count, &partial), ENGINE_ERROR_TOO_LARGE);
    CHECK(count > 2 && partial == 0);
    CHECK_STATUS(g_api->nav_find_path(world, &q, NULL, 0, &count, NULL), ENGINE_OK);
    CHECK(count > 2);
    half[1] = -1;
    CHECK_STATUS(g_api->nav_nearest_point(world, &q, half, point, &found), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->nav_nearest_point(world, &q, NULL, point, &found), ENGINE_ERROR_INVALID_ARGUMENT);

    /* Agents. */
    CHECK_STATUS(g_api->entity_create(world, &entity), ENGINE_OK);
    CHECK_STATUS(g_api->nav_add_agent(world, entity, NULL), ENGINE_ERROR_INVALID_ARGUMENT);
    agent.struct_size = 4;
    CHECK_STATUS(g_api->nav_add_agent(world, entity, &agent), ENGINE_ERROR_STRUCT_SIZE);
    agent.struct_size = sizeof(agent);
    agent.radius = -1.0f;
    CHECK_STATUS(g_api->nav_add_agent(world, entity, &agent), ENGINE_ERROR_INVALID_ARGUMENT);
    agent.radius = 0.0f;
    agent.include_flags = 0x10000u;
    CHECK_STATUS(g_api->nav_add_agent(world, entity, &agent), ENGINE_ERROR_INVALID_ARGUMENT);
    agent.include_flags = 0;
    CHECK_STATUS(g_api->nav_add_agent(world, 0, &agent), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->nav_get_agent(world, entity, &state), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->nav_set_goal(world, entity, point), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->nav_clear_goal(world, entity), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->nav_remove_agent(world, entity), ENGINE_ERROR_NOT_FOUND);
    /* An entity with no transform, or an agent type the mesh lacks, is not an agent. */
    CHECK_STATUS(g_api->nav_add_agent(world, entity, &agent), ENGINE_ERROR_INVALID_ARGUMENT);
    SetTransform(world, entity, 2, 1, 2);
    agent.agent_type = 3;
    CHECK_STATUS(g_api->nav_add_agent(world, entity, &agent), ENGINE_ERROR_INVALID_ARGUMENT);
    agent.agent_type = 0;
    CHECK_STATUS(g_api->nav_add_agent(world, entity, &agent), ENGINE_OK);
    CHECK_STATUS(g_api->nav_set_goal(world, entity, NULL), ENGINE_ERROR_INVALID_ARGUMENT);
    point[0] = INFINITY;
    point[1] = point[2] = 1.0f;
    CHECK_STATUS(g_api->nav_set_goal(world, entity, point), ENGINE_ERROR_INVALID_ARGUMENT);
    point[0] = 1.0f;
    CHECK_STATUS(g_api->nav_get_agent(world, entity, NULL), ENGINE_ERROR_INVALID_ARGUMENT);
    state.struct_size = 4;
    CHECK_STATUS(g_api->nav_get_agent(world, entity, &state), ENGINE_ERROR_STRUCT_SIZE);
    CHECK_STATUS(g_api->nav_poll_events(world, NULL, 2, &count, &remaining), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->nav_poll_events(world, events, 2, NULL, &remaining), ENGINE_ERROR_INVALID_ARGUMENT);
    events[0].struct_size = 2;
    CHECK_STATUS(g_api->nav_poll_events(world, events, 2, &count, &remaining), ENGINE_ERROR_STRUCT_SIZE);
    CHECK_STATUS(g_api->nav_state_hash(world, NULL), ENGINE_ERROR_INVALID_ARGUMENT);
    CHECK_STATUS(g_api->nav_remove_agent(world, entity), ENGINE_OK);

    /* A destroyed entity is stale. */
    state.struct_size = sizeof(state);
    CHECK_STATUS(g_api->entity_destroy(world, entity), ENGINE_OK);
    CHECK_STATUS(g_api->nav_set_goal(world, entity, point), ENGINE_ERROR_STALE_HANDLE);
    CHECK_STATUS(g_api->nav_get_agent(world, entity, &state), ENGINE_ERROR_STALE_HANDLE);
}

static void Queries(engine_handle world)
{
    engine_nav_query q = Query(2, 1, 2, 38, 1, 38);
    float points[64 * 3];
    float point[3];
    float half[3] = {2, 4, 2};
    float fraction = 0;
    uint32_t count = 0;
    uint32_t i;
    int partial = 1;
    int found = 0;
    int hit = 0;

    CHECK_STATUS(g_api->nav_find_path(world, &q, points, 64, &count, &partial), ENGINE_OK);
    CHECK(count >= 3 && count <= 64 && partial == 0);
    CHECK(fabsf(points[0] - 2.0f) < 0.5f && fabsf(points[(count - 1) * 3 + 0] - 38.0f) < 0.5f);
    /* The route goes through the gap at the wall's far end (z above 30), not through the wall. */
    found = 0;
    for (i = 0; i < count; ++i)
    {
        if (points[i * 3 + 0] > 17.0f && points[i * 3 + 0] < 23.0f && points[i * 3 + 2] > 29.0f)
        {
            found = 1;
        }
    }
    CHECK(found == 1);
    q = Query(10, 1, 10, 10.2f, 1, 10.2f);
    CHECK_STATUS(g_api->nav_nearest_point(world, &q, half, point, &found), ENGINE_OK);
    CHECK(found == 1 && fabsf(point[0] - 10.0f) < 0.5f);
    q = Query(10, 1, 10, 30, 1, 10);
    CHECK_STATUS(g_api->nav_raycast(world, &q, point, &fraction, &hit), ENGINE_OK);
    CHECK(hit == 1 && fraction > 0.3f && fraction < 0.5f); /* the wall stops it near x = 17.75 */
    q = Query(2, 1, 2, 12, 1, 2);
    CHECK_STATUS(g_api->nav_raycast(world, &q, point, &fraction, &hit), ENGINE_OK);
    CHECK(hit == 0 && fraction == 1.0f);
}

static void Walk(engine_handle engine, engine_handle world)
{
    uint64_t keys[AGENTS];
    engine_nav_agent agent;
    engine_nav_agent_state state;
    engine_nav_event events[64];
    uint32_t i;
    uint32_t count = 0;
    uint32_t remaining = 0;
    uint32_t arrived = 0;
    uint32_t polls = 0;
    uint64_t hash = 0;

    memset(&agent, 0, sizeof(agent));
    agent.struct_size = sizeof(agent);
    agent.radius = 0.25f;
    agent.settle_radius = 1.0f;
    memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    memset(events, 0, sizeof(events));
    for (i = 0; i < 64; ++i)
    {
        events[i].struct_size = sizeof(engine_nav_event);
    }
    for (i = 0; i < AGENTS; ++i)
    {
        float goal[3];
        CHECK_STATUS(g_api->entity_create(world, &keys[i]), ENGINE_OK);
        SetTransform(world, keys[i], 2.0 + 0.8 * (double)i, 1.0, 2.0);
        CHECK_STATUS(g_api->nav_add_agent(world, keys[i], &agent), ENGINE_OK);
        goal[0] = 28.0f + 0.8f * (float)i;
        goal[1] = 1.0f;
        goal[2] = 36.0f;
        CHECK_STATUS(g_api->nav_set_goal(world, keys[i], goal), ENGINE_OK);
    }
    for (i = 0; i < FRAMES / 60; ++i)
    {
        Frames(engine, 60);
        do
        {
            CHECK_STATUS(g_api->nav_poll_events(world, events, 64, &count, &remaining), ENGINE_OK);
            for (polls = 0; polls < count; ++polls)
            {
                if (events[polls].kind == ENGINE_NAV_EVENT_ARRIVED)
                {
                    ++arrived;
                }
            }
        } while (remaining != 0);
    }
    for (i = 0; i < AGENTS; ++i)
    {
        CHECK_STATUS(g_api->nav_get_agent(world, keys[i], &state), ENGINE_OK);
        CHECK(state.has_goal == 1);
        CHECK(state.state == ENGINE_NAV_ARRIVED);
        CHECK(fabs(state.position[0] - (28.0 + 0.8 * (double)i)) < 2.0 && fabs(state.position[2] - 36.0) < 2.0);
    }
    CHECK(arrived == AGENTS);
    CHECK_STATUS(g_api->nav_state_hash(world, &hash), ENGINE_OK);
    printf("host_navigation: hash=%016llx\n", (unsigned long long)hash);
    CHECK(hash == EXPECTED_HASH);
    /* A cleared goal stops the agent; a removed agent leaves nothing behind. */
    CHECK_STATUS(g_api->nav_clear_goal(world, keys[0]), ENGINE_OK);
    CHECK_STATUS(g_api->nav_get_agent(world, keys[0], &state), ENGINE_OK);
    CHECK(state.has_goal == 0);
    CHECK_STATUS(g_api->nav_remove_agent(world, keys[1]), ENGINE_OK);
    CHECK_STATUS(g_api->nav_get_agent(world, keys[1], &state), ENGINE_ERROR_NOT_FOUND);
    CHECK_STATUS(g_api->nav_unload(world), ENGINE_OK);
    CHECK_STATUS(g_api->nav_state_hash(world, &hash), ENGINE_ERROR_NOT_FOUND);
    Frames(engine, 2); /* a world with no mesh runs its frames as before */
}

int main(void)
{
    engine_create_info create;
    engine_handle engine;
    engine_handle world;
    unsigned char* blob;
    size_t size = 0;
    uint64_t hash = 0;

    if (engine_get_api(ENGINE_ABI_VERSION_MAJOR, ENGINE_ABI_VERSION_MINOR, sizeof(engine_api), &g_api) != ENGINE_OK)
    {
        printf("host_navigation: no function table\n");
        return 2;
    }
    blob = ReadFixture(&size);
    if (blob == NULL)
    {
        return 2;
    }
    memset(&create, 0, sizeof(create));
    create.struct_size = sizeof(create);
    create.flags = ENGINE_CREATE_LOG_SUPPRESS_CONSOLE;
    memset(&engine, 0, sizeof(engine));
    memset(&world, 0, sizeof(world));
    CHECK_STATUS(g_api->create(&create, &engine), ENGINE_OK);
    CHECK_STATUS(g_api->world_create(engine, &world), ENGINE_OK);
    Refusals(world, blob, size);
    Queries(world);
    Walk(engine, world);
    CHECK_STATUS(g_api->nav_load(world, blob, size), ENGINE_OK);
    CHECK_STATUS(g_api->world_destroy(world), ENGINE_OK);
    /* Nothing of a destroyed world answers. */
    CHECK_STATUS(g_api->nav_state_hash(world, &hash), ENGINE_ERROR_STALE_HANDLE);
    CHECK_STATUS(g_api->nav_load(world, blob, size), ENGINE_ERROR_STALE_HANDLE);
    CHECK_STATUS(g_api->nav_unload(world), ENGINE_ERROR_STALE_HANDLE);
    CHECK_STATUS(g_api->destroy(engine), ENGINE_OK);
    free(blob);
    if (g_failures == 0)
    {
        printf("host_navigation: ok\n");
        return 0;
    }
    printf("host_navigation: %d failure(s)\n", g_failures);
    return 1;
}
