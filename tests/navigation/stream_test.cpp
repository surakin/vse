// Tile streaming and long searches: a blob opened by range, tiles loaded and evicted by need within a memory budget,
// a search that names the tile it needs, and a coarse graph that guides long routes.
#include <catch2/catch_test_macros.hpp>

#include "asset/backend.h"
#include "asset/content_hash.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "lang/scalar.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_coarse.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "navigation/nav_stream.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

// A resource over bytes that counts what is read from it.
class StReader : public asset::ResourceReader
{
public:
    StReader(const Vector<byte>* bytes, u64* read, u32* calls) : bytes_(bytes), read_(read), calls_(calls) {}

    u64 Size() const override { return bytes_->Size(); }
    asset::Status ReadAt(u64 offset, void* buffer, usize length) override
    {
        if (offset + length > bytes_->Size())
        {
            return asset::Status::Make(asset::ErrorCode::Invalid, "a read outside the resource");
        }
        MemCopy(buffer, bytes_->Data() + offset, length);
        *read_ += length;
        ++*calls_;
        return asset::Status::Success();
    }

private:
    const Vector<byte>* bytes_;
    u64* read_;
    u32* calls_;
};

// A flat world of `tiles` by `tiles` tiles of 4 m, baked tile by tile into a blob.
struct StWorld
{
    TileGrid grid;
    Vector<byte> bytes;
    AgentType agent;
    u64 read = 0;
    u32 calls = 0;

    explicit StWorld(u32 tiles, bool with_link = false)
    {
        agent.radius = 0.25f;
        agent.height = 1.0f;
        agent.max_climb = 0.4f;
        TileGridDesc d;
        d.cell_size = 0.5f;
        d.cell_height = 0.1f;
        d.tile_cells = 8;
        d.border_cells = 4;
        const f32 side = static_cast<f32>(tiles) * 4.0f;
        REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(side, 6, side)), d, &grid) == Status::Ok);
        TriangleSet set;
        REQUIRE(set.Add(Vec3(-1, 1, -1), Vec3(-1, 1, side + 1), Vec3(side + 1, 1, side + 1), kAreaGround, 0, 0) ==
                Status::Ok);
        REQUIRE(set.Add(Vec3(-1, 1, -1), Vec3(side + 1, 1, side + 1), Vec3(side + 1, 1, -1), kAreaGround, 0, 1) ==
                Status::Ok);
        TileBins bins;
        REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
        Vector<BakedTile> baked;
        for (u32 i = 0; i < grid.TileCount(); ++i)
        {
            BakedTile t;
            t.agent = 0;
            REQUIRE(BakeTileMesh(grid, grid.CoordOf(i), set, bins.Triangles(i), agent, Span<const AreaVolume>(),
                                 BakeOptions(), &t.mesh) == Status::Ok);
            baked.Push(Move(t));
        }
        NavAgentEntry entry;
        entry.name[0] = 'a';
        entry.agent = agent;
        asset::TypeRegistry types;
        Vector<BlobLink> links;
        if (with_link)
        {
            BlobLink l;
            l.agent = 0;
            l.link.start = Vec3(6, 1, 6);
            l.link.end = Vec3(14, 1, 6);
            l.link.radius = 0.5f;
            l.link.area = kAreaGround;
            l.link.two_way = true;
            l.link.user_id = 9;
            links.Push(l);
        }
        REQUIRE(WriteBlob(types, asset::ResourceId::FromValue(0x77), grid, Span<const NavAgentEntry>(&entry, 1),
                          Span<const BakedTile>(baked.Data(), baked.Size()),
                          Span<const BlobLink>(links.Data(), links.Size()), &bytes) == Status::Ok);
    }

    UniquePtr<asset::ResourceReader> Reader()
    {
        read = 0;
        calls = 0;
        return MakeUnique<StReader>(&bytes, &read, &calls);
    }
};

Filter StFilter()
{
    return Filter();
}

PolyRef StPoly(const NavMesh& mesh, f32 x, f32 z)
{
    PolyRef ref;
    REQUIRE(mesh.FindNearestPoly(Vec3(x, 1, z), Vec3(0.5f, 2, 0.5f), StFilter(), &ref, nullptr) == Status::Ok);
    return ref;
}

}  // namespace

