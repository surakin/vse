#include "nav_info.h"

#include "asset/backend.h"
#include "asset/resource_type.h"
#include "containers/shared_bytes.h"
#include "cstr/mem_ops.h"
#include "log/output.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_mesh.h"

namespace vse::asset_mint
{

namespace
{

using namespace nav;

// A resource over the bytes of a file.
class FileBytesReader : public asset::ResourceReader
{
public:
    explicit FileBytesReader(const Vector<byte>* bytes) : bytes_(bytes) {}

    u64 Size() const override { return bytes_->Size(); }
    asset::Status ReadAt(u64 offset, void* buffer, usize length) override
    {
        if (offset > bytes_->Size() || length > bytes_->Size() - offset)
        {
            return asset::Status::Make(asset::ErrorCode::Invalid, "a read outside the resource");
        }
        if (length != 0)
        {
            MemCopy(buffer, bytes_->Data() + offset, length);
        }
        return asset::Status::Success();
    }

private:
    const Vector<byte>* bytes_;
};

const char* NavStatusText(Status status)
{
    switch (status)
    {
    case Status::Ok: return "ok";
    case Status::Unsupported: return "unsupported type or version";
    case Status::Corrupt: return "corrupt";
    default: return "invalid";
    }
}

}  // namespace

int NavInfo(const Vector<byte>& bytes)
{
    asset::TypeRegistry types;
    NavBlobView view;
    const Status opened = view.Open(CopyShared(bytes), types);
    if (opened != Status::Ok)
    {
        out::PrintError("asset_mint: not a navigation blob this tool can read: %s\n", NavStatusText(opened));
        return 1;
    }
    NavMesh mesh;
    const Status loaded = mesh.LoadBlob(view);
    if (loaded != Status::Ok)
    {
        out::PrintError("asset_mint: the mesh could not be made from the blob: %s\n", NavStatusText(loaded));
        return 1;
    }
    const TileGrid& grid = view.Grid();
    out::Print("bytes %u\ntiles %u\npolygons %u\nlinks %u\nagent types %u\n", static_cast<unsigned>(bytes.Size()),
               static_cast<unsigned>(view.TileCount()), static_cast<unsigned>(mesh.PolyCount()),
               static_cast<unsigned>(view.LinkCount()), static_cast<unsigned>(view.AgentCount()));
    for (u32 a = 0; a < view.AgentCount(); ++a)
    {
        const NavAgentEntry& entry = view.Agent(a);
        out::Print("agent %u %s radius %.3f height %.3f climb %.3f slope %.1f drop %.3f\n", static_cast<unsigned>(a),
                   entry.name, static_cast<double>(entry.agent.radius), static_cast<double>(entry.agent.height),
                   static_cast<double>(entry.agent.max_climb), static_cast<double>(entry.agent.max_slope_degrees),
                   static_cast<double>(entry.agent.max_drop));
    }
    usize memory = 0;
    for (u32 i = 0; i < view.TileCount(); ++i)
    {
        const NavTileView tile = view.Tile(i);
        const TileCoord at = view.TileAt(i);
        const usize held = mesh.TileBytes(view.TileAgent(i), at);
        memory += held;
        out::Print("tile agent %u at %d,%d polygons %u vertices %u detail %u stored %u loaded %u\n",
                   static_cast<unsigned>(view.TileAgent(i)), static_cast<int>(at.x), static_cast<int>(at.z),
                   static_cast<unsigned>(tile.PolyCount()), static_cast<unsigned>(tile.VertexCount()),
                   static_cast<unsigned>(tile.DetailPolyCount()), static_cast<unsigned>(view.TilePayloadBytes(i)),
                   static_cast<unsigned>(held));
    }
    out::Print("grid %ux%u tiles, loaded memory %u bytes\n", static_cast<unsigned>(grid.TilesX()),
               static_cast<unsigned>(grid.TilesZ()), static_cast<unsigned>(memory));
    return 0;
}

int NavVerify(const Vector<byte>& bytes)
{
    asset::TypeRegistry types;
    NavBlobView whole;
    if (whole.Open(CopyShared(bytes), types) == Status::Ok)
    {
        NavMesh mesh;
        const Status loaded = mesh.LoadBlob(whole);
        if (loaded != Status::Ok)
        {
            out::PrintError("failed: the blob opens but its mesh cannot be made: %s\n", NavStatusText(loaded));
            return 1;
        }
        out::Print("ok: %u tiles\n", static_cast<unsigned>(whole.TileCount()));
        return 0;
    }
    FileBytesReader reader(&bytes);
    NavBlobView ranged;
    const Status directory = ranged.OpenRanged(&reader, types);
    if (directory != Status::Ok)
    {
        out::PrintError("failed: the directory does not open: %s\n", NavStatusText(directory));
        return 1;
    }
    u32 failed = 0;
    for (u32 i = 0; i < ranged.TileCount(); ++i)
    {
        Vector<byte> storage;
        NavTileView tile;
        const Status status = ranged.ReadTile(&reader, i, &storage, &tile);
        if (status != Status::Ok)
        {
            const TileCoord at = ranged.TileAt(i);
            out::PrintError("failed: tile %u (agent %u at %d,%d): %s\n", static_cast<unsigned>(i),
                            static_cast<unsigned>(ranged.TileAgent(i)), static_cast<int>(at.x), static_cast<int>(at.z),
                            NavStatusText(status));
            ++failed;
        }
    }
    if (failed == 0)
    {
        out::PrintError("failed: the whole blob does not open although every tile reads (a section outside the "
                        "directory is damaged)\n");
    }
    return 1;
}

}  // namespace vse::asset_mint
