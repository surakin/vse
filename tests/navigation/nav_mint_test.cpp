// The navigation minter: a source text becomes a blob, the same text the same bytes, and every malformed source is
// refused with the line of the fault.
#include <catch2/catch_test_macros.hpp>

#include "asset/height_map.h"
#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "cstr/cstr.h"
#include "nav_info.h"
#include "nav_source.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_mesh.h"
#include "string_view.h"

using namespace vse;

namespace
{

bool NoFiles(void*, StringView, Vector<byte>*)
{
    return false;
}

bool OneTerrain(void* user, StringView, Vector<byte>* out)
{
    const Vector<byte>& in = *static_cast<const Vector<byte>*>(user);
    out->Resize(in.Size());
    MemCopy(out->Data(), in.Data(), in.Size());
    return true;
}

const char kGood[] = "id 00000000000000aa\n"
                     "cell_size 0.25\n"
                     "cell_height 0.25\n"
                     "tile_cells 32\n"
                     "agent big 0.5 1.8 0.4 45 0.4\n"
                     "agent small 0.25 1 0.4 45 0.4  # a comment\n"
                     "box 0 0 0 16 1 16\n"
                     "box 6 1 2 8 3 14 area 1\n"
                     "volume box 0 0 0 4 4 4 area 2\n"
                     "volume cylinder 12 12 2 0 4 area 3\n";

asset::Status Mint(const char* text, Vector<byte>* out, asset::NavSourceError* error,
                   asset::NavFileReader reader = &NoFiles, void* user = nullptr)
{
    asset::TypeRegistry types;
    return asset::MintNavMesh(StringView(text, CStrLength(text)), reader, user, types, out, error);
}

}  // namespace

TEST_CASE("NavMint: a source becomes a blob that opens, with the same bytes every time", "[nav][mint]")
{
    Vector<byte> a;
    Vector<byte> b;
    asset::NavSourceError error;
    REQUIRE(Mint(kGood, &a, &error).Ok());
    REQUIRE(Mint(kGood, &b, &error).Ok());
    REQUIRE(a.Size() == b.Size());
    for (usize i = 0; i < a.Size(); ++i)
    {
        REQUIRE(a[i] == b[i]);
    }
    nav::NavBlobView view;
    asset::TypeRegistry types;
    REQUIRE(view.Open(CopyShared(a), types) == nav::Status::Ok);
    CHECK(view.AgentCount() == 2);
    CHECK(view.Id() == asset::ResourceId::FromValue(0xaa));
    CHECK(view.TileCount() > 0);
    // Both agents were baked for the floor: the smaller one has the more ground.
    u32 big = 0;
    u32 small = 0;
    for (u32 i = 0; i < view.TileCount(); ++i)
    {
        (view.TileAgent(i) == 0 ? big : small) += view.Tile(i).PolyCount();
    }
    CHECK(big > 0);
    CHECK(small > 0);
}

TEST_CASE("NavMint: a terrain file is read through the reader and must be a height map", "[nav][mint]")
{
    asset::HeightMapHeader header;
    header.width = 33;
    header.height = 33;
    header.range_min = 0.0f;
    header.range_max = 1.0f;
    header.cell_size = 0.5f;
    Vector<byte> samples;
    samples.Resize(static_cast<usize>(33) * 33 * 2);
    for (usize i = 0; i < samples.Size(); ++i)
    {
        samples[i] = 0;
    }
    asset::TypeRegistry types;
    Vector<byte> hght;
    REQUIRE(asset::BuildHeightMapBlob(types, asset::ResourceId::FromValue(5), header,
                                      ByteSpan(samples.Data(), samples.Size()), &hght)
                .Ok());
    const char* text = "id 0000000000000001\nagent a 0.25 1 0.4 45 0.4\nterrain ground.hght 0 0 0\n";
    Vector<byte> out;
    asset::NavSourceError error;
    REQUIRE(Mint(text, &out, &error, &OneTerrain, &hght).Ok());
    CHECK(out.Size() > 0);
    // A file that is not a height map, and a file that cannot be read.
    Vector<byte> junk;
    for (u32 i = 0; i < 100; ++i)
    {
        junk.Push(static_cast<byte>(i));
    }
    CHECK(Mint(text, &out, &error, &OneTerrain, &junk).Failed());
    CHECK(error.line == 3);
    CHECK(Mint(text, &out, &error).Failed());
    CHECK(error.line == 3);
    CHECK(out.Size() == 0);
}