TEST_CASE("NavStream: a blob opens by range without reading its tiles", "[nav][stream]")
{
    StWorld w(64);
    asset::TypeRegistry types;
    NavBlobView whole;
    REQUIRE(whole.Open(CopyShared(ByteSpan(w.bytes.Data(), w.bytes.Size())), types) == Status::Ok);
    REQUIRE(whole.TileCount() == 4096);

    NavBlobView ranged;
    UniquePtr<asset::ResourceReader> reader = w.Reader();
    REQUIRE(ranged.OpenRanged(reader.Get(), types) == Status::Ok);
    CHECK(ranged.IsRanged());
    CHECK(ranged.TileCount() == 4096);
    // The directory and the small sections, not the 4,096 payloads.
    CHECK(w.read * 4 < w.bytes.Size());
    CHECK(w.calls < 12);
    for (u32 i = 0; i < 4096; i += 331)
    {
        CHECK(ranged.TileAt(i).x == whole.TileAt(i).x);
        CHECK(ranged.TileAt(i).z == whole.TileAt(i).z);
        CHECK(ranged.TileAgent(i) == whole.TileAgent(i));
        CHECK(ranged.FindTile(0, whole.TileAt(i)) == i);
    }
    // One tile reads its own range and gives the same tile as the whole blob does.
    const u64 before = w.read;
    Vector<byte> storage;
    NavTileView one;
    REQUIRE(ranged.ReadTile(reader.Get(), 1234, &storage, &one) == Status::Ok);
    CHECK(w.read - before == ranged.TilePayloadBytes(1234));
    const NavTileView ref = whole.Tile(1234);
    REQUIRE(one.PolyCount() == ref.PolyCount());
    REQUIRE(one.VertexCount() == ref.VertexCount());
    for (u32 k = 0; k < one.VertexCount(); ++k)
    {
        CHECK(one.Vertex(k).x == ref.Vertex(k).x);
        CHECK(one.Vertex(k).z == ref.Vertex(k).z);
    }
    CHECK(ranged.ReadTile(reader.Get(), 4096, &storage, &one) == Status::InvalidParam);
}

TEST_CASE("NavStream: a ranged blob refuses what a whole one refuses", "[nav][stream]")
{
    StWorld w(8);
    asset::TypeRegistry types;
    u64 read = 0;
    u32 calls = 0;
    NavBlobView ok;
    {
        StReader reader(&w.bytes, &read, &calls);
        REQUIRE(ok.OpenRanged(&reader, types) == Status::Ok);
    }
    // A cut blob, a wrong size in the header, a flipped directory byte and a flipped payload byte.
    {
        Vector<byte> cut;
        for (usize i = 0; i + 100 < w.bytes.Size(); ++i)
        {
            cut.Push(w.bytes[i]);
        }
        StReader reader(&cut, &read, &calls);
        NavBlobView v;
        CHECK(v.OpenRanged(&reader, types) == Status::Corrupt);
    }
    {
        Vector<byte> bad;
        for (usize i = 0; i < w.bytes.Size(); ++i)
        {
            bad.Push(w.bytes[i]);
        }
        bad[0] = 'X';
        StReader reader(&bad, &read, &calls);
        NavBlobView v;
        CHECK(v.OpenRanged(&reader, types) != Status::Ok);
    }
    {
        Vector<byte> bad;
        for (usize i = 0; i < w.bytes.Size(); ++i)
        {
            bad.Push(w.bytes[i]);
        }
        bad[static_cast<usize>(ok.TileByteOffset(5)) + 40] ^= 0x5A;
        StReader reader(&bad, &read, &calls);
        NavBlobView v;
        REQUIRE(v.OpenRanged(&reader, types) == Status::Ok);  // the payload is not read at open
        Vector<byte> storage;
        NavTileView tile;
        CHECK(v.ReadTile(&reader, 5, &storage, &tile) == Status::Corrupt);
        CHECK(v.ReadTile(&reader, 6, &storage, &tile) == Status::Ok);
    }
    {
        NavBlobView v;
        CHECK(v.OpenRanged(nullptr, types) == Status::InvalidParam);
    }
}

TEST_CASE("NavStream: tiles load when needed and the mesh equals the whole blob's", "[nav][stream]")
{
    StWorld w(16);
    asset::TypeRegistry types;
    NavMesh streamed;
    TileStreamer streamer;
    REQUIRE(streamer.Open(w.Reader(), types, &streamed, TileStreamConfig()) == Status::Ok);
    CHECK(streamed.TileCount() == 0);
    CHECK(streamer.Need(0, TileCoord{3, 3}) == Status::Ok);
    CHECK(streamer.Need(0, TileCoord{3, 3}) == Status::Ok);  // asking twice queues once
    CHECK(streamer.Need(0, TileCoord{4, 3}) == Status::Ok);
    CHECK(streamer.Need(0, TileCoord{99, 3}) == Status::InvalidParam);
    CHECK(streamer.Need(1, TileCoord{3, 3}) == Status::InvalidParam);
    CHECK(streamer.PendingCount() == 2);
    CHECK(streamed.TileCount() == 0);  // nothing changes until the sync point
    REQUIRE(streamer.Update() == Status::Ok);
    CHECK(streamed.TileCount() == 2);
    CHECK(streamer.LoadedCount() == 2);
    CHECK(streamer.PendingCount() == 0);
    CHECK(streamer.IsLoaded(0, TileCoord{3, 3}));
    CHECK(!streamer.IsLoaded(0, TileCoord{5, 3}));
    CHECK(streamer.LoadedBytes() == streamed.TileBytes(0, TileCoord{3, 3}) + streamed.TileBytes(0, TileCoord{4, 3}));

    // Every tile, in a scrambled order, in several updates: the links are the whole blob's.
    u32 s = 12345;
    Vector<u32> order;
    for (u32 i = 0; i < 256; ++i)
    {
        order.Push(i);
    }
    for (u32 i = 255; i > 0; --i)
    {
        s = s * 1664525u + 1013904223u;
        const u32 j = (s >> 8) % (i + 1);
        const u32 t = order[i];
        order[i] = order[j];
        order[j] = t;
    }
    for (u32 i = 0; i < 256; ++i)
    {
        REQUIRE(streamer.Need(0, w.grid.CoordOf(order[i])) == Status::Ok);
        if (i % 37 == 0)
        {
            REQUIRE(streamer.Update() == Status::Ok);
        }
    }
    REQUIRE(streamer.Update() == Status::Ok);
    NavMesh whole;
    NavBlobView view;
    REQUIRE(view.Open(CopyShared(ByteSpan(w.bytes.Data(), w.bytes.Size())), types) == Status::Ok);
    REQUIRE(whole.LoadBlob(view) == Status::Ok);
    CHECK(streamed.TileCount() == 256);
    CHECK(streamed.PolyCount() == whole.PolyCount());
    CHECK(streamed.LinkTableHash() == whole.LinkTableHash());
    const PolyRef a = StPoly(streamed, 2, 2);
    const PolyRef b = StPoly(streamed, 60, 60);
    CHECK(streamed.Connected(a, b));
}

