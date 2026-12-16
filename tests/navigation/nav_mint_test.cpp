// The navigation minter: a source text becomes a blob, the same text the same bytes, and every malformed source is
// refused with the line of the fault.
#include <catch2/catch_test_macros.hpp>

#include "asset/height_map.h"
#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "cstr/cstr.h"
#include "nav_source.h"
#include "navigation/nav_blob.h"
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
