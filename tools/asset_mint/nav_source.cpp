#include "nav_source.h"

#include "asset/height_map.h"
#include "containers/shared_bytes.h"
#include "cstr/cstr.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"
#include "navigation/nav_bake.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_geometry.h"
#include "navigation/nav_mesh.h"
#include "source_text.h"

namespace vse::asset
{
namespace
{

Status NsFail(NavSourceError* error, u32 line, const char* message)
{
    error->line = line;
    FormatTo(error->message.Data(), error->message.Size(), "%s", message);
    return Status::Make(ErrorCode::Invalid, "the navigation source is invalid");
}

// A solid box as twelve triangles with outward normals (counter-clockwise seen from outside).
class NavBoxSource final : public nav::GeometrySource
{
public:
    NavBoxSource(const Vec3& lo, const Vec3& hi, nav::AreaId area) : lo_(lo), hi_(hi), area_(area) {}

    nav::Status GetBounds(Aabb* out) const override
    {
        *out = Aabb::FromMinMax(lo_, hi_);
        return nav::Status::Ok;
    }

    nav::Status Emit(const Aabb& bound, u32 source, nav::TriangleSet* out) const override
    {
        if (Intersection(bound, Aabb::FromMinMax(lo_, hi_)).IsEmpty())
        {
            return nav::Status::Ok;
        }
        const Vec3 a(lo_.x, lo_.y, lo_.z);
        const Vec3 b(hi_.x, lo_.y, lo_.z);
        const Vec3 c(hi_.x, lo_.y, hi_.z);
        const Vec3 d(lo_.x, lo_.y, hi_.z);
        const Vec3 e(lo_.x, hi_.y, lo_.z);
        const Vec3 f(hi_.x, hi_.y, lo_.z);
        const Vec3 g(hi_.x, hi_.y, hi_.z);
        const Vec3 h(lo_.x, hi_.y, hi_.z);
        // Quads by their four corners, counter-clockwise from outside: top, bottom, -X, +X, -Z, +Z.
        const Vec3 quads[6][4] = {{e, h, g, f}, {a, b, c, d}, {a, d, h, e}, {b, f, g, c}, {a, e, f, b}, {d, c, g, h}};
        u32 index = 0;
        for (const auto& q : quads)
        {
            for (u32 t = 0; t < 2; ++t)
            {
                const Vec3& p0 = q[0];
                const Vec3& p1 = q[t == 0 ? 1 : 2];
                const Vec3& p2 = q[t == 0 ? 2 : 3];
                const nav::Status s = out->Add(p0, p1, p2, area_, source, index);
                if (s != nav::Status::Ok)
                {
                    return s;
                }
                ++index;
            }
        }
        return nav::Status::Ok;
    }

private:
    Vec3 lo_;
    Vec3 hi_;
    nav::AreaId area_;
};

struct Geometry
{
    bool terrain = false;
    Array<char, 256> file = {};
    Vec3 a;
    Vec3 b;
    nav::AreaId area = nav::kAreaGround;
    u32 line = 0;
};

bool Number(StringView t, f32* out)
{
    return srctext::ParseFloat(t, out);
}

}  // namespace

Status MintNavMesh(StringView text, NavFileReader reader, void* user, const TypeRegistry& types, Vector<byte>* out,
                   NavSourceError* error, u32 target)
{
    out->Clear();
    *error = NavSourceError();
    ResourceId id;
    bool have_id = false;
    nav::TileGridDesc desc;
    Vector<nav::NavAgentEntry> agents;
    Vector<Geometry> geometry;
    Vector<nav::AreaVolume> volumes;
    Vector<nav::BlobLink> links;
    Vector<StringView> link_agent_names;
    Vector<u32> link_lines;
    Vector<StringView> drop_agent_names;
    Vector<u32> drop_lines;
    bool seen_cell = false;
    bool seen_height = false;
    bool seen_tile = false;
    bool seen_border = false;
    u32 line_number = 0;
    usize pos = 0;
    while (pos < text.Length())
    {
        usize end = pos;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        ++line_number;
        const srctext::LineTokens t = srctext::Tokenize(text.Substring(pos, end - pos));
        pos = end + 1;
        if (t.count == 0 && !t.overflow)
        {
            continue;
        }
        if (t.overflow)
        {
            return NsFail(error, line_number, "too many fields on the line");
        }
        const StringView kind = t.tokens[0];
        if (kind == StringView("id"))
        {
            if (have_id)
            {
                return NsFail(error, line_number, "the id is given twice");
            }
            if (t.count != 2 || ParseResourceId(t.tokens[1], &id).Failed())
            {
                return NsFail(error, line_number, "id needs one 16-digit hex resource id");
            }
            have_id = true;
            continue;
        }
        if (!have_id)
        {
            return NsFail(error, line_number, "the id line must come first (asset_mint adopt writes it)");
        }
        if (kind == StringView("cell_size") || kind == StringView("cell_height"))
        {
            bool* seen = kind == StringView("cell_size") ? &seen_cell : &seen_height;
            f32 v = 0.0f;
            if (*seen || t.count != 2 || !Number(t.tokens[1], &v))
            {
                return NsFail(error, line_number, "a cell size is repeated or is not a number");
            }
            *seen = true;
            (kind == StringView("cell_size") ? desc.cell_size : desc.cell_height) = v;
        }
        else if (kind == StringView("tile_cells") || kind == StringView("border_cells"))
        {
            bool* seen = kind == StringView("tile_cells") ? &seen_tile : &seen_border;
            u32 v = 0;
            if (*seen || t.count != 2 || !srctext::ParseUnsigned(t.tokens[1], &v))
            {
                return NsFail(error, line_number, "a cell count is repeated or is not an unsigned number");
            }
            *seen = true;
            (kind == StringView("tile_cells") ? desc.tile_cells : desc.border_cells) = v;
        }
        else if (kind == StringView("agent"))
        {
            nav::NavAgentEntry e;
            if (t.count != 7 || t.tokens[1].Length() == 0 || t.tokens[1].Length() > nav::kMaxAgentNameLength ||
                !Number(t.tokens[2], &e.agent.radius) || !Number(t.tokens[3], &e.agent.height) ||
                !Number(t.tokens[4], &e.agent.max_climb) || !Number(t.tokens[5], &e.agent.max_slope_degrees) ||
                !Number(t.tokens[6], &e.agent.max_drop))
            {
                return NsFail(error, line_number, "agent needs a name of 1 to 15 characters and five numbers");
            }
            MemCopy(e.name, t.tokens[1].Data(), t.tokens[1].Length());
            if (nav::Validate(e.agent) != nav::Status::Ok)
            {
                return NsFail(error, line_number, "an agent value is outside its limits");
            }
            for (const nav::NavAgentEntry& o : agents)
            {
                if (StringView(o.name, CStrLength(o.name)) == t.tokens[1])
                {
                    return NsFail(error, line_number, "an agent name is used twice");
                }
            }
            if (agents.Size() == nav::kMaxAgentTypes)
            {
                return NsFail(error, line_number, "more than eight agents");
            }
            agents.Push(e);
        }
        else if (kind == StringView("terrain") || kind == StringView("box"))
        {
            const bool terrain = kind == StringView("terrain");
            const usize numbers = terrain ? 3 : 6;
            usize at = terrain ? 2 : 1;
            Geometry g;
            g.terrain = terrain;
            g.line = line_number;
            if (t.count < 1 + (terrain ? 1u : 0u) + numbers)
            {
                return NsFail(error, line_number, "too few fields");
            }
            f32 v[6] = {};
            for (usize k = 0; k < numbers; ++k)
            {
                if (!Number(t.tokens[at + k], &v[k]))
                {
                    return NsFail(error, line_number, "a number does not parse as a finite number");
                }
            }
            at += numbers;
            if (at != t.count)
            {
                u32 area = 0;
                if (t.count != at + 2 || t.tokens[at] != StringView("area") ||
                    !srctext::ParseUnsigned(t.tokens[at + 1], &area) || area == 0 || area >= nav::kMaxAreas)
                {
                    return NsFail(error, line_number, "the end of the line is not `area N` with N from 1 to 63");
                }
                g.area = static_cast<nav::AreaId>(area);
            }
            if (terrain)
            {
                if (t.tokens[1].Length() > 255)
                {
                    return NsFail(error, line_number, "a file name is longer than 255 bytes");
                }
                MemCopy(g.file.Data(), t.tokens[1].Data(), t.tokens[1].Length());
                g.a = Vec3(v[0], v[1], v[2]);
            }
            else
            {
                if (!(v[3] > v[0]) || !(v[4] > v[1]) || !(v[5] > v[2]))
                {
                    return NsFail(error, line_number, "a box's maximum is not above its minimum");
                }
                g.a = Vec3(v[0], v[1], v[2]);
                g.b = Vec3(v[3], v[4], v[5]);
            }
            geometry.Push(Move(g));
        }
        else if (kind == StringView("link"))
        {
            // link <agent> sx sy sz ex ey ez radius one|two [area N] [flags N] [user N]
            nav::BlobLink bl;
            f32 v[7] = {};
            bool ok = t.count >= 10 && (t.tokens[9] == StringView("one") || t.tokens[9] == StringView("two"));
            for (usize k = 0; ok && k < 7; ++k)
            {
                ok = Number(t.tokens[2 + k], &v[k]);
            }
            if (ok)
            {
                bl.link.start = Vec3(v[0], v[1], v[2]);
                bl.link.end = Vec3(v[3], v[4], v[5]);
                bl.link.radius = v[6];
                bl.link.two_way = t.tokens[9] == StringView("two");
            }
            bool seen_area = false;
            bool seen_flags = false;
            bool seen_user = false;
            for (usize at = 10; ok && at < t.count; at += 2)
            {
                u32 n = 0;
                ok = at + 1 < t.count && srctext::ParseUnsigned(t.tokens[at + 1], &n);
                if (ok && t.tokens[at] == StringView("area") && n < nav::kMaxAreas && !seen_area)
                {
                    seen_area = true;
                    bl.link.area = static_cast<nav::AreaId>(n);
                }
                else if (ok && t.tokens[at] == StringView("flags") && n <= 0xFFFFu && !seen_flags)
                {
                    seen_flags = true;
                    bl.link.flags = static_cast<u16>(n);
                }
                else if (ok && t.tokens[at] == StringView("user") && !seen_user)
                {
                    seen_user = true;
                    bl.link.user_id = n;
                }
                else
                {
                    ok = false;
                }
            }
            if (!ok || nav::Validate(bl.link) != nav::Status::Ok)
            {
                return NsFail(error, line_number, "a link is malformed or has numbers outside its limits");
            }
            if (links.Size() >= nav::kMaxOffMeshLinks)
            {
                return NsFail(error, line_number, "too many links");
            }
            bl.agent = 0;
            links.Push(bl);
            link_agent_names.Push(t.tokens[1]);
            link_lines.Push(line_number);
        }
        else if (kind == StringView("auto_drop"))
        {
            if (t.count != 2)
            {
                return NsFail(error, line_number, "auto_drop needs one agent name");
            }
            drop_agent_names.Push(t.tokens[1]);
            drop_lines.Push(line_number);
        }
        else if (kind == StringView("volume"))
        {
            nav::AreaVolume vol;
            f32 v[6] = {};
            u32 area = 0;
            bool ok = t.count >= 2;
            if (ok && t.tokens[1] == StringView("box"))
            {
                ok = t.count == 10 && t.tokens[8] == StringView("area") && srctext::ParseUnsigned(t.tokens[9], &area);
                for (usize k = 0; ok && k < 6; ++k)
                {
                    ok = Number(t.tokens[2 + k], &v[k]);
                }
                ok = ok && nav::MakeBoxVolume(Aabb::FromMinMax(Vec3(v[0], v[1], v[2]), Vec3(v[3], v[4], v[5])),
                                              static_cast<nav::AreaId>(area), &vol) == nav::Status::Ok;
            }
            else if (ok && t.tokens[1] == StringView("cylinder"))
            {
                ok = t.count == 9 && t.tokens[7] == StringView("area") && srctext::ParseUnsigned(t.tokens[8], &area);
                for (usize k = 0; ok && k < 5; ++k)
                {
                    ok = Number(t.tokens[2 + k], &v[k]);
                }
                ok = ok && nav::MakeCylinderVolume(Vec3(v[0], 0.0f, v[1]), v[2], v[3], v[4],
                                                   static_cast<nav::AreaId>(area), &vol) == nav::Status::Ok;
            }
            else
            {
                ok = false;
            }
            if (!ok || area >= nav::kMaxAreas)
            {
                return NsFail(error, line_number, "a volume is malformed or has numbers outside its limits");
            }
            volumes.Push(vol);
        }
        else
        {
            return NsFail(error, line_number, "an unknown record");
        }
    }
    if (!have_id)
    {
        return NsFail(error, 0, "the id line is missing (asset_mint adopt writes it)");
    }
    if (agents.Size() == 0 || geometry.Size() == 0)
    {
        return NsFail(error, 0, "a navigation source needs an agent and some geometry");
    }
    const auto agent_index = [&](StringView name, u32* index)
    {
        for (u32 a = 0; a < agents.Size(); ++a)
        {
            if (StringView(agents[a].name, CStrLength(agents[a].name)) == name)
            {
                *index = a;
                return true;
            }
        }
        return false;
    };
    for (usize i = 0; i < links.Size(); ++i)
    {
        if (!agent_index(link_agent_names[i], &links[i].agent))
        {
            return NsFail(error, link_lines[i], "a link names an agent that is not declared");
        }
    }
    Vector<u32> drop_agents;
    for (usize i = 0; i < drop_agent_names.Size(); ++i)
    {
        u32 a = 0;
        if (!agent_index(drop_agent_names[i], &a))
        {
            return NsFail(error, drop_lines[i], "auto_drop names an agent that is not declared");
        }
        drop_agents.Push(a);
    }
    // Geometry.
    Vector<UniquePtr<HeightMapView>> maps;
    Vector<UniquePtr<nav::GeometrySource>> sources;
    nav::GeometryList list;
    for (const Geometry& g : geometry)
    {
        if (g.terrain)
        {
            Vector<byte> bytes;
            if (!reader(user, StringView(g.file.Data(), CStrLength(g.file.Data())), &bytes))
            {
                return NsFail(error, g.line, "the terrain file could not be read");
            }
            UniquePtr<HeightMapView> view = MakeUnique<HeightMapView>();
            if (view->Open(CopyShared(bytes), types).Failed())
            {
                return NsFail(error, g.line, "the terrain file is not a height map blob");
            }
            UniquePtr<nav::GeometrySource> source = MakeUnique<nav::HeightMapSource>(view.Get(), g.a, g.area);
            sources.Push(Move(source));
            maps.Push(Move(view));
        }
        else
        {
            UniquePtr<nav::GeometrySource> source = MakeUnique<NavBoxSource>(g.a, g.b, g.area);
            sources.Push(Move(source));
        }
        list.Add(sources[sources.Size() - 1].Get());
    }
    Aabb world;
    if (list.GetBounds(&world) != nav::Status::Ok)
    {
        return NsFail(error, 0, "the geometry has no bounds");
    }
    nav::TileGrid grid;
    if (nav::TileGrid::Create(world, desc, &grid) != nav::Status::Ok)
    {
        return NsFail(error, 0,
                      "the tile grid is refused: a cell setting is outside its limits or the world is too big");
    }
    nav::TriangleSet triangles;
    if (list.Emit(Expand(world, grid.BorderWidth() + grid.TileWidth()), &triangles) != nav::Status::Ok)
    {
        return NsFail(error, 0, "the geometry could not be read");
    }
    nav::TileBins bins;
    if (nav::BinTriangles(grid, triangles, nullptr, &bins) != nav::Status::Ok)
    {
        return NsFail(error, 0, "the triangles could not be sorted into tiles (over the budget)");
    }
    Vector<nav::BakedTile> tiles;
    for (u32 a = 0; a < agents.Size(); ++a)
    {
        for (u32 index = 0; index < grid.TileCount(); ++index)
        {
            if (bins.Triangles(index).Size() == 0)
            {
                continue;
            }
            nav::BakedTile baked;
            baked.agent = a;
            const nav::Status s = nav::BakeTileMesh(
                grid, grid.CoordOf(index), triangles, bins.Triangles(index), agents[a].agent,
                Span<const nav::AreaVolume>(volumes.Data(), volumes.Size()), nav::BakeOptions(), &baked.mesh);
            if (s != nav::Status::Ok)
            {
                return NsFail(error, 0, "a tile could not be baked (over its budget)");
            }
            tiles.Push(Move(baked));
        }
    }
    const auto write = [&](Vector<byte>* dest)
    {
        return nav::WriteBlob(types, id, grid, Span<const nav::NavAgentEntry>(agents.Data(), agents.Size()),
                              Span<const nav::BakedTile>(tiles.Data(), tiles.Size()),
                              Span<const nav::BlobLink>(links.Data(), links.Size()), dest, target);
    };
    if (links.Size() > 0 || drop_agents.Size() > 0)
    {
        // A link whose ends land on no surface is a mistake in the source: say so rather than ship a dead link.
        // Drops are found on the baked mesh itself, then written as ordinary links.
        Vector<byte> first;
        if (write(&first) != nav::Status::Ok)
        {
            return NsFail(error, 0, "the blob could not be written");
        }
        nav::NavBlobView view;
        nav::NavMesh mesh;
        if (view.Open(CopyShared(first), types) != nav::Status::Ok || mesh.LoadBlob(view) != nav::Status::Ok)
        {
            return NsFail(error, 0, "a link of the source lands on no walkable surface");
        }
        Vector<u32> before;
        mesh.OffMeshLinkIds(&before);
        for (const u32 a : drop_agents)
        {
            u32 added = 0;
            if (mesh.GenerateDropLinks(a, &added) != nav::Status::Ok)
            {
                return NsFail(error, 0, "the drop links could not be generated (over the budget)");
            }
        }
        Vector<u32> ids;
        mesh.OffMeshLinkIds(&ids);
        for (const u32 link_id : ids)  // the generated ones are the ids that were not there before
        {
            bool old = false;
            for (const u32 b : before)
            {
                old = old || b == link_id;
            }
            nav::NavMesh::OffMeshInfo info;
            if (!old && mesh.OffMeshLinkInfo(link_id, &info) == nav::Status::Ok)
            {
                nav::BlobLink bl;
                bl.agent = info.agent;
                bl.link = info.link;
                links.Push(bl);
            }
        }
    }
    if (write(out) != nav::Status::Ok)
    {
        return NsFail(error, 0, "the blob could not be written");
    }
    return Status::Success();
}

}  // namespace vse::asset