TEST_CASE("NavStream: the least recently needed tiles go first when memory runs out", "[nav][stream]")
{
    StWorld w(16);
    asset::TypeRegistry types;
    NavMesh mesh;
    TileStreamer probe;
    REQUIRE(probe.Open(w.Reader(), types, &mesh, TileStreamConfig()) == Status::Ok);
    REQUIRE(probe.Load(0, TileCoord{5, 5}) == Status::Ok);
    const u64 one = probe.LoadedBytes();
    REQUIRE(one > 0);

    TileStreamConfig config;
    config.memory_bytes = one * 3 + one / 2;  // room for three tiles
    NavMesh m2;
    TileStreamer streamer;
    REQUIRE(streamer.Open(w.Reader(), types, &m2, config) == Status::Ok);
    // Frame 0: tiles 0, 1, 2. Frame 1: 3. Frame 2: 1 again, then 4.
    for (i32 x = 0; x < 3; ++x)
    {
        streamer.Need(0, TileCoord{x, 0});
    }
    REQUIRE(streamer.Update() == Status::Ok);
    CHECK(streamer.LoadedCount() == 3);
    streamer.Need(0, TileCoord{3, 0});
    REQUIRE(streamer.Update() == Status::Ok);
    // Tile 0 was needed least recently (frame 0, as were 1 and 2, but 0 has the smallest index).
    CHECK(streamer.LoadedCount() == 3);
    CHECK(!streamer.IsLoaded(0, TileCoord{0, 0}));
    CHECK(streamer.IsLoaded(0, TileCoord{1, 0}));
    streamer.Need(0, TileCoord{1, 0});
    streamer.Need(0, TileCoord{4, 0});
    REQUIRE(streamer.Update() == Status::Ok);
    // 2 is now the oldest; 3 and 1 and 4 were needed later.
    CHECK(!streamer.IsLoaded(0, TileCoord{2, 0}));
    CHECK(streamer.IsLoaded(0, TileCoord{1, 0}));
    CHECK(streamer.IsLoaded(0, TileCoord{3, 0}));
    CHECK(streamer.IsLoaded(0, TileCoord{4, 0}));
    CHECK(streamer.LoadedBytes() <= config.memory_bytes);
    CHECK(!streamer.OverBudget());
    CHECK(m2.TileCount() == 3);

    // A frame that needs more than fits keeps them all and says so.
    for (i32 x = 5; x < 11; ++x)
    {
        streamer.Need(0, TileCoord{x, 0});
    }
    REQUIRE(streamer.Update() == Status::Ok);
    CHECK(streamer.OverBudget());
    CHECK(streamer.LoadedCount() == 6);
    // Nobody needs them next frame: back within the budget.
    REQUIRE(streamer.Update() == Status::Ok);
    CHECK(!streamer.OverBudget());
    CHECK(streamer.LoadedBytes() <= config.memory_bytes);
}

