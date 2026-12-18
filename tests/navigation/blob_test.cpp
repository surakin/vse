// The navigation blob: a round trip that reads back what was baked, bytes that do not depend on the order or the
// number of threads, and a blob that is refused, never trusted, when it is cut, flipped or lied in.
#include <catch2/catch_test_macros.hpp>

#include "asset/content_hash.h"
#include "containers/vector.h"
#include "jobs/parallel_for.h"
#include "jobs/scheduler.h"
#include "navigation/nav_blob.h"

using namespace vse;
using namespace vse::nav;

namespace
{

TileGrid BGrid()
{
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.25f;
    d.tile_cells = 32;
    d.border_cells = 4;
    TileGrid grid;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(16, 8, 16)), d, &grid) == Status::Ok);
    return grid;
}

void BQuad(TriangleSet* set, f32 x0, f32 z0, f32 x1, f32 z1, f32 y)
{
    const u32 i = set->Count();
    REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x0, y, z1), Vec3(x1, y, z1), kAreaGround, 0, i) == Status::Ok);
    REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x1, y, z0), kAreaGround, 0, i + 1) == Status::Ok);
}

struct Fixture
{
    TileGrid grid = BGrid();
    TriangleSet set;
    TileBins bins;
    Vector<NavAgentEntry> agents;
    Vector<BakedTile> tiles;

    Fixture()
    {
        BQuad(&set, 0, 0, 16, 16, 1.0f);
        BQuad(&set, 6, 2, 8, 14, 3.0f);
        REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
        NavAgentEntry a;
        a.name[0] = 'b';
        a.name[1] = 'i';
        a.name[2] = 'g';
        NavAgentEntry b;
        b.name[0] = 's';
        b.name[1] = 'm';
        b.name[2] = 'a';
        b.name[3] = 'l';
        b.name[4] = 'l';
        b.agent.radius = 0.25f;
        b.agent.height = 1.0f;
        agents.Push(a);
        agents.Push(b);
        for (u32 agent = 0; agent < 2; ++agent)
        {
            for (u32 index = 0; index < grid.TileCount(); ++index)
            {
                if (agent == 1 && index != 0)
                {
                    continue;
                }
                BakedTile t;
                t.agent = agent;
                REQUIRE(BakeTileMesh(grid, grid.CoordOf(index), set, bins.Triangles(index), agents[agent].agent,
                                     Span<const AreaVolume>(), BakeOptions(), &t.mesh) == Status::Ok);
                tiles.Push(Move(t));
            }
        }
    }

    BakedTile Bake(u32 agent, u32 index) const
    {
        BakedTile t;
        t.agent = agent;
        REQUIRE(BakeTileMesh(grid, grid.CoordOf(index), set, bins.Triangles(index), agents[agent].agent,
                             Span<const AreaVolume>(), BakeOptions(), &t.mesh) == Status::Ok);
        return t;
    }

    Vector<byte> Write() const
    {
        asset::TypeRegistry types;
        Vector<byte> out;
        REQUIRE(WriteBlob(types, asset::ResourceId::FromValue(0x1234), grid,
                          Span<const NavAgentEntry>(agents.Data(), agents.Size()),
                          Span<const BakedTile>(tiles.Data(), tiles.Size()), &out) == Status::Ok);
        return out;
    }
};

SharedBytesPtr BShare(const Vector<byte>& v)
{
    return CopyShared(ByteSpan(v.Data(), v.Size()));
}

Status BOpen(const Vector<byte>& v, NavBlobView* view)
{
    asset::TypeRegistry types;
    return view->Open(BShare(v), types);
}

u32 BGet32(const byte* p)
{
    return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) | (static_cast<u32>(p[2]) << 16) |
           (static_cast<u32>(p[3]) << 24);
}

void BPut32(byte* p, u32 x)
{
    p[0] = static_cast<byte>(x & 0xFF);
    p[1] = static_cast<byte>((x >> 8) & 0xFF);
    p[2] = static_cast<byte>((x >> 16) & 0xFF);
    p[3] = static_cast<byte>((x >> 24) & 0xFF);
}

u32 BChecksum(const byte* p, usize n)
{
    u32 h = 2166136261u;
    for (usize i = 0; i < n; ++i)
    {
        h = (h ^ p[i]) * 16777619u;
    }
    return h;
}

