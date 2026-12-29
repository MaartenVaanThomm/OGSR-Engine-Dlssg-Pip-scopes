#pragma once
#include "../../Include/r5_diag_gate.h"
// N8 M2 2D: opt-in (-r5_vis_digest) per-view digest of the ids of visuals that
// entered the view and shadow draw lists, in insertion order, and of the light
// candidates, for comparing R4 with native hybrid.
// -r5_vis_digest_neg also drops the first static visual of every view graph
// (a real change to what is drawn) so the comparison can be shown to fail.
// Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
//
// -r5_vis_ids <play>[,<play>..] also lists every recorded visual of those replay
// frames (R5VIS item), so differing lists can be named.
//
// Ids come from data that is stable across launches, never from pointers.
// Particle visuals are counted but not hashed: their simulation is not replayed.
//
// Two private experiments on shadow graphs, inert without their flag, each
// implies -r5_vis_digest (Claude Sonnet 5.6, claude-sonnet-5-6):
// -r5_sfresh admits a dynamic caster only through sector frustums written by
// the same walk's own portal traversal, never ones an earlier walk left behind.
// -r5_somit <light>:<id> does not submit one current dynamic caster: <light> is
// sun0|sun1|sun2 or the 16-hex face of a local light, <id> the 16-hex item id.
// It removes a real draw, so the comparison must report it.

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include <shellapi.h>

