#include "navigation/refs.h"

namespace vse::nav
{

Status TileRef::Make(u32 salt, u32 tile, TileRef* out)
{
    out->value = 0;
    if (salt == 0 || salt > kMaxSalt || tile >= kMaxTiles)
    {
        return Status::InvalidParam;
    }
    out->value = (static_cast<u64>(salt) << 24) | tile;
    return Status::Ok;
}

Status PolyRef::Make(u32 salt, u32 tile, u32 poly, PolyRef* out)
{
    out->value = 0;
    if (salt == 0 || salt > kMaxSalt || tile >= kMaxTiles || poly >= kMaxPolysPerTile)
    {
        return Status::InvalidParam;
    }
    out->value = (static_cast<u64>(salt) << 48) | (static_cast<u64>(tile) << 24) | poly;
    return Status::Ok;
}

TileRef PolyRef::ToTileRef() const
{
    TileRef ref;
    if (IsValid())
    {
        ref.value = (static_cast<u64>(Salt()) << 24) | Tile();
    }
    return ref;
}

NodeRef NodeRef::Make(u32 run, u32 node)
{
    NodeRef ref;
    if (run != 0)
    {
        ref.value = (static_cast<u64>(run) << 32) | node;
    }
    return ref;
}

}  // namespace vse::nav
