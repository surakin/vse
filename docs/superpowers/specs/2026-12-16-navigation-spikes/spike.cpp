// Throwaway spike for Phase 30 Day 541 (not repo code): voxelize, compact, erode, distance, regions on a synthetic
// level.
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <chrono>
#include <queue>
#include <algorithm>
#include <cstdint>
#include <array>
#include <functional>
using namespace std;
typedef chrono::steady_clock C;
static double ms(C::time_point a)
{
    return chrono::duration<double, milli>(C::now() - a).count();
}
struct V
{
    float x, y, z;
};
struct Tri
{
    V a, b, c;
};
static uint32_t rs = 12345;
static uint32_t rnd()
{
    rs = rs * 1664525u + 1013904223u;
    return rs >> 8;
}
static float rf()
{
    return (rnd() & 0xffff) / 65535.f;
}
struct Span
{
    int lo, hi;
    bool walk;
};
int main(int argc, char** argv)
{
    float world = argc > 1 ? atof(argv[1]) : 256;
    float cs = argc > 2 ? atof(argv[2]) : 0.3f;
    float ch = 0.2f;
    int W = int(world / cs);
    vector<Tri> tris;
    auto quad = [&](V a, V b, V c, V d)
    {
        tris.push_back({a, b, c});
        tris.push_back({a, c, d});
    };
    quad({0, 0, 0}, {0, 0, world}, {world, 0, world}, {world, 0, 0});
    int nb = int(world * world / 60);
    for (int i = 0; i < nb; i++)
    {
        float x = rf() * (world - 8), z = rf() * (world - 8), w = 1 + rf() * 6, d = 1 + rf() * 6, h = 0.5f + rf() * 4;
        V p[8] = {{x, 0, z}, {x + w, 0, z}, {x + w, 0, z + d}, {x, 0, z + d},
                  {x, h, z}, {x + w, h, z}, {x + w, h, z + d}, {x, h, z + d}};
        quad(p[4], p[7], p[6], p[5]);
        quad(p[0], p[4], p[5], p[1]);
        quad(p[1], p[5], p[6], p[2]);
        quad(p[2], p[6], p[7], p[3]);
        quad(p[3], p[7], p[4], p[0]);
    }
    for (int i = 0; i < int(world / 8); i++)
    {
        float x = rf() * (world - 10), z = rf() * (world - 10);
        quad({x, 0, z}, {x, 0, z + 4}, {x + 8, 1.5f, z + 4}, {x + 8, 1.5f, z});
    }
    printf("tris %zu, cells %d x %d\n", tris.size(), W, W);
    auto t0 = C::now();
    vector<vector<Span>> col((size_t)W * W);
    auto add = [&](int x, int z, int lo, int hi, bool walk)
    {
        auto& c = col[(size_t)z * W + x];
        c.push_back({lo, hi, walk});
    };
    for (auto& t : tris)
    {
        V n = {(t.b.y - t.a.y) * (t.c.z - t.a.z) - (t.b.z - t.a.z) * (t.c.y - t.a.y),
               (t.b.z - t.a.z) * (t.c.x - t.a.x) - (t.b.x - t.a.x) * (t.c.z - t.a.z),
               (t.b.x - t.a.x) * (t.c.y - t.a.y) - (t.b.y - t.a.y) * (t.c.x - t.a.x)};
        float l = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
        bool walk = l > 0 && n.y / l > 0.7f;
        float minx = min({t.a.x, t.b.x, t.c.x}), maxx = max({t.a.x, t.b.x, t.c.x}), minz = min({t.a.z, t.b.z, t.c.z}),
              maxz = max({t.a.z, t.b.z, t.c.z});
        int x0 = max(0, int(minx / cs)), x1 = min(W - 1, int(maxx / cs)), z0 = max(0, int(minz / cs)),
            z1 = min(W - 1, int(maxz / cs));
        for (int z = z0; z <= z1; z++)
        {
            for (int x = x0; x <= x1; x++)
            {
                // clip the triangle to the cell column (Sutherland-Hodgman on x then z)
                V in[12] = {t.a, t.b, t.c};
                int cnt = 3;
                V out[12];
                for (int ax = 0; ax < 4; ax++)
                {
                    int m = 0;
                    float k = (ax < 2 ? x : z) * cs + ((ax & 1) ? cs : 0);
                    bool isx = ax < 2;
                    bool ge = (ax % 2 == 0);
                    for (int i = 0; i < cnt; i++)
                    {
                        V p = in[i], q = in[(i + 1) % cnt];
                        float dp = (isx ? p.x : p.z) - k, dq = (isx ? q.x : q.z) - k;
                        if (!ge)
                        {
                            dp = -dp;
                            dq = -dq;
                        }
                        if (dp >= 0)
                        {
                            out[m++] = p;
                        }
                        if ((dp >= 0) != (dq >= 0))
                        {
                            float s = dp / (dp - dq);
                            out[m++] = {p.x + (q.x - p.x) * s, p.y + (q.y - p.y) * s, p.z + (q.z - p.z) * s};
                        }
                    }
                    cnt = m;
                    for (int i = 0; i < m; i++)
                    {
                        in[i] = out[i];
                    }
                    if (cnt < 3)
                    {
                        break;
                    }
                }
                if (cnt < 3)
                {
                    continue;
                }
                float lo = 1e9, hi = -1e9;
                for (int i = 0; i < cnt; i++)
                {
                    lo = min(lo, in[i].y);
                    hi = max(hi, in[i].y);
                }
                add(x, z, int(floorf(lo / ch)), max(int(ceilf(hi / ch)), int(floorf(lo / ch)) + 1), walk);
            }
        }
    }
    size_t raw = 0;
    for (auto& c : col)
    {
        raw += c.size();
    }
    // merge spans per column
    size_t spans = 0;
    for (auto& c : col)
    {
        sort(c.begin(), c.end(), [](const Span& a, const Span& b) { return a.lo < b.lo; });
        vector<Span> m;
        for (auto& s : c)
        {
            if (!m.empty() && s.lo <= m.back().hi)
            {
                if (s.hi > m.back().hi)
                {
                    m.back().hi = s.hi;
                    m.back().walk = s.walk;
                }
                else if (s.hi == m.back().hi)
                {
                    m.back().walk = m.back().walk || s.walk;
                }
            }
            else
            {
                m.push_back(s);
            }
        }
        c = m;
        spans += c.size();
    }
    double tvox = ms(t0);
    // compact: walkable spans with clearance 2m (10 cells) and climb 0.9m(4)
    t0 = C::now();
    int clear = 10, climb = 4;
    struct CS
    {
        int y;
        int col;
        int dist;
        int reg;
    };
    vector<CS> cs_;
    vector<int> first((size_t)W * W + 1);
    for (int i = 0; i < W * W; i++)
    {
        first[i] = cs_.size();
        auto& c = col[i];
        for (size_t k = 0; k < c.size(); k++)
        {
            if (!c[k].walk)
            {
                continue;
            }
            int top = c[k].hi;
            int next = k + 1 < c.size() ? c[k + 1].lo : 1 << 20;
            if (next - top < clear)
            {
                continue;
            }
            cs_.push_back({top, i, 0, 0});
        }
    }
    first[W * W] = cs_.size();
    double tcomp = ms(t0);
    t0 = C::now();
    // neighbor lookup + chamfer distance (boundary = span lacking any of 4 neighbors within climb)
    auto nb4 = [&](int i, int ci, int d) -> int
    {
        int x = i % W, z = i / W;
        int dx[4] = {-1, 0, 1, 0}, dz[4] = {0, 1, 0, -1};
        int nx = x + dx[d], nz = z + dz[d];
        if (nx < 0 || nz < 0 || nx >= W || nz >= W)
        {
            return -1;
        }
        int ni = nz * W + nx;
        for (int k = first[ni]; k < first[ni + 1]; k++)
        {
            if (abs(cs_[k].y - cs_[ci].y) <= climb)
            {
                return k;
            }
        }
        return -1;
    };
    size_t N = cs_.size();
    vector<array<int, 4>> link(N);
    for (int i = 0; i < W * W; i++)
    {
        for (int k = first[i]; k < first[i + 1]; k++)
        {
            for (int d = 0; d < 4; d++)
            {
                link[k][d] = nb4(i, k, d);
            }
        }
    }
    double tlink = ms(t0);
    t0 = C::now();
    vector<int> dist(N, 1 << 20);
    for (size_t k = 0; k < N; k++)
    {
        bool b = false;
        for (int d = 0; d < 4; d++)
        {
            if (link[k][d] < 0)
            {
                b = true;
            }
        }
        if (b)
        {
            dist[k] = 0;
        }
    }
    for (size_t k = 0; k < N; k++)
    {
        for (int d : {0, 3})
        {
            int n = link[k][d];
            if (n >= 0)
            {
                dist[k] = min(dist[k], dist[n] + 2);
            }
        }
    }
    for (size_t k = N; k-- > 0;)
    {
        for (int d : {1, 2})
        {
            int n = link[k][d];
            if (n >= 0)
            {
                dist[k] = min(dist[k], dist[n] + 2);
            }
        }
    }
    // erosion radius 0.5m
    int rad = int(ceilf(0.5f / cs)) * 2;
    size_t kept = 0;
    for (size_t k = 0; k < N; k++)
    {
        if (dist[k] >= rad)
        {
            kept++;
        }
    }
    double tdist = ms(t0);
    t0 = C::now();
    // regions: flood by descending distance buckets (watershed-lite)
    int maxd = 0;
    for (size_t k = 0; k < N; k++)
    {
        maxd = max(maxd, dist[k]);
    }
    vector<vector<int>> bucket(maxd + 1);
    for (size_t k = 0; k < N; k++)
    {
        if (dist[k] >= rad)
        {
            bucket[dist[k]].push_back(k);
        }
    }
    int nreg = 0;
    vector<int> reg(N, 0);
    for (int d = maxd; d >= rad; d--)
    {
        for (int k : bucket[d])
        {
            if (reg[k])
            {
                continue;
            }
            int best = 0;
            for (int q = 0; q < 4; q++)
            {
                int n = link[k][q];
                if (n >= 0 && reg[n] && dist[n] >= d)
                {
                    best = reg[n];
                    break;
                }
            }
            if (best)
            {
                reg[k] = best;
            }
            else
            {
                reg[k] = ++nreg;
                queue<int> qq;
                qq.push(k);
                while (!qq.empty())
                {
                    int u = qq.front();
                    qq.pop();
                    for (int q = 0; q < 4; q++)
                    {
                        int n = link[u][q];
                        if (n >= 0 && !reg[n] && dist[n] == d)
                        {
                            reg[n] = nreg;
                            qq.push(n);
                        }
                    }
                }
            }
        }
        for (int k : bucket[d])
        {
            if (!reg[k])
            {
                for (int q = 0; q < 4; q++)
                {
                    int n = link[k][q];
                    if (n >= 0 && reg[n])
                    {
                        reg[k] = reg[n];
                        break;
                    }
                }
            }
        }
    }
    // second sweep: assign leftovers by propagation
    for (int it = 0; it < 4; it++)
    {
        for (size_t k = 0; k < N; k++)
        {
            if (!reg[k] && dist[k] >= rad)
            {
                for (int q = 0; q < 4; q++)
                {
                    int n = link[k][q];
                    if (n >= 0 && reg[n])
                    {
                        reg[k] = reg[n];
                        break;
                    }
                }
            }
        }
    }
    double treg = ms(t0);
    printf(
        "voxelize %.0f ms (raw spans %zu, merged %zu); compact %.0f; links %.0f; dist+erode %.0f (walk spans %zu, kept %zu); regions %.0f (%d)\n",
        tvox, raw, spans, tcomp, tlink, tdist, N, kept, treg, nreg);
    printf("total %.0f ms; memory: spans %.1f MB, compact %.1f MB\n", tvox + tcomp + tlink + tdist + treg,
           spans * 12 / 1e6, N * (16 + 16) / 1e6);
    // spike 4: polygon-graph A* (8x8 cell blocks as nodes) vs cell grid A*
    int B = 8;
    int G = W / B;
    vector<int> cost(G * G, 1);
    vector<int> blocked(G * G, 0);
    for (int i = 0; i < G * G; i++)
    {
        blocked[i] = (rnd() % 100) < 12;
    }
    auto astar = [&](int n, function<void(int, vector<int>&)> nbr, function<int(int, int)> h, int s, int g,
                     size_t& exp) -> int
    {
        vector<int> gs(n, 1 << 28);
        vector<char> closed(n, 0);
        priority_queue<pair<int, int>, vector<pair<int, int>>, greater<>> open;
        gs[s] = 0;
        open.push({h(s, g), s});
        exp = 0;
        vector<int> nv;
        while (!open.empty())
        {
            auto [f, u] = open.top();
            open.pop();
            if (closed[u])
            {
                continue;
            }
            closed[u] = 1;
            exp++;
            if (u == g)
            {
                return gs[u];
            }
            nbr(u, nv);
            for (int v : nv)
            {
                int nc = gs[u] + 10;
                if (nc < gs[v])
                {
                    gs[v] = nc;
                    open.push({nc + h(v, g), v});
                }
            }
        }
        return -1;
    };
    auto run = [&](int Gd, int blockedPct, const char* name)
    {
        int n = Gd * Gd;
        vector<char> bl(n);
        for (int i = 0; i < n; i++)
        {
            bl[i] = (rnd() % 100) < blockedPct;
        }
        auto nbr = [&](int u, vector<int>& o)
        {
            o.clear();
            int x = u % Gd, z = u / Gd;
            int dx[4] = {-1, 1, 0, 0}, dz[4] = {0, 0, -1, 1};
            for (int d = 0; d < 4; d++)
            {
                int nx = x + dx[d], nz = z + dz[d];
                if (nx < 0 || nz < 0 || nx >= Gd || nz >= Gd)
                {
                    continue;
                }
                int v = nz * Gd + nx;
                if (!bl[v])
                {
                    o.push_back(v);
                }
            }
        };
        auto h = [&](int a, int b) { return 10 * (abs(a % Gd - b % Gd) + abs(a / Gd - b / Gd)); };
        int q = 0;
        size_t te = 0;
        auto t = C::now();
        int done = 0;
        for (int it = 0; it < 200 && done < 100; it++)
        {
            int s = rnd() % n, g = rnd() % n;
            if (bl[s] || bl[g])
            {
                continue;
            }
            size_t e;
            int r = astar(n, nbr, h, s, g, e);
            if (r >= 0)
            {
                te += e;
                done++;
            }
        }
        double m = ms(t);
        printf("%s: %d nodes, %d paths, %.3f ms/path, %.0f expansions/path\n", name, n, done, m / max(done, 1),
               (double)te / max(done, 1));
    };
    run(W, 12, "cell grid A*");
    run(G, 12, "block-graph A* (8x8 cells per node)");
    return 0;
}