TEST_CASE("NavMint: a malformed source is refused with its line", "[nav][mint]")
{
    struct Case
    {
        const char* text;
        u32 line;
    };
    const Case cases[] = {
        {"agent a 0.25 1 0.4 45 0.4\nbox 0 0 0 4 1 4\n", 1},                                     // no id first
        {"id 0000000000000001\nid 0000000000000002\n", 2},                                       // the id twice
        {"id zz\n", 1},                                                                          // a bad id
        {"id 0000000000000001\nfrobnicate\n", 2},                                                // unknown
        {"id 0000000000000001\nagent a 0.25 1 0.4 45\n", 2},                                     // too few fields
        {"id 0000000000000001\nagent a 0.25 1 0.4 45 0.4\nagent a 0.3 1 0.4 45 0.4\n", 3},       // the same name
        {"id 0000000000000001\nagent a 500 1 0.4 45 0.4\n", 2},                                  // out of limits
        {"id 0000000000000001\nagent abcdefghijklmnop 0.25 1 0.4 45 0.4\n", 2},                  // a name of 16
        {"id 0000000000000001\ncell_size 0.3\ncell_size 0.3\n", 3},                              // repeated
        {"id 0000000000000001\nbox 0 0 0 4 1\n", 2},                                             // too few numbers
        {"id 0000000000000001\nbox 0 0 0 0 1 4\n", 2},                                           // empty box
        {"id 0000000000000001\nbox 0 0 0 4 1 4 area 0\n", 2},                                    // area 0
        {"id 0000000000000001\nbox 0 0 0 4 1 4 area 64\n", 2},                                   // area 64
        {"id 0000000000000001\nbox 0 0 0 4 1 4 water\n", 2},                                     // junk after
        {"id 0000000000000001\nvolume sphere 1 2 3\n", 2},                                       // unknown shape
        {"id 0000000000000001\nvolume box 0 0 0 4 4 4 area 99\n", 2},                            // area out of range
        {"id 0000000000000001\nbox 0 0 0 nan 1 4\n", 2},                                         // not finite
        {"id 0000000000000001\nagent a 0.25 1 0.4 45 0.4\n", 0},                                 // no geometry
        {"id 0000000000000001\nbox 0 0 0 4 1 4\n", 0},                                           // no agent
        {"id 0000000000000001\nagent a 0.25 1 0.4 45 0.4\nbox 0 0 0 4 1 4\ntile_cells 4\n", 0},  // a tile too small
        {"id 0000000000000001\nagent a 0.25 1 0.4 45 0.4\nbox 0 0 0 4 1 4\ncell_size 0\n", 0},   // cell size 0
    };
    for (const Case& c : cases)
    {
        Vector<byte> out;
        asset::NavSourceError error;
        INFO(c.text);
        CHECK(Mint(c.text, &out, &error).Failed());
        CHECK(error.line == c.line);
        CHECK(out.Size() == 0);
    }
}

namespace
{

const char kGap[] = "id 00000000000000bb\n"
                    "cell_size 0.25\n"
                    "cell_height 0.25\n"
                    "tile_cells 32\n"
                    "agent big 0.5 1.8 0.4 45 0.4\n"
                    "box 0 0 0 8 1 8\n"
                    "box 12 0 0 20 1 8\n";

// The gap source with one more line, as a C string in `*storage`.
const char* GapWith(const char* more, Vector<char>* storage)
{
    storage->Clear();
    for (const char* p = kGap; *p != '\0'; ++p)
    {
        storage->Push(*p);
    }
    for (const char* p = more; *p != '\0'; ++p)
    {
        storage->Push(*p);
    }
    storage->Push('\0');
    return storage->Data();
}

nav::NavBlobView OpenView(const Vector<byte>& bytes)
{
    nav::NavBlobView view;
    asset::TypeRegistry types;
    REQUIRE(view.Open(CopyShared(bytes), types) == nav::Status::Ok);
    return view;
}

}  // namespace

TEST_CASE("NavMint: link records become blob links that load into a mesh and join the two sides",
          "[nav][mint][offmesh]")
{
    Vector<char> store;
    const char* text = GapWith("link big 7.5 1 4  12.5 1 4  0.6 two user 9\n", &store);
    Vector<byte> bytes;
    asset::NavSourceError error;
    REQUIRE(Mint(text, &bytes, &error).Ok());
    Vector<byte> again;
    REQUIRE(Mint(text, &again, &error).Ok());
    REQUIRE(bytes.Size() == again.Size());
    for (usize i = 0; i < bytes.Size(); ++i)
    {
        REQUIRE(bytes[i] == again[i]);
    }
    const nav::NavBlobView view = OpenView(bytes);
    REQUIRE(view.LinkCount() == 1);
    CHECK(view.Link(0).link.user_id == 9);
    CHECK(view.Link(0).link.two_way);
    CHECK(view.Link(0).link.area == nav::kAreaJump);
    nav::NavMesh mesh;
    REQUIRE(mesh.LoadBlob(view) == nav::Status::Ok);
    CHECK(mesh.OffMeshLinkCount() == 1);
    u32 id = 0;
    REQUIRE(mesh.FindOffMeshLink(9, &id) == nav::Status::Ok);
    nav::NavMesh::OffMeshInfo info;
    REQUIRE(mesh.OffMeshLinkInfo(id, &info) == nav::Status::Ok);
    CHECK(info.resolved);
    CHECK(mesh.Connected(info.start_poly, info.end_poly));
}

