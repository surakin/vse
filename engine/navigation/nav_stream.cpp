#include "navigation/nav_stream.h"

#include "algorithm.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "navigation/nav_math.h"

namespace vse::nav
{

Status TileStreamer::Open(UniquePtr<asset::ResourceReader> reader, const asset::TypeRegistry& types, NavMesh* mesh,
                          const TileStreamConfig& config)
{
    reader_ = UniquePtr<asset::ResourceReader>();
    view_ = NavBlobView();
    mesh_ = nullptr;
    entries_.Clear();
    link_added_.Clear();
    queue_.Clear();
    loaded_ = 0;
    bytes_ = 0;
    failed_ = 0;
    frame_ = 0;
    over_budget_ = false;
    if (!reader || mesh == nullptr)
    {
        return Status::InvalidParam;
    }
    NavBlobView view;
    Status st = view.OpenRanged(reader.Get(), types);
    if (st != Status::Ok)
    {
        return st;
    }
    Vector<AgentType> agents;
    for (u32 i = 0; i < view.AgentCount(); ++i)
    {
        agents.Push(view.Agent(i).agent);
    }
    *mesh = NavMesh();
    st = mesh->Init(view.Grid(), Span<const AgentType>(agents.Data(), agents.Size()));
    if (st != Status::Ok)
    {
        return st;
    }
    for (u32 i = 0; i < view.TileCount(); ++i)
    {
        mesh->SetTileKnown(view.TileAgent(i), view.TileAt(i), true);
    }
    reader_ = Move(reader);
    view_ = Move(view);
    mesh_ = mesh;
    config_ = config;
    entries_.Resize(view_.TileCount());
    link_added_.Resize(view_.LinkCount());
    for (u32 i = 0; i < link_added_.Size(); ++i)
    {
        link_added_[i] = 0;
    }
    return Status::Ok;
}

Status TileStreamer::Need(u32 agent, TileCoord coord)
{
    if (mesh_ == nullptr || agent >= view_.AgentCount() || !view_.Grid().Contains(coord))
    {
        return Status::InvalidParam;
    }
    const u32 index = Find(agent, coord);
    if (index == kNoTile)
    {
        return Status::NotFound;
    }
    Entry& e = entries_[index];
    e.needed = frame_ + 1;
    if (!e.loaded && !e.queued && !e.failed)
    {
        e.queued = true;
        queue_.Push(index);
    }
    return Status::Ok;
}

Status TileStreamer::NeedAround(u32 agent, const Vec3& center, f32 radius)
{
    if (mesh_ == nullptr || agent >= view_.AgentCount() || !IsFinitePoint(center) || !IsFinite(radius) || radius < 0.0f)
    {
        return Status::InvalidParam;
    }
    const TileGrid& grid = view_.Grid();
    const Vec3 origin = grid.Origin();
    const f32 width = grid.TileWidth();
    // Clamped before the conversion: a huge radius means the whole world.
    const f32 tx = static_cast<f32>(grid.TilesX());
    const f32 tz = static_cast<f32>(grid.TilesZ());
    const auto cell = [width](f32 v, f32 o, f32 limit)
    {
        const f32 c = Floor((v - o) / width);
        return static_cast<i32>(c < -1.0f ? -1.0f : (c > limit ? limit : c));
    };
    i32 x0 = cell(center.x - radius, origin.x, tx);
    i32 x1 = cell(center.x + radius, origin.x, tx);
    i32 z0 = cell(center.z - radius, origin.z, tz);
    i32 z1 = cell(center.z + radius, origin.z, tz);
    x0 = x0 < 0 ? 0 : x0;
    z0 = z0 < 0 ? 0 : z0;
    x1 = x1 >= static_cast<i32>(grid.TilesX()) ? static_cast<i32>(grid.TilesX()) - 1 : x1;
    z1 = z1 >= static_cast<i32>(grid.TilesZ()) ? static_cast<i32>(grid.TilesZ()) - 1 : z1;
    for (i32 z = z0; z <= z1; ++z)
    {
        for (i32 x = x0; x <= x1; ++x)
        {
            Need(agent, TileCoord{x, z});
        }
    }
    return Status::Ok;
}

Status TileStreamer::LoadEntry(u32 index)
{
    Entry& e = entries_[index];
    if (e.loaded)
    {
        return Status::Ok;
    }
    NavTileView tile;
    Status st = view_.ReadTile(reader_.Get(), index, &storage_, &tile);
    if (st == Status::Ok)
    {
        st = mesh_->AddTileView(view_.TileAgent(index), tile, view_.TileAt(index), nullptr);
        if (st != Status::Ok)
        {
            st = Status::Corrupt;
        }
    }
    if (st != Status::Ok)
    {
        e.failed = true;
        ++failed_;
        // The world does not have a tile that cannot be read: its border is a wall, not a request.
        mesh_->SetTileKnown(view_.TileAgent(index), view_.TileAt(index), false);
        return st;
    }
    e.loaded = true;
    e.needed = frame_ + 1;  // a tile read in this frame is not the one to give back in it
    ++loaded_;
    e.bytes = mesh_->TileBytes(view_.TileAgent(index), view_.TileAt(index));
    bytes_ += e.bytes;
    RefreshBytes(index);
    return Status::Ok;
}

void TileStreamer::RefreshBytes(u32 index)
{
    // A tile's links grow and shrink as its neighbours come and go, so the tile and the four around it are measured
    // again.
    static const i32 kDx[5] = {0, -1, 0, 1, 0};
    static const i32 kDz[5] = {0, 0, 1, 0, -1};
    const u32 agent = view_.TileAgent(index);
    const TileCoord at = view_.TileAt(index);
    for (u32 k = 0; k < 5; ++k)
    {
        const TileCoord c{at.x + kDx[k], at.z + kDz[k]};
        if (!view_.Grid().Contains(c))
        {
            continue;
        }
        const u32 i = Find(agent, c);
        if (i == kNoTile || !entries_[i].loaded)
        {
            continue;
        }
        const u64 now = mesh_->TileBytes(agent, c);
        bytes_ = bytes_ - entries_[i].bytes + now;
        entries_[i].bytes = now;
    }
}

void TileStreamer::EvictEntry(u32 index)
{
    Entry& e = entries_[index];
    mesh_->RemoveTile(view_.TileAgent(index), view_.TileAt(index));
    bytes_ -= e.bytes;
    e.bytes = 0;
    e.loaded = false;
    --loaded_;
    RefreshBytes(index);
}

void TileStreamer::AddLinks()
{
    // A link joins two tiles that may not be loaded yet: it is added once both its ends are on polygons.
    for (u32 i = 0; i < view_.LinkCount(); ++i)
    {
        if (link_added_[i] == 0)
        {
            const BlobLink& l = view_.Link(i);
            if (mesh_->AddOffMeshLink(l.agent, l.link, nullptr) == Status::Ok)
            {
                link_added_[i] = 1;
            }
        }
    }
}

Status TileStreamer::Load(u32 agent, TileCoord coord)
{
    if (mesh_ == nullptr || agent >= view_.AgentCount() || !view_.Grid().Contains(coord))
    {
        return Status::InvalidParam;
    }
    const u32 index = Find(agent, coord);
    if (index == kNoTile)
    {
        return Status::NotFound;
    }
    mesh_->BeginBatch();
    const Status st = LoadEntry(index);
    mesh_->EndBatch();
    AddLinks();
    return st;
}

Status TileStreamer::Evict(u32 agent, TileCoord coord)
{
    if (mesh_ == nullptr || agent >= view_.AgentCount() || !view_.Grid().Contains(coord))
    {
        return Status::InvalidParam;
    }
    const u32 index = Find(agent, coord);
    if (index == kNoTile || !entries_[index].loaded)
    {
        return Status::NotFound;
    }
    mesh_->BeginBatch();
    EvictEntry(index);
    mesh_->EndBatch();
    AddLinks();
    return Status::Ok;
}

bool TileStreamer::IsLoaded(u32 agent, TileCoord coord) const
{
    if (mesh_ == nullptr || agent >= view_.AgentCount() || !view_.Grid().Contains(coord))
    {
        return false;
    }
    const u32 index = Find(agent, coord);
    return index != kNoTile && entries_[index].loaded;
}

Status TileStreamer::Update()
{
    if (mesh_ == nullptr)
    {
        return Status::InvalidParam;
    }
    Status result = Status::Ok;
    mesh_->BeginBatch();
    u32 used = 0;
    u32 taken = 0;
    while (taken < queue_.Size() && used < config_.loads_per_update)
    {
        const u32 index = queue_[taken++];
        entries_[index].queued = false;
        ++used;
        const Status st = LoadEntry(index);
        if (st != Status::Ok)
        {
            result = st;
        }
    }
    // Drop what was taken, keep the rest in order.
    u32 kept = 0;
    for (u32 i = taken; i < queue_.Size(); ++i)
    {
        queue_[kept++] = queue_[i];
    }
    queue_.Resize(kept);
    // Evict the least recently needed that this frame does not need, until the budget holds.
    over_budget_ = false;
    if (bytes_ > config_.memory_bytes)
    {
        Vector<u32> order;
        for (u32 i = 0; i < entries_.Size(); ++i)
        {
            if (entries_[i].loaded && entries_[i].needed != frame_ + 1)
            {
                order.Push(i);
            }
        }
        Sort(Span<u32>(order.Data(), order.Size()), [this](u32 a, u32 b)
             { return entries_[a].needed != entries_[b].needed ? entries_[a].needed < entries_[b].needed : a < b; });
        u32 next = 0;
        while (bytes_ > config_.memory_bytes && next < order.Size())
        {
            EvictEntry(order[next++]);
        }
        over_budget_ = bytes_ > config_.memory_bytes;
    }
    mesh_->EndBatch();
    AddLinks();
    ++frame_;
    return result;
}

}  // namespace vse::nav