TEST_CASE("NavStream: loads per update are capped and a tile that fails is not tried again", "[nav][stream]")
{
    StWorld w(8);
    asset::TypeRegistry types;
    NavMesh mesh;
    TileStreamer streamer;
    TileStreamConfig config;
    config.loads_per_update = 5;
    REQUIRE(streamer.Open(w.Reader(), types, &mesh, config) == Status::Ok);
    for (i32 x = 0; x < 8; ++x)
    {
        streamer.Need(0, TileCoord{x, 0});
    }
    REQUIRE(streamer.Update() == Status::Ok);
    CHECK(streamer.LoadedCount() == 5);
    CHECK(streamer.PendingCount() == 3);
    REQUIRE(streamer.Update() == Status::Ok);
    CHECK(streamer.LoadedCount() == 8);

    // A flipped payload byte: the tile is refused once, counted and left alone.
    NavBlobView probe;
    {
        u64 read = 0;
        u32 calls = 0;
        StReader reader(&w.bytes, &read, &calls);
        REQUIRE(probe.OpenRanged(&reader, types) == Status::Ok);
    }
    const u32 index = probe.FindTile(0, TileCoord{2, 2});
    w.bytes[static_cast<usize>(probe.TileByteOffset(index)) + 36] ^= 0x33;
    NavMesh m2;
    TileStreamer bad;
    REQUIRE(bad.Open(w.Reader(), types, &m2, TileStreamConfig()) == Status::Ok);
    bad.Need(0, TileCoord{2, 2});
    bad.Need(0, TileCoord{3, 2});
    CHECK(bad.Update() == Status::Corrupt);
    CHECK(bad.FailedLoads() == 1);
    CHECK(bad.IsLoaded(0, TileCoord{3, 2}));
    CHECK(!bad.IsLoaded(0, TileCoord{2, 2}));
    bad.Need(0, TileCoord{2, 2});
    CHECK(bad.PendingCount() == 0);
    CHECK(bad.Update() == Status::Ok);
    CHECK(bad.FailedLoads() == 1);
}

TEST_CASE("NavStream: a path across thirty tiles asks for the tiles it needs", "[nav][stream]")
{
    StWorld w(64);
    asset::TypeRegistry types;
    NavMesh mesh;
    TileStreamer streamer;
    REQUIRE(streamer.Open(w.Reader(), types, &mesh, TileStreamConfig()) == Status::Ok);
    // The ends are loaded, the thirty tiles between them are not.
    for (i32 x = 2; x <= 9; ++x)
    {
        streamer.Need(0, TileCoord{x, 10});
    }
    for (i32 x = 31; x <= 33; ++x)
    {
        streamer.Need(0, TileCoord{x, 10});
    }
    REQUIRE(streamer.Update() == Status::Ok);
    const Vec3 from(10.0f, 1.0f, 42.0f);
    const Vec3 to(32.0f * 4.0f + 2.0f, 1.0f, 42.0f);
    NavMeshQuery query(&mesh, 4096);
    Vector<PolyRef> path;
    f32 cost = 0.0f;
    u32 rounds = 0;
    TileCoord need;
    bool first = true;
    for (;;)
    {
        const PolyRef a = StPoly(mesh, from.x, from.z);
        const PolyRef b = StPoly(mesh, to.x, to.z);
        const Status st = query.FindPath(a, b, from, to, StFilter(), &path, &cost);
        if (st == Status::Ok)
        {
            break;
        }
        REQUIRE(st == Status::PartialPath);
        REQUIRE(query.RequiredTile(&need));
        if (first)
        {
            CHECK(need.x == 10);  // the tile past the last one loaded, on the way to the goal
            CHECK(need.z == 10);
            first = false;
        }
        REQUIRE(streamer.Need(0, need) == Status::Ok);
        REQUIRE(streamer.Update() == Status::Ok);
        REQUIRE(++rounds < 40);
    }
    CHECK(rounds == 21);  // tiles 10 to 30, one for each round
    CHECK(streamer.LoadedCount() == 8 + 3 + 21);
    CHECK(streamer.LoadedCount() < 40);  // not the 4,096 of the world
    CHECK(Abs(cost - (to.x - from.x)) < 6.0f);
}

TEST_CASE("NavStream: a tile evicted under a running search ends it as stale", "[nav][stream]")
{
    StWorld w(16);
    asset::TypeRegistry types;
    NavMesh mesh;
    TileStreamer streamer;
    REQUIRE(streamer.Open(w.Reader(), types, &mesh, TileStreamConfig()) == Status::Ok);
    for (i32 x = 0; x < 12; ++x)
    {
        streamer.Need(0, TileCoord{x, 3});
    }
    REQUIRE(streamer.Update() == Status::Ok);
    const Vec3 from(2.0f, 1.0f, 14.0f);
    const Vec3 to(44.0f, 1.0f, 14.0f);
    const PolyRef a = StPoly(mesh, from.x, from.z);
    const PolyRef b = StPoly(mesh, to.x, to.z);
    NavMeshQuery query(&mesh, 4096);
    REQUIRE(query.InitSliced(a, b, from, to, StFilter()) == Status::Ok);
    u32 used = 0;
    REQUIRE(query.UpdateSliced(4, &used) == Status::InProgress);
    // The tile the search started in goes away between two slices.
    REQUIRE(streamer.Evict(0, TileCoord{0, 3}) == Status::Ok);
    Status st = Status::InProgress;
    for (u32 i = 0; i < 100 && st == Status::InProgress; ++i)
    {
        st = query.UpdateSliced(16, &used);
    }
    CHECK(st == Status::Stale);
    Vector<PolyRef> path;
    CHECK(query.FinalizeSliced(&path, nullptr) == Status::Stale);
    CHECK(path.Size() == 0);
    // The references of the tile are stale, and a new search from a fresh reference works.
    CHECK(!mesh.IsValidPolyRef(a));
    const PolyRef c = StPoly(mesh, 6.0f, 14.0f);
    CHECK(query.FindPath(c, b, Vec3(6, 1, 14), to, StFilter(), &path, nullptr) == Status::Ok);
}

