#include <catch2/catch_test_macros.hpp>

#include "cstr/mem_ops.h"
#include "io/file.h"
#include "io/path.h"
#include "renderer/smaa_tables.inc"
#include "tables.h"

using namespace vse;
using namespace vse::smaa_mint;

namespace
{

// The byte of channel `channel` of texel (i, j) of the tile in slot (column, row) of the first band.
u8 Texel(const Vector<u8>& table, u32 column, u32 row, u32 i, u32 j, u32 channel)
{
    return table[(static_cast<usize>(16 * row + j) * kAreaWidth + 16 * column + i) * 2 + channel];
}

}  // namespace

TEST_CASE("The SMAA tables have their published sizes and are the same on every run", "[smaa]")
{
    const Vector<u8> area = MakeAreaTable();
    const Vector<u8> search = MakeSearchTable();
    CHECK(area.Size() == 179200);
    CHECK(search.Size() == 1024);
    const Vector<u8> again = MakeAreaTable();
    CHECK(MemCompare(area.Data(), again.Data(), area.Size()) == 0);
}

TEST_CASE("The committed SMAA tables are what the mint computes", "[smaa]")
{
    const Vector<u8> area = MakeAreaTable();
    const Vector<u8> search = MakeSearchTable();
    REQUIRE(area.Size() == sizeof(renderer::kSmaaAreaTable));
    REQUIRE(search.Size() == sizeof(renderer::kSmaaSearchTable));
    CHECK(MemCompare(area.Data(), renderer::kSmaaAreaTable, area.Size()) == 0);
    CHECK(MemCompare(search.Data(), renderer::kSmaaSearchTable, search.Size()) == 0);
}

TEST_CASE("The SMAA area table is empty where nothing crosses and mirrors where the patterns do", "[smaa]")
{
    const Vector<u8> area = MakeAreaTable();
    u32 wrong = 0;
    for (u32 j = 0; j < 16; ++j)
    {
        for (u32 i = 0; i < 16; ++i)
        {
            // Pattern 0 (slot 0, 0): no crossing edges.
            wrong += Texel(area, 0, 0, i, j, 0) != 0 || Texel(area, 0, 0, i, j, 1) != 0 ? 1u : 0u;
            // Patterns 1 (slot 3, 0) and 2 (slot 0, 3) are each other seen from the other end.
            wrong += Texel(area, 3, 0, i, j, 0) != Texel(area, 0, 3, j, i, 0) ? 1u : 0u;
            wrong += Texel(area, 3, 0, i, j, 1) != Texel(area, 0, 3, j, i, 1) ? 1u : 0u;
            // Patterns 1 and 4 (slot 1, 0) are each other upside down: the two sides swap.
            wrong += Texel(area, 3, 0, i, j, 0) != Texel(area, 1, 0, i, j, 1) ? 1u : 0u;
            wrong += Texel(area, 3, 0, i, j, 1) != Texel(area, 1, 0, i, j, 0) ? 1u : 0u;
        }
    }
    CHECK(wrong == 0);
    // A crossing edge above one end does cover something.
    CHECK(Texel(area, 3, 0, 0, 0, 0) + Texel(area, 3, 0, 0, 0, 1) > 0);
}
