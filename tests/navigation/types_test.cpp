// The vocabulary of navigation (Phase 30 Day 542): statuses, references, agent types, areas and filters.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "string_view.h"
#include "navigation/navigation.h"

using namespace vse;
using namespace vse::nav;

TEST_CASE("Status: every value has a name and only Ok succeeds", "[nav][types]")
{
    const Status all[] = {Status::Ok,     Status::InvalidParam, Status::OutOfNodes,  Status::PartialPath,
                          Status::Stale,  Status::Corrupt,      Status::Unsupported, Status::NotFound,
                          Status::Budget, Status::InProgress};
    for (const Status s : all)
    {
        CHECK(StringView(StatusName(s)).Length() > 0);
        CHECK(StringView(StatusName(s)) != StringView("Unknown"));
        CHECK(Succeeded(s) == (s == Status::Ok));
    }
    CHECK(StringView(StatusName(Status::Stale)) == StringView("Stale"));
    CHECK(StringView(StatusName(static_cast<Status>(200))) == StringView("Unknown"));
    CHECK(static_cast<u32>(Status::Budget) == 8);  // the numbers are stored and sent: never renumbered
}

TEST_CASE("PolyRef: the fields round trip, the null reference is invalid, out of range is refused", "[nav][types]")
{
    PolyRef ref;
    CHECK(!ref.IsValid());
    CHECK(PolyRef::Make(1, 0, 0, &ref) == Status::Ok);
    CHECK(ref.IsValid());
    CHECK(ref.Salt() == 1);
    CHECK(ref.Tile() == 0);
    CHECK(ref.Poly() == 0);
    CHECK(PolyRef::Make(kMaxSalt, kMaxTiles - 1, kMaxPolysPerTile - 1, &ref) == Status::Ok);
    CHECK(ref.Salt() == kMaxSalt);
    CHECK(ref.Tile() == kMaxTiles - 1);
    CHECK(ref.Poly() == kMaxPolysPerTile - 1);
    for (u32 salt : {1u, 2u, 255u, 4096u, 65535u})
    {
        for (u32 tile : {0u, 1u, 77u, 100000u, kMaxTiles - 1})
        {
            for (u32 poly : {0u, 5u, 65536u, kMaxPolysPerTile - 1})
            {
                REQUIRE(PolyRef::Make(salt, tile, poly, &ref) == Status::Ok);
                CHECK(ref.Salt() == salt);
                CHECK(ref.Tile() == tile);
                CHECK(ref.Poly() == poly);
            }
        }
    }
    // A failure leaves the null reference, never a half-made one.
    CHECK(PolyRef::Make(0, 1, 1, &ref) == Status::InvalidParam);
    CHECK(!ref.IsValid());
    CHECK(PolyRef::Make(kMaxSalt + 1, 1, 1, &ref) == Status::InvalidParam);
    CHECK(PolyRef::Make(1, kMaxTiles, 1, &ref) == Status::InvalidParam);
    CHECK(PolyRef::Make(1, 1, kMaxPolysPerTile, &ref) == Status::InvalidParam);
    CHECK(!ref.IsValid());
}

TEST_CASE("PolyRef: a replaced tile's salt makes the old reference different, and the tile reference follows",
          "[nav][types]")
{
    PolyRef before;
    PolyRef after;
    REQUIRE(PolyRef::Make(3, 9, 4, &before) == Status::Ok);
    REQUIRE(PolyRef::Make(4, 9, 4, &after) == Status::Ok);
    CHECK(before != after);
    CHECK(before < after);
    CHECK(before == before);
    const TileRef tile = before.ToTileRef();
    CHECK(tile.Salt() == 3);
    CHECK(tile.Tile() == 9);
    TileRef direct;
    REQUIRE(TileRef::Make(3, 9, &direct) == Status::Ok);
    CHECK(tile == direct);
    CHECK(!PolyRef().ToTileRef().IsValid());
    TileRef bad;
    CHECK(TileRef::Make(0, 0, &bad) == Status::InvalidParam);
    CHECK(TileRef::Make(1, kMaxTiles, &bad) == Status::InvalidParam);
}

TEST_CASE("NodeRef: the run and the node round trip, run 0 is null", "[nav][types]")
{
    const NodeRef ref = NodeRef::Make(7, 12345);
    CHECK(ref.IsValid());
    CHECK(ref.Run() == 7);
    CHECK(ref.Node() == 12345);
    const NodeRef max = NodeRef::Make(0xFFFFFFFFu, 0xFFFFFFFFu);
    CHECK(max.Run() == 0xFFFFFFFFu);
    CHECK(max.Node() == 0xFFFFFFFFu);
    CHECK(!NodeRef::Make(0, 5).IsValid());
    CHECK(NodeRef::Make(1, 2) != NodeRef::Make(2, 2));
}