TEST_CASE("NavStream: a batch of tile changes gives the components of one change at a time", "[nav][stream]")
{
    StWorld w(8);
    asset::TypeRegistry types;
    NavBlobView view;
    REQUIRE(view.Open(CopyShared(ByteSpan(w.bytes.Data(), w.bytes.Size())), types) == Status::Ok);
    NavMesh batched;
    NavMesh single;
    REQUIRE(batched.Init(view.Grid(), Span<const AgentType>(&w.agent, 1)) == Status::Ok);
    REQUIRE(single.Init(view.Grid(), Span<const AgentType>(&w.agent, 1)) == Status::Ok);
    batched.BeginBatch();
    batched.BeginBatch();
    for (u32 i = 0; i < view.TileCount(); i += 3)
    {
        REQUIRE(batched.AddTileView(0, view.Tile(i), view.TileAt(i), nullptr) == Status::Ok);
        REQUIRE(single.AddTileView(0, view.Tile(i), view.TileAt(i), nullptr) == Status::Ok);
    }
    batched.EndBatch();
    batched.EndBatch();
    CHECK(batched.LinkTableHash() == single.LinkTableHash());
    for (u32 i = 0; i < view.TileCount(); i += 3)
    {
        TileRef t1;
        TileRef t2;
        REQUIRE(batched.TileRefAt(0, view.TileAt(i), &t1) == Status::Ok);
        REQUIRE(single.TileRefAt(0, view.TileAt(i), &t2) == Status::Ok);
        for (u32 p = 0; p < batched.Tile(t1)->polys.Size(); ++p)
        {
            CHECK(batched.ComponentOf(batched.MakePolyRef(t1, p)) == single.ComponentOf(single.MakePolyRef(t2, p)));
        }
    }
    // Removing inside a batch: the same as removing outside it.
    batched.BeginBatch();
    for (u32 i = 0; i < view.TileCount(); i += 9)
    {
        REQUIRE(batched.RemoveTile(0, view.TileAt(i)) == Status::Ok);
        REQUIRE(single.RemoveTile(0, view.TileAt(i)) == Status::Ok);
    }
    batched.EndBatch();
    CHECK(batched.LinkTableHash() == single.LinkTableHash());
    CHECK(batched.TileCount() == single.TileCount());
}

TEST_CASE("NavCoarse: a long route over the coarse graph is as short as the full search within a factor",
          "[nav][coarse]")
{
    PathWorld w;
    PBuildMaze(&w, 7, 20);
    w.Bake(120.0f);
    CoarseGraph graph;
    CHECK(!graph.IsCurrent(w.mesh));
    graph.Sync(w.mesh);
    REQUIRE(graph.IsCurrent(w.mesh));
    CHECK(graph.NodeCount() >= w.grid.TileCount());

    NavMeshQuery plain(&w.mesh, 1u << 16);
    plain.SetBudget(1u << 20);
    NavMeshQuery guided(&w.mesh, 1u << 16);
    guided.SetBudget(1u << 20);
    guided.SetCoarse(&graph, 3);
    const Vector<PolyRef> all = w.AllPolys();
    u32 s = 5;
    u32 compared = 0;
    u32 used = 0;
    u64 plain_nodes = 0;
    u64 guided_nodes = 0;
    f32 worst = 1.0f;
    Vector<PolyRef> p1;
    Vector<PolyRef> p2;
    for (u32 trial = 0; trial < 400 && compared < 40; ++trial)
    {
        s = s * 1664525u + 1013904223u;
        const PolyRef a = all[(s >> 8) % all.Size()];
        s = s * 1664525u + 1013904223u;
        const PolyRef b = all[(s >> 8) % all.Size()];
        if (!w.mesh.Connected(a, b))
        {
            continue;
        }
        const Vec3 pa = w.Centre(a);
        const Vec3 pb = w.Centre(b);
        f32 c1 = 0.0f;
        f32 c2 = 0.0f;
        const Status s1 = plain.FindPath(a, b, pa, pb, Filter(), &p1, &c1);
        const Status s2 = guided.FindPath(a, b, pa, pb, Filter(), &p2, &c2);
        REQUIRE(s1 == Status::Ok);
        REQUIRE(s2 == Status::Ok);
        const TileCoord ta = w.mesh.TileOf(a)->coord;
        const TileCoord tb = w.mesh.TileOf(b)->coord;
        const bool far = Abs(static_cast<f32>(ta.x - tb.x)) > 3.0f || Abs(static_cast<f32>(ta.z - tb.z)) > 3.0f;
        if (!far)
        {
            // A goal within the distance is searched as before: the same route.
            CHECK(!guided.UsedCoarse());
            CHECK(p1.Size() == p2.Size());
            CHECK(c1 == c2);
            continue;
        }
        ++compared;
        CHECK(guided.UsedCoarse());
        CHECK(c2 >= c1 - 1.0e-3f);      // never shorter than the best
        CHECK(c2 <= c1 * 1.5f + 1.0f);  // the stated factor
        worst = FMax(worst, c2 / (c1 > 0.0f ? c1 : 1.0f));
        used = guided.Pool().Count();
        guided_nodes += used;
        plain_nodes += plain.Pool().Count();
        CHECK(w.mesh.IsValidPolyRef(p2[0]));
        CHECK(guided.IsPathValid(p2, Filter()) == Status::Ok);
    }
    REQUIRE(compared >= 20);
    CHECK(worst <= 1.5f);
    CHECK(guided_nodes < plain_nodes);  // the guided search looks at fewer polygons
    INFO("worst factor " << worst << ", nodes " << guided_nodes << " against " << plain_nodes);
}