// Where the sections of a blob lie.
struct Layout
{
    usize dir = 0;
    usize payloads = 0;
    u32 tiles = 0;
};

Layout BLayout(const Vector<byte>& blob)
{
    asset::TypeRegistry types;
    asset::BlobReader reader;
    REQUIRE(reader.Open(ByteSpan(blob.Data(), blob.Size()), types).Ok());
    ByteSpan dir;
    ByteSpan payloads;
    ByteSpan head;
    REQUIRE(reader.FindSection(18, &dir));
    REQUIRE(reader.FindSection(19, &payloads));
    REQUIRE(reader.FindSection(16, &head));
    Layout l;
    l.dir = static_cast<usize>(dir.Data() - blob.Data());
    l.payloads = static_cast<usize>(payloads.Data() - blob.Data());
    l.tiles = BGet32(head.Data() + 44);
    return l;
}

// Changes a byte of tile `tile`'s payload and makes the directory's checksum agree, so only the contents are wrong.
void BPatchTile(Vector<byte>* blob, u32 tile, usize at, u32 value, u32 width)
{
    const Layout l = BLayout(*blob);
    byte* d = blob->Data() + l.dir + static_cast<usize>(tile) * 24;
    const u32 offset = BGet32(d + 12);
    const u32 size = BGet32(d + 16);
    byte* body = blob->Data() + l.payloads + offset;
    REQUIRE(at + width <= size);
    for (u32 k = 0; k < width; ++k)
    {
        body[at + k] = static_cast<byte>((value >> (8 * k)) & 0xFF);
    }
    BPut32(d + 20, BChecksum(body, size));
}

// Where the polygons of a tile start (after its header and vertices).
usize BPolyAt(const Vector<byte>& blob, u32 tile)
{
    const Layout l = BLayout(blob);
    const byte* d = blob.Data() + l.dir + static_cast<usize>(tile) * 24;
    const byte* body = blob.Data() + l.payloads + BGet32(d + 12);
    return 32 + static_cast<usize>(BGet32(body + 4)) * 8;
}

}  // namespace

TEST_CASE("NavBlob: a baked level reads back as it was baked", "[nav][blob]")
{
    Fixture f;
    const Vector<byte> blob = f.Write();
    NavBlobView view;
    REQUIRE(BOpen(blob, &view) == Status::Ok);
    CHECK(view.Id() == asset::ResourceId::FromValue(0x1234));
    CHECK(view.AgentCount() == 2);
    CHECK(view.Agent(1).agent.radius == 0.25f);
    CHECK(view.Agent(0).name[0] == 'b');
    CHECK(view.Grid().TilesX() == f.grid.TilesX());
    CHECK(view.Grid().TilesZ() == f.grid.TilesZ());
    CHECK(view.Grid().Desc().tile_cells == 32);
    CHECK(view.Grid().Origin().x == f.grid.Origin().x);
    CHECK(view.TileCount() == f.tiles.Size());
    for (const BakedTile& t : f.tiles)
    {
        const u32 index = view.FindTile(t.agent, t.mesh.tile);
        REQUIRE(index != kNoTile);
        CHECK(view.TileAgent(index) == t.agent);
        CHECK(view.TileAt(index).x == t.mesh.tile.x);
        const NavTileView tv = view.Tile(index);
        REQUIRE(tv.PolyCount() == t.mesh.polys.PolyCount());
        REQUIRE(tv.VertexCount() == t.mesh.polys.VertexCount());
        for (u32 v = 0; v < tv.VertexCount(); ++v)
        {
            CHECK(tv.Vertex(v).x == t.mesh.polys.Vertex(v).x);
            CHECK(tv.Vertex(v).y == t.mesh.polys.Vertex(v).y);
            CHECK(tv.Vertex(v).z == t.mesh.polys.Vertex(v).z);
        }
        u32 dv = 0;
        u32 dt = 0;
        for (u32 q = 0; q < tv.PolyCount(); ++q)
        {
            const MeshPoly a = tv.Poly(q);
            const MeshPoly& b = t.mesh.polys.At(q);
            CHECK(a.count == b.count);
            CHECK(a.area == b.area);
            CHECK(a.flags == b.flags);
            CHECK(a.region == b.region);
            for (u32 k = 0; k < kMaxPolyVerts; ++k)
            {
                CHECK(a.verts[k] == b.verts[k]);
                CHECK(a.neighbors[k] == b.neighbors[k]);
            }
            const DetailPoly d = tv.DetailPolyAt(q);
            CHECK(d.vertex_first == dv);
            CHECK(d.vertex_count == t.mesh.detail.At(q).vertex_count);
            CHECK(d.tri_count == t.mesh.detail.At(q).tri_count);
            for (u32 k = 0; k < d.vertex_count; ++k)
            {
                CHECK(tv.DetailVertex(d.vertex_first + k).y == t.mesh.detail.Vertices(q)[k].y);
            }
            for (u32 k = 0; k < d.tri_count; ++k)
            {
                CHECK(tv.DetailTriangle(d.tri_first + k).c == t.mesh.detail.Triangles(q)[k].c);
            }
            dv += d.vertex_count;
            dt += d.tri_count;
        }
        (void)dt;
    }
    CHECK(view.FindTile(1, TileCoord{1, 1}) == kNoTile);
    CHECK(view.FindTile(0, TileCoord{-1, 0}) == kNoTile);
    CHECK(view.FindTile(0, TileCoord{9, 9}) == kNoTile);
}