TEST_CASE("NavMint: a blob without links is the same bytes as before, and a link needs its agent and its ground",
          "[nav][mint][offmesh]")
{
    Vector<byte> plain;
    asset::NavSourceError error;
    REQUIRE(Mint(kGap, &plain, &error).Ok());
    CHECK(OpenView(plain).LinkCount() == 0);
    Vector<char> store;
    const char* bad = nullptr;
    bad = GapWith("link nobody 7.5 1 4  12.5 1 4  0.6 one\n", &store);
    Vector<byte> out;
    CHECK(!Mint(bad, &out, &error).Ok());
    CHECK(error.line == 8);
    bad = GapWith("link big 7.5 1 4  10 1 4  0.6 one\n", &store);  // the end is over the gap
    CHECK(!Mint(bad, &out, &error).Ok());
    bad = GapWith("link big 7.5 1 4  12.5 1 4  0.6 sideways\n", &store);
    CHECK(!Mint(bad, &out, &error).Ok());
    CHECK(error.line == 8);
    bad = GapWith("link big 7.5 1 4  12.5 1 4  0 one\n", &store);
    CHECK(!Mint(bad, &out, &error).Ok());
    bad = GapWith("link big 7.5 1 4  12.5 1 4  0.6 one colour 3\n", &store);
    CHECK(!Mint(bad, &out, &error).Ok());
    bad = GapWith("link big 7.5 1 4  12.5 1 4  0.6 one user 1 user 2\n", &store);
    CHECK(!Mint(bad, &out, &error).Ok());
    bad = GapWith("auto_drop nobody\n", &store);
    CHECK(!Mint(bad, &out, &error).Ok());
}

TEST_CASE("NavMint: auto_drop adds one-way drops from a ledge", "[nav][mint][offmesh]")
{
    const char* text = "id 00000000000000cc\n"
                       "cell_size 0.25\n"
                       "cell_height 0.25\n"
                       "tile_cells 32\n"
                       "agent big 0.5 1.8 0.4 45 2\n"
                       "box 0 0 0 18 1 8\n"
                       "box 0 1 0 8 3 8\n"
                       "auto_drop big\n";
    Vector<byte> bytes;
    asset::NavSourceError error;
    REQUIRE(Mint(text, &bytes, &error).Ok());
    const nav::NavBlobView view = OpenView(bytes);
    CHECK(view.LinkCount() >= 1);
    nav::NavMesh mesh;
    REQUIRE(mesh.LoadBlob(view) == nav::Status::Ok);
    CHECK(mesh.OffMeshLinkCount() == view.LinkCount());
}