TEST_CASE("NavCoarse: the graph follows tile changes and is ignored when it is not current", "[nav][coarse]")
{
    StWorld w(16);
    asset::TypeRegistry types;
    NavMesh mesh;
    TileStreamer streamer;
    REQUIRE(streamer.Open(w.Reader(), types, &mesh, TileStreamConfig()) == Status::Ok);
    for (i32 x = 0; x < 16; ++x)
    {
        streamer.Need(0, TileCoord{x, 2});
    }
    REQUIRE(streamer.Update() == Status::Ok);
    CoarseGraph graph;
    graph.Sync(mesh);
    CHECK(graph.NodeCount() == 16);
    const PolyRef a = StPoly(mesh, 2, 10);
    const PolyRef b = StPoly(mesh, 60, 10);
    NavMeshQuery query(&mesh, 4096);
    query.SetCoarse(&graph, 2);
    Vector<PolyRef> path;
    REQUIRE(query.FindPath(a, b, Vec3(2, 1, 10), Vec3(60, 1, 10), StFilter(), &path, nullptr) == Status::Ok);
    CHECK(query.UsedCoarse());
    // A tile is removed: the graph is out of date and the query does not use it.
    const PolyRef c = StPoly(mesh, 2, 10);
    REQUIRE(streamer.Evict(0, TileCoord{8, 2}) == Status::Ok);
    CHECK(!graph.IsCurrent(mesh));
    const PolyRef d = StPoly(mesh, 60, 10);
    CHECK(query.FindPath(c, d, Vec3(2, 1, 10), Vec3(60, 1, 10), StFilter(), &path, nullptr) == Status::PartialPath);
    CHECK(!query.UsedCoarse());
    graph.Sync(mesh);
    CHECK(graph.IsCurrent(mesh));
    CHECK(graph.NodeCount() == 15);
    CHECK(query.FindPath(c, d, Vec3(2, 1, 10), Vec3(60, 1, 10), StFilter(), &path, nullptr) == Status::PartialPath);
    // Put it back and sync: a whole route again.
    REQUIRE(streamer.Load(0, TileCoord{8, 2}) == Status::Ok);
    graph.Sync(mesh);
    const PolyRef e = StPoly(mesh, 2, 10);
    const PolyRef f = StPoly(mesh, 60, 10);
    CHECK(query.FindPath(e, f, Vec3(2, 1, 10), Vec3(60, 1, 10), StFilter(), &path, nullptr) == Status::Ok);
    CHECK(query.UsedCoarse());
}

TEST_CASE("NavCoarse: a guided search that finds no route falls back to the full search", "[nav][coarse]")
{
    PathWorld w;
    w.Quad(0, 0, 96, 96, 1.0f);
    w.Wall(32, 24, 64, 72);  // a block in the middle: the route goes round it
    w.Bake(96.0f);
    CoarseGraph graph;
    graph.Sync(w.mesh);
    NavMeshQuery query(&w.mesh, 1u << 16);
    query.SetBudget(1u << 20);
    query.SetCoarse(&graph, 2);
    const PolyRef a = w.NearestRef(4.0f, 48.0f);
    const PolyRef b = w.NearestRef(92.0f, 48.0f);
    Vector<PolyRef> first;
    f32 cost1 = 0.0f;
    REQUIRE(query.FindPath(a, b, Vec3(4, 1, 48), Vec3(92, 1, 48), Filter(), &first, &cost1) == Status::Ok);
    REQUIRE(query.UsedCoarse());
    // Close every polygon of one tile the route passes through: the graph knows nothing of flags, so its route still
    // goes there, the guided search is blocked and the full search finds the other way round.
    const PolyRef mid = first[first.Size() / 2];
    const TileCoord at = w.mesh.TileOf(mid)->coord;
    TileRef tile;
    REQUIRE(w.mesh.TileRefAt(0, at, &tile) == Status::Ok);
    for (u32 k = 0; k < w.mesh.Tile(tile)->polys.Size(); ++k)
    {
        const PolyRef p = w.mesh.MakePolyRef(tile, k);
        u16 flags = 0;
        REQUIRE(w.mesh.PolyFlags(p, &flags) == Status::Ok);
        REQUIRE(w.mesh.SetPolyFlags(p, static_cast<u16>(flags | kFlagDisabled)) == Status::Ok);
    }
    Vector<PolyRef> second;
    f32 cost2 = 0.0f;
    REQUIRE(query.FindPath(a, b, Vec3(4, 1, 48), Vec3(92, 1, 48), Filter(), &second, &cost2) == Status::Ok);
    CHECK(!query.UsedCoarse());
    // What the full search finds with the tile closed: the fallback is that search.
    NavMeshQuery plain(&w.mesh, 1u << 16);
    plain.SetBudget(1u << 20);
    Vector<PolyRef> third;
    f32 cost3 = 0.0f;
    REQUIRE(plain.FindPath(a, b, Vec3(4, 1, 48), Vec3(92, 1, 48), Filter(), &third, &cost3) == Status::Ok);
    CHECK(Abs(cost2 - cost3) < 1.0e-3f);
    for (u32 i = 0; i < second.Size(); ++i)
    {
        const TileCoord there = w.mesh.TileOf(second[i])->coord;
        CHECK((there.x != at.x || there.z != at.z));
    }
}