TEST_CASE("NavBlob: the same tiles give the same bytes in any order and from any number of threads", "[nav][blob]")
{
    Fixture f;
    const Vector<byte> blob = f.Write();
    // Reversed.
    Fixture r;
    Vector<BakedTile> reversed;
    for (u32 i = static_cast<u32>(r.tiles.Size()); i-- > 0;)
    {
        reversed.Push(Move(r.tiles[i]));
    }
    asset::TypeRegistry types;
    Vector<byte> again;
    REQUIRE(WriteBlob(types, asset::ResourceId::FromValue(0x1234), r.grid,
                      Span<const NavAgentEntry>(r.agents.Data(), r.agents.Size()),
                      Span<const BakedTile>(reversed.Data(), reversed.Size()), &again) == Status::Ok);
    REQUIRE(again.Size() == blob.Size());
    for (usize i = 0; i < blob.Size(); ++i)
    {
        REQUIRE(again[i] == blob[i]);
    }
    // Tiles baked as jobs.
    for (const u32 threads : {1u, 2u, 16u})
    {
        jobs::Scheduler::Config config;
        config.participants = threads;
        config.pin = false;
        jobs::Scheduler scheduler(config);
        Vector<BakedTile> baked;
        Vector<Status> status;
        baked.Resize(f.tiles.Size());
        status.Resize(f.tiles.Size());
        const Fixture* fx = &f;
        auto job = [&baked, &status, fx](usize begin, usize end)
        {
            for (usize k = begin; k < end; ++k)
            {
                const BakedTile& src = fx->tiles[k];
                baked[k].agent = src.agent;
                const u32 index = fx->grid.IndexOf(src.mesh.tile);
                status[k] = BakeTileMesh(fx->grid, src.mesh.tile, fx->set, fx->bins.Triangles(index),
                                         fx->agents[src.agent].agent, Span<const AreaVolume>(), BakeOptions(),
                                         &baked[k].mesh);
            }
        };
        jobs::ParallelForBlocking(scheduler, baked.Size(), 1, job);
        for (u32 k = 0; k < status.Size(); ++k)
        {
            REQUIRE(status[k] == Status::Ok);
        }
        Vector<byte> parallel;
        REQUIRE(WriteBlob(types, asset::ResourceId::FromValue(0x1234), f.grid,
                          Span<const NavAgentEntry>(f.agents.Data(), f.agents.Size()),
                          Span<const BakedTile>(baked.Data(), baked.Size()), &parallel) == Status::Ok);
        REQUIRE(parallel.Size() == blob.Size());
        for (usize i = 0; i < blob.Size(); ++i)
        {
            REQUIRE(parallel[i] == blob[i]);
        }
    }
    // The golden: the bytes of this level are pinned (Windows and macOS compare it on their own machines).
    u64 hash = 1469598103934665603ull;
    for (usize i = 0; i < blob.Size(); ++i)
    {
        hash = (hash ^ blob[i]) * 1099511628211ull;
    }
    CHECK(blob.Size() == 5248);
    CHECK(hash == 0x40fb58aa3c206dcdull);
}