TEST_CASE("AgentType: the defaults are valid and each bad number is refused", "[nav][types]")
{
    AgentType agent;
    CHECK(Validate(agent) == Status::Ok);
    const f32 nan = Limits<f32>::QuietNaN();
    const f32 inf = Limits<f32>::Infinity();
    struct Case
    {
        f32 AgentType::* field;
        f32 value;
    };
    const Case bad[] = {
        {&AgentType::radius, 0.0f},
        {&AgentType::radius, -1.0f},
        {&AgentType::radius, 101.0f},
        {&AgentType::radius, nan},
        {&AgentType::height, 0.0f},
        {&AgentType::height, 2000.0f},
        {&AgentType::height, inf},
        {&AgentType::max_climb, -0.1f},
        {&AgentType::max_climb, 2.5f},
        {&AgentType::max_climb, nan},
        {&AgentType::max_slope_degrees, -1.0f},
        {&AgentType::max_slope_degrees, 90.0f},
        {&AgentType::max_slope_degrees, nan},
        {&AgentType::max_drop, -1.0f},
        {&AgentType::max_drop, 1001.0f},
    };
    for (const Case& c : bad)
    {
        AgentType a;
        a.*c.field = c.value;
        CHECK(Validate(a) == Status::InvalidParam);
    }
    AgentType edge;
    edge.radius = kMinAgentRadius;
    edge.height = kMinAgentHeight;
    edge.max_climb = kMinAgentHeight;
    edge.max_slope_degrees = 0.0f;
    edge.max_drop = 0.0f;
    CHECK(Validate(edge) == Status::Ok);
}

TEST_CASE("AgentType: the walkable cosine follows the slope and is zero for a bad one", "[nav][types]")
{
    AgentType agent;
    agent.max_slope_degrees = 0.0f;
    CHECK(WalkableCosine(agent) == 1.0f);
    agent.max_slope_degrees = 60.0f;
    CHECK(Abs(WalkableCosine(agent) - 0.5f) < 1.0e-6f);
    agent.max_slope_degrees = 45.0f;
    CHECK(Abs(WalkableCosine(agent) - 0.70710678f) < 1.0e-6f);
    agent.max_slope_degrees = 90.0f;
    CHECK(WalkableCosine(agent) == 0.0f);
    agent.max_slope_degrees = Limits<f32>::QuietNaN();
    CHECK(WalkableCosine(agent) == 0.0f);
}

TEST_CASE("Filter: the defaults, the cost table and the flag masks", "[nav][types]")
{
    Filter filter;
    CHECK(filter.Validate() == Status::Ok);
    for (u32 i = 0; i < kMaxAreas; ++i)
    {
        CHECK(filter.AreaCost(static_cast<AreaId>(i)) == 1.0f);
    }
    CHECK(filter.AreaCost(200) == 1.0f);  // out of range reads as the default
    CHECK(filter.SetAreaCost(kAreaWater, 5.0f) == Status::Ok);
    CHECK(filter.SetAreaCost(kAreaRoad, 0.25f) == Status::Ok);
    CHECK(filter.AreaCost(kAreaWater) == 5.0f);
    CHECK(filter.MinAreaCost() == 0.25f);
    // A refused cost changes nothing.
    CHECK(filter.SetAreaCost(kAreaWater, 0.0f) == Status::InvalidParam);
    CHECK(filter.SetAreaCost(kAreaWater, -2.0f) == Status::InvalidParam);
    CHECK(filter.SetAreaCost(kAreaWater, Limits<f32>::QuietNaN()) == Status::InvalidParam);
    CHECK(filter.SetAreaCost(kAreaWater, Limits<f32>::Infinity()) == Status::InvalidParam);
    CHECK(filter.SetAreaCost(64, 1.0f) == Status::InvalidParam);
    CHECK(filter.AreaCost(kAreaWater) == 5.0f);
    // The default includes every flag but the disabled bit.
    CHECK(filter.Passes(kFlagWalk));
    CHECK(filter.Passes(kFlagWalk | kFlagDoor));
    CHECK(!filter.Passes(kFlagDisabled));
    CHECK(!filter.Passes(0));
    filter.exclude_flags = kFlagDoor;
    CHECK(filter.Passes(kFlagWalk));
    CHECK(!filter.Passes(kFlagWalk | kFlagDoor));
    filter.include_flags = kFlagSwim;
    CHECK(!filter.Passes(kFlagWalk));
    CHECK(filter.Passes(kFlagSwim | kFlagWalk));
}

TEST_CASE("Filter: a bad agent type or a damaged cost is found by Validate", "[nav][types]")
{
    Filter filter;
    filter.agent_type = kMaxAgentTypes;
    CHECK(filter.Validate() == Status::InvalidParam);
    filter.agent_type = kMaxAgentTypes - 1;
    CHECK(filter.Validate() == Status::Ok);
    filter.area_cost[10] = Limits<f32>::QuietNaN();
    CHECK(filter.Validate() == Status::InvalidParam);
    filter.area_cost[10] = 0.0f;
    CHECK(filter.Validate() == Status::InvalidParam);
}