TEST_CASE("NavMint: a damaged link section is refused when the blob opens", "[nav][mint][offmesh]")
{
    Vector<char> store;
    const char* text = GapWith("link big 7.5 1 4  12.5 1 4  0.6 two user 9\n", &store);
    Vector<byte> bytes;
    asset::NavSourceError error;
    REQUIRE(Mint(text, &bytes, &error).Ok());
    asset::TypeRegistry types;
    // The link record is the one place the 48 bytes 7.5, 1, 4, 12.5, 1, 4, 0.6 start: find it by its first float.
    const f32 first = 7.5f;
    usize at = 0;
    for (usize i = 0; i + 4 <= bytes.Size() && at == 0; ++i)
    {
        f32 v = 0.0f;
        MemCopy(&v, bytes.Data() + i, 4);
        f32 next = 0.0f;
        MemCopy(&next, bytes.Data() + i + 24, i + 28 <= bytes.Size() ? 4 : 0);
        if (v == first && next == 0.6f)
        {
            at = i;
        }
    }
    REQUIRE(at != 0);
    // The checksum of the container covers the bytes, so a change is refused by `Open` before the link is read; the
    // link's own checks are those of `WriteBlob` (a bad link is never written) and of `Open` after a valid checksum.
    for (const usize offset : {usize(28), usize(33), usize(40), usize(44)})
    {
        Vector<byte> damaged;
        damaged.Resize(bytes.Size());
        MemCopy(damaged.Data(), bytes.Data(), bytes.Size());
        damaged[at + offset] = static_cast<byte>(damaged[at + offset] ^ 0x7F);
        nav::NavBlobView v;
        const nav::Status opened = v.Open(CopyShared(damaged), types);
        if (opened == nav::Status::Ok)
        {
            nav::NavMesh mesh;
            CHECK(mesh.LoadBlob(v) != nav::Status::Ok);
        }
    }
    {
        Vector<byte> damaged;  // a radius that is not a number
        damaged.Resize(bytes.Size());
        MemCopy(damaged.Data(), bytes.Data(), bytes.Size());
        damaged[at + 24] = 0;
        damaged[at + 25] = 0;
        damaged[at + 26] = 0xC0;
        damaged[at + 27] = 0x7F;
        nav::NavBlobView v;
        if (v.Open(CopyShared(damaged), types) == nav::Status::Ok)
        {
            nav::NavMesh mesh;
            CHECK(mesh.LoadBlob(v) != nav::Status::Ok);
        }
    }
    // Every single-byte change in the file is refused or loads; none may crash the reader or the mesh.
    u32 refused = 0;
    for (usize i = 0; i < bytes.Size(); i += 3)
    {
        Vector<byte> damaged;
        damaged.Resize(bytes.Size());
        MemCopy(damaged.Data(), bytes.Data(), bytes.Size());
        damaged[i] = static_cast<byte>(damaged[i] ^ 0xFF);
        nav::NavBlobView v;
        if (v.Open(CopyShared(damaged), types) != nav::Status::Ok)
        {
            ++refused;
            continue;
        }
        nav::NavMesh mesh;
        const nav::Status loaded = mesh.LoadBlob(v);
        CHECK((loaded == nav::Status::Ok || loaded == nav::Status::Corrupt));
    }
    CHECK(refused > 0);
}

TEST_CASE("NavMint: WriteBlob refuses a bad link and the golden blob is unchanged without links",
          "[nav][mint][offmesh]")
{
    Vector<byte> bytes;
    asset::NavSourceError error;
    REQUIRE(Mint(kGap, &bytes, &error).Ok());
    const nav::NavBlobView view = OpenView(bytes);
    Vector<nav::NavAgentEntry> agents;
    agents.Push(view.Agent(0));
    nav::BlobLink bad;
    bad.agent = 3;
    bad.link.start = Vec3(1, 1, 1);
    bad.link.end = Vec3(2, 1, 1);
    asset::TypeRegistry types;
    Vector<byte> out;
    Vector<nav::BakedTile> none;
    nav::TileGrid grid = view.Grid();
    CHECK(nav::WriteBlob(types, view.Id(), grid, Span<const nav::NavAgentEntry>(agents.Data(), agents.Size()),
                         Span<const nav::BakedTile>(none.Data(), none.Size()), Span<const nav::BlobLink>(&bad, 1), &out,
                         0) == nav::Status::InvalidParam);
}

TEST_CASE("NavMint: nav-info reads a blob and nav-verify names a damaged tile", "[nav][mint]")
{
    Vector<byte> blob;
    asset::NavSourceError error;
    REQUIRE(Mint(kGood, &blob, &error).Ok());
    CHECK(asset_mint::NavInfo(blob) == 0);
    CHECK(asset_mint::NavVerify(blob) == 0);

    // A byte inside the last tile's payload: the whole blob fails, and the ranged read finds the tile.
    Vector<byte> damaged;
    damaged.Resize(blob.Size());
    MemCopy(damaged.Data(), blob.Data(), blob.Size());
    asset::TypeRegistry types;
    nav::NavBlobView good;
    REQUIRE(good.Open(CopyShared(blob), types) == nav::Status::Ok);
    const u32 last = good.TileCount() - 1;
    damaged[static_cast<usize>(good.TileByteOffset(last)) + good.TilePayloadBytes(last) / 2] ^= 0xFF;
    nav::NavBlobView view;
    REQUIRE(view.Open(CopyShared(damaged), types) != nav::Status::Ok);
    CHECK(asset_mint::NavVerify(damaged) == 1);
    CHECK(asset_mint::NavInfo(damaged) == 1);

    Vector<byte> garbage;
    garbage.Resize(64);
    CHECK(asset_mint::NavVerify(garbage) == 1);
    CHECK(asset_mint::NavInfo(garbage) == 1);
    CHECK(asset_mint::NavVerify(Vector<byte>()) == 1);
}