TEST_CASE("NavBlob: bad arguments are refused when writing", "[nav][blob]")
{
    Fixture f;
    asset::TypeRegistry types;
    Vector<byte> out;
    const auto agents = Span<const NavAgentEntry>(f.agents.Data(), f.agents.Size());
    const auto tiles = Span<const BakedTile>(f.tiles.Data(), f.tiles.Size());
    const asset::ResourceId id = asset::ResourceId::FromValue(7);
    CHECK(WriteBlob(types, id, f.grid, Span<const NavAgentEntry>(), tiles, &out) == Status::InvalidParam);
    Vector<NavAgentEntry> twins;
    twins.Push(f.agents[0]);
    twins.Push(f.agents[0]);
    CHECK(WriteBlob(types, id, f.grid, Span<const NavAgentEntry>(twins.Data(), 2), tiles, &out) ==
          Status::InvalidParam);
    Vector<NavAgentEntry> nameless;
    nameless.Push(NavAgentEntry());
    CHECK(WriteBlob(types, id, f.grid, Span<const NavAgentEntry>(nameless.Data(), 1), Span<const BakedTile>(), &out) ==
          Status::InvalidParam);
    Vector<BakedTile> dup;
    dup.Push(f.Bake(0, 0));
    dup.Push(f.Bake(0, 0));
    CHECK(WriteBlob(types, id, f.grid, agents, Span<const BakedTile>(dup.Data(), 2), &out) == Status::InvalidParam);
    Vector<BakedTile> wrong;
    wrong.Push(f.Bake(0, 0));
    wrong[0].agent = 7;
    CHECK(WriteBlob(types, id, f.grid, agents, Span<const BakedTile>(wrong.Data(), 1), &out) == Status::InvalidParam);
    wrong[0].agent = 0;
    wrong[0].mesh.tile = TileCoord{5, 5};
    CHECK(WriteBlob(types, id, f.grid, agents, Span<const BakedTile>(wrong.Data(), 1), &out) == Status::InvalidParam);
    CHECK(out.Size() == 0);
    // No tiles at all is a valid, empty level.
    REQUIRE(WriteBlob(types, id, f.grid, agents, Span<const BakedTile>(), &out) == Status::Ok);
    NavBlobView view;
    REQUIRE(BOpen(out, &view) == Status::Ok);
    CHECK(view.TileCount() == 0);
}

TEST_CASE("NavBlob: a blob cut short at any length is refused", "[nav][blob]")
{
    Fixture f;
    const Vector<byte> blob = f.Write();
    for (usize n = 0; n < blob.Size(); ++n)
    {
        Vector<byte> cut;
        for (usize i = 0; i < n; ++i)
        {
            cut.Push(blob[i]);
        }
        NavBlobView view;
        REQUIRE(BOpen(cut, &view) != Status::Ok);
        REQUIRE(view.TileCount() == 0);
    }
    NavBlobView none;
    asset::TypeRegistry types;
    CHECK(none.Open(SharedBytesPtr(), types) == Status::InvalidParam);
}

TEST_CASE("NavBlob: a flipped bit never aborts, and one in a payload is always caught", "[nav][blob]")
{
    Fixture f;
    const Vector<byte> blob = f.Write();
    const Layout l = BLayout(blob);
    u32 refused = 0;
    u32 tried = 0;
    for (usize at = 0; at < blob.Size(); at += 3)
    {
        Vector<byte> bad;
        for (usize i = 0; i < blob.Size(); ++i)
        {
            bad.Push(blob[i]);
        }
        bad[at] = static_cast<byte>(bad[at] ^ (1u << (at % 8)));
        NavBlobView view;
        const Status s = BOpen(bad, &view);
        ++tried;
        refused += s != Status::Ok ? 1u : 0u;
        if (at >= l.payloads && at < l.payloads + 64)
        {
            REQUIRE(s != Status::Ok);
        }
        if (s == Status::Ok)
        {
            // What was accepted can be read through without a fault.
            for (u32 t = 0; t < view.TileCount(); ++t)
            {
                const NavTileView tv = view.Tile(t);
                for (u32 q = 0; q < tv.PolyCount(); ++q)
                {
                    (void)tv.Poly(q);
                }
            }
        }
    }
    CHECK(refused * 2 > tried);
}