TEST_CASE("NavStream: the links of a blob join the mesh when both their ends are loaded", "[nav][stream]")
{
    StWorld w(8, true);
    asset::TypeRegistry types;
    NavMesh mesh;
    TileStreamer streamer;
    REQUIRE(streamer.Open(w.Reader(), types, &mesh, TileStreamConfig()) == Status::Ok);
    CHECK(mesh.OffMeshLinkCount() == 0);
    streamer.Need(0, TileCoord{1, 1});
    REQUIRE(streamer.Update() == Status::Ok);
    CHECK(mesh.OffMeshLinkCount() == 0);  // one end is not on any polygon yet
    streamer.Need(0, TileCoord{3, 1});
    REQUIRE(streamer.Update() == Status::Ok);
    CHECK(mesh.OffMeshLinkCount() == 1);
    u32 id = 0;
    REQUIRE(mesh.FindOffMeshLink(9, &id) == Status::Ok);
    NavMesh::OffMeshInfo info;
    REQUIRE(mesh.OffMeshLinkInfo(id, &info) == Status::Ok);
    CHECK(info.resolved);
    // Taking an end's tile away leaves the link in the mesh, unresolved; loading it again resolves it.
    REQUIRE(streamer.Evict(0, TileCoord{3, 1}) == Status::Ok);
    CHECK(mesh.OffMeshLinkCount() == 1);
    REQUIRE(mesh.OffMeshLinkInfo(id, &info) == Status::Ok);
    CHECK(!info.resolved);
    REQUIRE(streamer.Load(0, TileCoord{3, 1}) == Status::Ok);
    REQUIRE(mesh.OffMeshLinkInfo(id, &info) == Status::Ok);
    CHECK(info.resolved);
}

TEST_CASE("NavStream: a ranged view is not a whole blob, a whole view needs no reader", "[nav][stream]")
{
    StWorld w(4);
    asset::TypeRegistry types;
    NavBlobView ranged;
    UniquePtr<asset::ResourceReader> reader = w.Reader();
    REQUIRE(ranged.OpenRanged(reader.Get(), types) == Status::Ok);
    NavMesh mesh;
    CHECK(mesh.LoadBlob(ranged) == Status::InvalidParam);
    NavBlobView whole;
    REQUIRE(whole.Open(CopyShared(ByteSpan(w.bytes.Data(), w.bytes.Size())), types) == Status::Ok);
    Vector<byte> storage;
    NavTileView tile;
    CHECK(whole.ReadTile(nullptr, 3, &storage, &tile) == Status::Ok);
    CHECK(ranged.ReadTile(nullptr, 3, &storage, &tile) == Status::InvalidParam);
}

TEST_CASE("NavStream: a huge radius asks for every tile, and a tile read this frame is not given back", "[nav][stream]")
{
    StWorld w(4);
    asset::TypeRegistry types;
    NavMesh mesh;
    TileStreamConfig config;
    config.memory_bytes = 1;  // nothing fits
    config.loads_per_update = 3;
    TileStreamer streamer;
    REQUIRE(streamer.Open(w.Reader(), types, &mesh, config) == Status::Ok);
    REQUIRE(streamer.NeedAround(0, Vec3(8, 1, 8), 1.0e20f) == Status::Ok);
    CHECK(streamer.PendingCount() == 16);
    CHECK(streamer.NeedAround(0, Vec3(-1.0e20f, 1, 1.0e20f), 2.0f) == Status::Ok);
    REQUIRE(streamer.Update() == Status::Ok);
    // Three were read from the backlog and none of them was dropped in the frame that read it.
    CHECK(streamer.LoadedCount() == 3);
    CHECK(streamer.OverBudget());
}