namespace visdigest
{
struct Options
{
    int mode{}; // 0 off, 1 digest, 2 digest with the negative
    bool sfresh{};
    bool omit{};
    u64 omitId{};
    char omitLight[24]{};
};

inline const Options& options()
{
    static const Options value = [] {
        Options found;
        int argc = 0;
        LPWSTR* const argv = r5_diag_gate::argv(&argc);
        const auto atLeast = [&found](int mode) { found.mode = found.mode > mode ? found.mode : mode; };
        for (int i = 1; argv && i < argc; ++i)
        {
            if (std::wcscmp(argv[i], L"-r5_vis_digest") == 0 || std::wcscmp(argv[i], L"-r5_vis_ids") == 0)
                atLeast(1);
            else if (std::wcscmp(argv[i], L"-r5_vis_digest_neg") == 0)
                atLeast(2);
            else if (std::wcscmp(argv[i], L"-r5_sfresh") == 0)
            {
                found.sfresh = true;
                atLeast(1);
            }
            else if (std::wcscmp(argv[i], L"-r5_somit") == 0 && i + 1 < argc)
            {
                const wchar_t* const colon = std::wcschr(argv[i + 1], L':');
                const size_t length = colon ? static_cast<size_t>(colon - argv[i + 1]) : 0;
                wchar_t* end = nullptr;
                const u64 id = colon ? std::wcstoull(colon + 1, &end, 16) : 0;
                if (length && length < sizeof(found.omitLight) && end != colon + 1 && *end == 0)
                {
                    for (size_t c = 0; c < length; ++c)
                        found.omitLight[c] = static_cast<char>(argv[i + 1][c]);
                    found.omitId = id;
                    found.omit = true;
                }
                atLeast(1); // a malformed value shows as an armed line without a target
            }
        }
        if (argv)
            LocalFree(argv);
        return found;
    }();
    return value;
}

inline int mode() { return options().mode; }
inline bool sfresh() { return options().sfresh; }

// True when -r5_vis_ids names this replay frame (implies -r5_vis_digest).
inline bool wantsItems(int play)
{
    static const std::vector<int> plays = [] {
        std::vector<int> found;
        int argc = 0;
        LPWSTR* const argv = r5_diag_gate::argv(&argc);
        for (int i = 1; argv && i + 1 < argc; ++i)
            if (std::wcscmp(argv[i], L"-r5_vis_ids") == 0)
                for (const wchar_t* p = argv[i + 1]; *p;)
                {
                    wchar_t* end = nullptr;
                    const long value = std::wcstol(p, &end, 10);
                    if (end == p)
                        break;
                    found.push_back(static_cast<int>(value));
                    p = *end == L',' ? end + 1 : end;
                }
        if (argv)
            LocalFree(argv);
        return found;
    }();
    return play >= 0 && std::find(plays.begin(), plays.end(), play) != plays.end();
}

struct Ordered // order-sensitive FNV-1a over 64-bit ids
{
    u64 hash{0xcbf29ce484222325ull};
    u32 count{};
    void add(u64 id)
    {
        for (int i = 0; i < 8; ++i)
            hash = (hash ^ ((id >> (i * 8)) & 0xff)) * 0x100000001b3ull;
        ++count;
    }
};

// Which local light face a shadow walk belongs to. The faces of one omni share
// a position, so the position in the label does not name them.
struct Face
{
    u64 id{}; // 0: not a local light
    u32 type{};
    float x{}, y{}, z{}; // direction
};

// What one shadow walk had to work with.
struct Query
{
    u32 context{}, candidates{}, sectors{};
    int start{-1};
    bool traversed{};
};

struct Graph // one scene graph; written by the thread that traverses it
{
    Ordered statics, dynamics;
    u32 particles{};
    bool dropped{};
    char label[48]{};
    Face face;
    Query query;
    std::vector<std::string> items; // -r5_vis_ids frames only
    std::vector<std::string> omits; // -r5_somit matches
};

// -r5_vis_ids: where the walk was when a dynamic visual was listed or rejected.
struct Walk
{
    bool valid{};
    int sector{-1}, reached{}, traversed{};
    u32 frustums{};
    float dist{}, x{}, y{}, z{};
    // This walk traversed, and reached the sector: its frustums are its own.
    int walk{}, current{};
};

inline u64 mix(u64 a, u64 b) { return (a ^ (b + 0x9e3779b97f4a7c15ull + (a << 6) + (a >> 2))) * 0x100000001b3ull; }

inline u64 text(const char* s)
{
    u64 h = 0xcbf29ce484222325ull;
    for (; s && *s; ++s)
        h = (h ^ static_cast<unsigned char>(*s)) * 0x100000001b3ull;
    return h;
}

inline u64 bits(float f)
{
    u32 u;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

struct Shadow
{
    std::string label;
    Ordered ids, statics, dynamics;
    Face face;
    Query query;
    std::vector<std::string> items, omits;
};

struct View
{
    std::mutex lock;
    Ordered lights;
    std::vector<Shadow> shadows;
};
inline View& pending()
{
    static View view;
    return view;
}

// A finished shadow graph: graphs complete on worker threads in any order.
inline void addShadow(const char* label, Graph& graph)
{
    Ordered all = graph.statics;
    all.add(graph.dynamics.hash);
    all.count = graph.statics.count + graph.dynamics.count;
    View& v = pending();
    std::lock_guard<std::mutex> guard(v.lock);
    v.shadows.push_back({label, all, graph.statics, graph.dynamics, graph.face, graph.query,
        std::move(graph.items), std::move(graph.omits)});
    graph.items.clear();
    graph.omits.clear();
    graph.face = {};
}

// Called before the walk of a local light's shadow graph.
inline void setFace(Graph& graph, u32 type, const Fvector& position, const Fvector& direction, const Fvector& right,
    float cone, float range)
{
    u64 id = mix(0x66616365u, type);
    for (const Fvector* v : {&position, &direction, &right})
        id = mix(mix(mix(id, bits(v->x)), bits(v->y)), bits(v->z));
    id = mix(mix(id, bits(cone)), bits(range));
    graph.face = {id ? id : 1, type, direction.x, direction.y, direction.z};
}

inline void addLight(u32 type, float x, float y, float z, float range)
{
    View& v = pending();
    std::lock_guard<std::mutex> guard(v.lock);
    v.lights.add(mix(mix(mix(mix(type, bits(x)), bits(y)), bits(z)), bits(range)));
}

// Writes the lines of the view just rendered and clears it. play < 0 (no replay
// playback) only clears.
template <class Log>
void flush(Graph& graph, int play, u32 frame, const char* name, Log log)
{
    View& v = pending();
    Ordered lights;
    std::vector<Shadow> shadows;
    {
        std::lock_guard<std::mutex> guard(v.lock);
        lights = v.lights;
        shadows.swap(v.shadows);
        v.lights = {};
    }
    if (play >= 0 && graph.statics.count + graph.dynamics.count)
    {
        char line[960];
        static bool announced = false; // flush runs on the render thread only
        if (!announced && (options().sfresh || options().omit))
        {
            announced = true;
            std::snprintf(line, sizeof(line), "R5VIS experiment sfresh=%d omit=%s:%016llx", options().sfresh ? 1 : 0,
                options().omit ? options().omitLight : "-", options().omitId);
            log(line);
        }
        std::snprintf(line, sizeof(line),
            "R5VIS view play=%d frame=%u view=%s static=%u:%016llx dynamic=%u:%016llx lights=%u:%016llx particles=%u neg=%d",
            play, frame, name, graph.statics.count, graph.statics.hash, graph.dynamics.count, graph.dynamics.hash,
            lights.count, lights.hash, graph.particles, mode() == 2 ? 1 : 0);
        log(line);
        for (const std::string& item : graph.items)
        {
            std::snprintf(line, sizeof(line), "R5VIS item play=%d view=%s graph=view %s", play, name, item.c_str());
            log(line);
        }
        // Emission order is completion order: workers build R4 local graphs and
        // MT sun cascades. The comparison groups by label and keeps this order.
        u32 seq = 0;
        for (const Shadow& s : shadows)
        {
            std::snprintf(line, sizeof(line),
                "R5VIS shadow play=%d view=%s id=%s n=%u h=%016llx s=%u:%016llx d=%u:%016llx", play, name,
                s.label.c_str(), s.ids.count, s.ids.hash, s.statics.count, s.statics.hash, s.dynamics.count,
                s.dynamics.hash);
            log(line);
            char face[24] = "-";
            if (s.face.id)
                std::snprintf(face, sizeof(face), "%016llx", s.face.id);
            std::snprintf(line, sizeof(line),
                "R5VIS face play=%d view=%s id=%s seq=%u face=%s type=%u dir=%.3f,%.3f,%.3f ctx=%u walk=%d start=%d "
                "query=%u sectors=%u sfresh=%d",
                play, name, s.label.c_str(), seq++, face, s.face.type, s.face.x, s.face.y, s.face.z, s.query.context,
                s.query.traversed ? 1 : 0, s.query.start, s.query.candidates, s.query.sectors, sfresh() ? 1 : 0);
            log(line);
            for (const std::string& omit : s.omits)
            {
                std::snprintf(line, sizeof(line), "R5VIS omit play=%d view=%s graph=%s face=%s %s", play, name,
                    s.label.c_str(), face, omit.c_str());
                log(line);
            }
            for (const std::string& item : s.items)
            {
                std::snprintf(line, sizeof(line), "R5VIS item play=%d view=%s graph=%s %s", play, name,
                    s.label.c_str(), item.c_str());
                log(line);
            }
        }
    }
    graph = {};
}
} // namespace visdigest