TEST_CASE("NavBlob: a tile that lies is refused even with a good checksum", "[nav][blob]")
{
    Fixture f;
    const Vector<byte> good = f.Write();
    NavBlobView ok;
    REQUIRE(BOpen(good, &ok) == Status::Ok);
    const usize polys = BPolyAt(good, 0);
    // Each case changes one field of tile 0's first polygon (or its header) and must be refused.
    struct Case
    {
        usize at;
        u32 value;
        u32 width;
    };
    const Case cases[] = {
        {polys + 24, 2, 1},       // two corners
        {polys + 24, 9, 1},       // seven or more corners
        {polys + 25, 0, 1},       // an area that is not walkable
        {polys + 25, 200, 1},     // an area that does not exist
        {polys + 0, 0xFFF0, 2},   // a vertex that does not exist
        {polys + 2, 0, 2},        // the same vertex twice (corner 1 becomes corner 0's)
        {polys + 12, 0, 2},       // the polygon is its own neighbour (index 0 in polygon 0)
        {polys + 12, 0x7000, 2},  // a neighbour outside the tile
        {polys + 12, 0x8007, 2},  // a portal on a side that does not exist
        {polys + 30, 1, 2},       // a reserved word
        {4, 0xFFFFFF, 4},         // absurd vertex count
        {0, 0xFFFFFF, 4},         // absurd polygon count
        {8, 1, 4},                // detail for one polygon only
        {20, 1, 4},               // a reserved header word
    };
    for (const Case& c : cases)
    {
        Vector<byte> bad;
        for (usize i = 0; i < good.Size(); ++i)
        {
            bad.Push(good[i]);
        }
        BPatchTile(&bad, 0, c.at, c.value, c.width);
        NavBlobView view;
        INFO("patched at " << c.at << " to " << c.value);
        CHECK(BOpen(bad, &view) == Status::Corrupt);
    }
    // An edge named a portal of a side it does not lie on: an edge lies on at most one border here, so at least three
    // of the four sides are lies.
    {
        u32 refused = 0;
        for (u32 side = 0; side < 4; ++side)
        {
            Vector<byte> bad;
            for (usize i = 0; i < good.Size(); ++i)
            {
                bad.Push(good[i]);
            }
            BPatchTile(&bad, 0, polys + 12, 0x8000u | side, 2);
            NavBlobView view;
            refused += BOpen(bad, &view) == Status::Corrupt ? 1u : 0u;
        }
        CHECK(refused >= 3);
    }
    // A polygon turned inside out (its corners reversed) winds the wrong way.
    {
        Vector<byte> bad;
        for (usize i = 0; i < good.Size(); ++i)
        {
            bad.Push(good[i]);
        }
        const Layout l = BLayout(bad);
        const byte* d = bad.Data() + l.dir;
        byte* body = bad.Data() + l.payloads + BGet32(d + 12);
        byte* q = body + polys;
        const u32 n = q[24];
        for (u32 k = 0; k < n / 2; ++k)
        {
            for (u32 b = 0; b < 2; ++b)
            {
                const byte t = q[2 * k + b];
                q[2 * k + b] = q[2 * (n - 1 - k) + b];
                q[2 * (n - 1 - k) + b] = t;
            }
        }
        byte* dm = bad.Data() + l.dir;
        BPut32(dm + 20, BChecksum(body, BGet32(dm + 16)));
        NavBlobView view;
        CHECK(BOpen(bad, &view) == Status::Corrupt);
    }
}