TEST_CASE("NavStream: the border of a tile that cannot be read is a wall, not a request", "[nav][stream]")
{
    StWorld w(8);
    asset::TypeRegistry types;
    NavBlobView probe;
    {
        u64 read = 0;
        u32 calls = 0;
        StReader reader(&w.bytes, &read, &calls);
        REQUIRE(probe.OpenRanged(&reader, types) == Status::Ok);
    }
    w.bytes[static_cast<usize>(probe.TileByteOffset(probe.FindTile(0, TileCoord{4, 2}))) + 36] ^= 0x33;
    NavMesh mesh;
    TileStreamer streamer;
    REQUIRE(streamer.Open(w.Reader(), types, &mesh, TileStreamConfig()) == Status::Ok);
    for (i32 x = 0; x < 4; ++x)
    {
        streamer.Need(0, TileCoord{x, 2});
    }
    for (i32 x = 5; x < 8; ++x)
    {
        streamer.Need(0, TileCoord{x, 2});
    }
    streamer.Need(0, TileCoord{4, 2});
    CHECK(streamer.Update() == Status::Corrupt);
    CHECK(!mesh.IsTileMissing(0, TileCoord{4, 2}));
    NavMeshQuery query(&mesh, 4096);
    Vector<PolyRef> path;
    const PolyRef a = StPoly(mesh, 2, 10);
    const PolyRef b = StPoly(mesh, 30, 10);
    CHECK(query.FindPath(a, b, Vec3(2, 1, 10), Vec3(30, 1, 10), StFilter(), &path, nullptr) == Status::PartialPath);
    TileCoord need;
    // The tiles beside the row are still asked for, but the one that cannot be read is not.
    if (query.RequiredTile(&need))
    {
        CHECK((need.x != 4 || need.z != 2));
    }
}

TEST_CASE("NavCoarse: the full search after a failed guided one has the whole budget", "[nav][coarse]")
{
    PathWorld w;
    w.Quad(0, 0, 96, 96, 1.0f);
    w.Wall(32, 24, 64, 72);
    w.Bake(96.0f);
    CoarseGraph graph;
    graph.Sync(w.mesh);
    const PolyRef a = w.NearestRef(4.0f, 48.0f);
    const PolyRef b = w.NearestRef(92.0f, 48.0f);
    NavMeshQuery guided(&w.mesh, 1u << 16);
    guided.SetBudget(1u << 20);
    guided.SetCoarse(&graph, 2);
    Vector<PolyRef> route;
    REQUIRE(guided.FindPath(a, b, Vec3(4, 1, 48), Vec3(92, 1, 48), Filter(), &route, nullptr) == Status::Ok);
    const PolyRef mid = route[route.Size() / 2];
    TileRef tile;
    REQUIRE(w.mesh.TileRefAt(0, w.mesh.TileOf(mid)->coord, &tile) == Status::Ok);
    for (u32 k = 0; k < w.mesh.Tile(tile)->polys.Size(); ++k)
    {
        const PolyRef p = w.mesh.MakePolyRef(tile, k);
        u16 flags = 0;
        REQUIRE(w.mesh.PolyFlags(p, &flags) == Status::Ok);
        REQUIRE(w.mesh.SetPolyFlags(p, static_cast<u16>(flags | kFlagDisabled)) == Status::Ok);
    }
    // The least budget with which the plain search finds the way.
    NavMeshQuery plain(&w.mesh, 1u << 16);
    u32 least = 0;
    for (u32 budget = 1; budget < 20000 && least == 0; ++budget)
    {
        plain.SetBudget(budget);
        if (plain.FindPath(a, b, Vec3(4, 1, 48), Vec3(92, 1, 48), Filter(), &route, nullptr) == Status::Ok)
        {
            least = budget;
        }
    }
    REQUIRE(least > 0);
    // The guided search spends expansions before it gives up; the full search still gets all of `least`.
    u32 smallest = 0;
    for (u32 budget = 1; budget < 40000 && smallest == 0; ++budget)
    {
        guided.SetBudget(budget);
        if (guided.FindPath(a, b, Vec3(4, 1, 48), Vec3(92, 1, 48), Filter(), &route, nullptr) == Status::Ok)
        {
            smallest = budget;
        }
    }
    INFO("least " << least << " smallest guided " << smallest);
    CHECK(smallest <= least + 2);  // the guided phase's expansions are not charged to the full search
    guided.SetBudget(least);
    CHECK(guided.FindPath(a, b, Vec3(4, 1, 48), Vec3(92, 1, 48), Filter(), &route, nullptr) == Status::Ok);
    CHECK(!guided.UsedCoarse());
}

TEST_CASE("NavStream: a graph synced with one mesh is not current for another", "[nav][stream]")
{
    PathWorld a;
    a.Quad(0, 0, 16, 16, 1.0f);
    a.Bake(16.0f);
    PathWorld b;
    b.Quad(0, 0, 16, 16, 1.0f);
    b.Bake(16.0f);
    CoarseGraph graph;
    graph.Sync(a.mesh);
    CHECK(graph.IsCurrent(a.mesh));
    CHECK(!graph.IsCurrent(b.mesh));
    graph.Sync(b.mesh);
    CHECK(graph.IsCurrent(b.mesh));
    CHECK(!graph.IsCurrent(a.mesh));
}