TEST_CASE("NavBlob: a directory that lies is refused", "[nav][blob]")
{
    Fixture f;
    const Vector<byte> good = f.Write();
    const Layout l = BLayout(good);
    REQUIRE(l.tiles >= 3);
    const usize dir = l.dir;
    struct Case
    {
        usize at;
        u32 value;
    };
    const Case cases[] = {
        {0 * 24 + 0, 5},             // an agent that does not exist
        {0 * 24 + 4, 99},            // a column outside the grid
        {1 * 24 + 4, 0},             // the second tile repeats the first (not strictly sorted)
        {1 * 24 + 12, 1},            // a payload that does not start where the last ended
        {1 * 24 + 16, 0xFFFFFF00u},  // a payload that runs past the section
        {2 * 24 + 20, 0},            // a wrong checksum
    };
    for (const Case& c : cases)
    {
        Vector<byte> bad;
        for (usize i = 0; i < good.Size(); ++i)
        {
            bad.Push(good[i]);
        }
        BPut32(bad.Data() + dir + c.at, c.value);
        NavBlobView view;
        INFO("directory field at " << c.at);
        CHECK(BOpen(bad, &view) == Status::Corrupt);
    }
}

TEST_CASE("NavBlob: another kind of blob is not a navigation blob", "[nav][blob]")
{
    asset::TypeRegistry types;
    asset::BlobWriter writer(types, asset::types::kHeightMap, asset::ResourceId::FromValue(3));
    Vector<byte> other;
    REQUIRE(writer.Finish(&other).Ok());
    NavBlobView view;
    CHECK(BOpen(other, &view) == Status::Unsupported);
    Vector<byte> junk;
    for (u32 i = 0; i < 300; ++i)
    {
        junk.Push(static_cast<byte>(i * 7));
    }
    CHECK(BOpen(junk, &view) != Status::Ok);
}

TEST_CASE("NavBlob: random damage to a blob never aborts", "[nav][blob]")
{
    Fixture f;
    const Vector<byte> good = f.Write();
    u32 seed = 987654321;
    auto next = [&seed](u32 n)
    {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % n;
    };
    for (u32 round = 0; round < 400; ++round)
    {
        Vector<byte> bad;
        for (usize i = 0; i < good.Size(); ++i)
        {
            bad.Push(good[i]);
        }
        const u32 hits = 1 + next(6);
        for (u32 h = 0; h < hits; ++h)
        {
            bad[next(static_cast<u32>(bad.Size()))] = static_cast<byte>(next(256));
        }
        NavBlobView view;
        if (BOpen(bad, &view) == Status::Ok)
        {
            for (u32 t = 0; t < view.TileCount(); ++t)
            {
                const NavTileView tv = view.Tile(t);
                for (u32 q = 0; q < tv.PolyCount(); ++q)
                {
                    const MeshPoly p = tv.Poly(q);
                    for (u32 k = 0; k < p.count; ++k)
                    {
                        REQUIRE(p.verts[k] < tv.VertexCount());
                        (void)tv.Vertex(p.verts[k]);
                    }
                }
            }
        }
    }
}

TEST_CASE("NavBlob: a flat world and padding that is not zero", "[nav][blob]")
{
    // A world with no height (a flat terrain) is written and read back.
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.25f;
    d.tile_cells = 32;
    d.border_cells = 4;
    TileGrid flat;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 1, 0), Vec3(8, 1, 8)), d, &flat) == Status::Ok);
    asset::TypeRegistry types;
    NavAgentEntry a;
    a.name[0] = 'a';
    Vector<byte> out;
    REQUIRE(WriteBlob(types, asset::ResourceId::FromValue(9), flat, Span<const NavAgentEntry>(&a, 1),
                      Span<const BakedTile>(), &out) == Status::Ok);
    NavBlobView view;
    CHECK(BOpen(out, &view) == Status::Ok);
    // Padding between payloads is zero: a changed padding byte is refused.
    Fixture f;
    Vector<byte> blob = f.Write();
    const Layout l = BLayout(blob);
    bool patched = false;
    for (u32 t = 0; t + 1 < l.tiles && !patched; ++t)
    {
        const byte* e = blob.Data() + l.dir + static_cast<usize>(t) * 24;
        const usize end = BGet32(e + 12) + BGet32(e + 16);
        if (end % 8 != 0)
        {
            blob[l.payloads + end] = 1;
            patched = true;
        }
    }
    // (The fixture's payloads may all be 8-byte multiples; then there is no padding to damage and nothing to check.)
    if (patched)
    {
        CHECK(BOpen(blob, &view) == Status::Corrupt);
    }
}
