// n7_module_frames: the synthetic level of module_frames_scene.h drawn through
// the module's DLL table. It creates a GPU device and a window that is never
// shown, so run it under the shared test lock.
//   old <renderer_r5_vk.dll> <outdir>      old calls only (createDeferred and
//                                          flatFrame), works with a base DLL
//   compare <dirA> <dirB>                  byte comparison of two old outputs
//   new <renderer_r5_vk.dll> <outdir> <olddir>
//                                          uploadLevel and submitFrame, checked
//                                          against the old output
// outdir must not exist yet.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "level_texture.h"
#include "module_frames_scene.h"

namespace fs = std::filesystem;

namespace
{
std::string lines;

void __cdecl log(const char* format, ...)
{
    char text[2048];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    std::printf("  %s\n", text);
    lines += text;
    lines += '\n';
}

bool logged(const char* text) { return lines.find(text) != std::string::npos; }

int failures = 0;
void check(const std::string& what, bool ok)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    failures += !ok;
}

struct Case
{
    const char* name;
    scene::Plant plant;
};
// Index == capturePlay == capture subdirectory f<index>.
constexpr Case cases[] = {{"baseline", scene::Plant::None}, {"static", scene::Plant::Static},
    {"tree", scene::Plant::Tree}, {"rigid", scene::Plant::Rigid}, {"skinned", scene::Plant::Skin},
    {"hands", scene::Plant::Hands}, {"light", scene::Plant::Light}, {"weather", scene::Plant::Weather}};

std::vector<char> read(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void write(const fs::path& path, const void* data, size_t size)
{
    std::ofstream out(path, std::ios::binary);
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!out)
        check("write " + path.string(), false);
}

// Relative file name to bytes, for one directory tree.
std::map<std::string, std::vector<char>> files(const fs::path& root)
{
    std::map<std::string, std::vector<char>> out;
    std::error_code error;
    for (const auto& entry : fs::recursive_directory_iterator(root, error))
        if (entry.is_regular_file())
            out[fs::relative(entry.path(), root).generic_string()] = read(entry.path());
    return out;
}

void compare(const std::string& what, const fs::path& a, const fs::path& b)
{
    const auto left = files(a), right = files(b);
    check(what + ": both have files", !left.empty() && !right.empty());
    check(what + ": same file list", left.size() == right.size());
    for (const auto& [name, bytes] : left)
    {
        const auto other = right.find(name);
        check(what + ": " + name, other != right.end() && other->second == bytes);
    }
}

// Where one quad of each draw type is on screen: static, tree, rigid, skinned,
// hands (Options::backFaces bit order).
struct Spot { const char* name; uint32_t x, y; };
constexpr Spot spots[] = {{"static", 86, 90}, {"tree", 518, 90}, {"rigid", 104, 252}, {"skinned", 248, 252},
    {"hands", 401, 243}};

// The object id at one pixel of a captured frame, or ~0 without a capture.
uint32_t idAt(const fs::path& dir, uint32_t x, uint32_t y)
{
    const auto bytes = read(dir / "main.id.raw");
    uint32_t id = ~0u;
    if (bytes.size() == size_t(scene::width) * scene::height * 4)
        std::memcpy(&id, &bytes[(size_t(y) * scene::width + x) * 4], 4);
    return id;
}

// Static draws 1 and 2 (the cutout and parallax quads), left of the tree.
constexpr uint32_t draw1X = 230, draw2X = 374;

float halfFloat(uint16_t h)
{
    const int exponent = (h >> 10) & 31, mantissa = h & 1023;
    const float value = exponent ? std::ldexp(float(mantissa + 1024), exponent - 25)
                                 : std::ldexp(float(mantissa), -24);
    return (h & 0x8000) ? -value : value;
}

// Stored depth and view normal z of one pixel of main.position.raw (oct xy,
// view depth z); depth -1 without a capture.
struct Position { float depth = -1.f, nz = 0.f; };
Position positionAt(const fs::path& dir, uint32_t x, uint32_t y)
{
    const auto bytes = read(dir / "main.position.raw");
    Position out;
    if (bytes.size() != size_t(scene::width) * scene::height * 8)
        return out;
    uint16_t texel[4];
    std::memcpy(texel, &bytes[(size_t(y) * scene::width + x) * 8], 8);
    const float fx = halfFloat(texel[0]) * 2.f - 1.f, fy = halfFloat(texel[1]) * 2.f - 1.f;
    const float az = 1.f - std::fabs(fx) - std::fabs(fy), t = std::fmin(std::fmax(-az, 0.f), 1.f);
    const float nx = fx + (fx >= 0.f ? -t : t), ny = fy + (fy >= 0.f ? -t : t);
    out.nz = az / std::sqrt(nx * nx + ny * ny + az * az);
    out.depth = halfFloat(texel[2]);
    return out;
}

// R4's stored depth on a camera-facing quad at view depth 10: z + Ne.z * k.
// The half-float step there is 1/128.
bool storedDepth(const Position& p, float k)
{
    return std::fabs(p.depth - (scene::quadDepth + p.nz * k)) <= 1.f / 128.f;
}

struct Module
{
    const vk_game::Api* api = nullptr;
    HWND window = nullptr;

    bool open(const char* path)
    {
        const HMODULE module = LoadLibraryA(path);
        const auto query = module ? reinterpret_cast<vk_game::Query>(GetProcAddress(module, "GetVkGameApi")) : nullptr;
        api = query ? query() : nullptr;
        if (!api || api->abi != vk_game::version || api->bytes != sizeof(vk_game::Api) ||
            api->frameLayout != vk_frame::layout)
            return false;
        // Never shown, so it cannot take focus.
        window = CreateWindowExA(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "STATIC", "n7_module_frames", WS_POPUP, 0, 0,
            scene::width, scene::height, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
        return window != nullptr;
    }
};

bool textures(const vk_game::Api& api, const scene::Level& level, uint32_t generation)
{
    if (!api.textureBegin(generation, scene::textureCount, 1, 0.f))
        return false;
    for (uint32_t id = 0; id < scene::textureCount; ++id)
    {
        const size_t pitch = size_t(level.textureWidth[id]) * 4u;
        const level_texture::Mip mip{level.textureWidth[id], 4u, level.texels[id].data(), pitch, pitch * 4u};
        uint64_t hash = 0;
        if (!api.textureUpload(generation, id, mip.width, mip.height,
                static_cast<uint32_t>(level_texture::Format::RGBA8), &mip, 1, &hash))
            return false;
    }
    return api.textureEnd(generation);
}

bool surface(const vk_game::Api& api, const scene::Level& level, uint32_t generation)
{
    return api.surfaceBegin(generation, level.bindings.data(), static_cast<uint32_t>(level.bindings.size()),
        level.uvOffsets, 2);
}

// The module reads this when it creates the level's World.
bool captureRoot(const fs::path& root)
{
    std::error_code error;
    fs::create_directories(root, error);
    return SetEnvironmentVariableW(L"OGSR_VK_WORLD_CAPTURE", fs::absolute(root).c_str()) != 0;
}

std::vector<uint32_t> receiptOf(const scene::Ui& ui) { return level_ui::receipt(ui.portable()); }

void oldMode(const Module& module, const fs::path& out)
{
    const vk_game::Api& api = *module.api;
    const scene::Level level;
    check("capture directory", captureRoot(out / "world"));
    check("createDeferred", api.createDeferred(module.window, log, true));
    const vk_game::WorldBuffers buffers{101, level.vertexSources, 2, &level.indexSource, 1};
    check("uploadWorld", api.uploadWorld(&buffers));
    check("textures", textures(api, level, 101));
    check("surfaceBegin", surface(api, level, 101));
    for (int32_t i = 0; i < static_cast<int32_t>(std::size(cases)); ++i)
    {
        scene::Options options;
        options.capturePlay = i;
        options.plant = cases[i].plant;
        const scene::Frame frame(level, options);
        check(std::string("packet ") + cases[i].name + " " + frame.error, frame.packet != nullptr);
        if (!frame.packet)
            break;
        check(std::string("deferredFrame ") + cases[i].name, api.deferredFrame(&frame.flatScene, frame.packet));
    }
    // The planted zero offset of the terrain modes: this route stores the
    // plain view depth for them.
    for (const auto& [play, mode] : {std::pair{31, level_gloss::Mode::Terrain},
             std::pair{32, level_gloss::Mode::TerrainFlat}})
    {
        scene::Options options;
        options.capturePlay = play;
        // The same scene generation as the cases: this route accepts only the
        // armed level generation.
        options.glossMode = static_cast<uint32_t>(mode);
        const scene::Frame frame(level, options);
        check("packet terrain " + frame.error, frame.packet != nullptr);
        if (frame.packet)
            check("deferredFrame terrain", api.deferredFrame(&frame.flatScene, frame.packet));
    }
    check("unload", api.unloadWorld(101));
    check("destroy clean", api.destroy());
    check("no validation messages", logged("validationErrors=0 validationWarnings=0"));

    // The M1 route culls nothing and keeps the first of two equal depths.
    lines.clear();
    check("capture directory winding", captureRoot(out / "world_winding"));
    check("createDeferred winding", api.createDeferred(module.window, log, true));
    check("uploadWorld winding", api.uploadWorld(&buffers));
    check("textures winding", textures(api, level, 101));
    check("surfaceBegin winding", surface(api, level, 101));
    for (int32_t i = 0; i < 2; ++i)
    {
        scene::Options options;
        options.capturePlay = i;
        options.backFaces = i ? 0u : 31u;
        options.coincident = i == 1;
        const scene::Frame frame(level, options);
        check("packet winding " + frame.error, frame.packet != nullptr);
        if (!frame.packet)
            break;
        check("deferredFrame winding", api.deferredFrame(&frame.flatScene, frame.packet));
    }
    check("unload winding", api.unloadWorld(101));
    check("destroy winding clean", api.destroy());
    check("winding: no validation messages", logged("validationErrors=0 validationWarnings=0"));
    for (const Spot& spot : spots)
    {
        const uint32_t drawn = idAt(out / "world" / "f0", spot.x, spot.y);
        check(std::string("M1 draws the back face: ") + spot.name,
            drawn != 0 && drawn != ~0u && idAt(out / "world_winding" / "f0", spot.x, spot.y) == drawn);
    }
    check("M1 keeps the first of two equal depths",
        idAt(out / "world_winding" / "f1", spots[0].x, spots[0].y) ==
            idAt(out / "world" / "f0", spots[0].x, spots[0].y));
    SetEnvironmentVariableW(L"OGSR_VK_WORLD_CAPTURE", nullptr);

    // The same UI through the old flat route, on a menu frame.
    lines.clear();
    fs::create_directories(out / "ui");
    check("createFlat", api.createFlat(module.window, log, true));
    for (const bool planted : {false, true})
    {
        const scene::Ui ui(planted ? 502 : 501, planted);
        vk_game::FlatFrame frame = ui.frame;
        frame.menu = true;
        std::vector<uint8_t> before(scene::width * scene::height * 4), after(before.size());
        vk_game::FlatResult result{0, 0, before.data(), after.data(), static_cast<uint32_t>(before.size())};
        const std::string tag = planted ? "planted" : "baseline";
        check("flatFrame " + tag, api.flatFrame(nullptr, &frame, &result));
        const std::vector<uint32_t> words = receiptOf(ui);
        check("flatFrame digest " + tag, result.digest == level_ui::digest(ui.portable()));
        write(out / "ui" / (tag + ".draws.bin"), words.data(), words.size() * 4);
        write(out / "ui" / (tag + ".before.raw"), before.data(), before.size());
        write(out / "ui" / (tag + ".after.raw"), after.data(), after.size());
    }
    check("flat destroy clean", api.destroy());
    check("flat: no validation messages", logged("validationErrors=0 validationWarnings=0"));
}

constexpr const char* planes[] = {"main.id.raw", "main.color.raw", "main.depth.raw", "main.issued",
    "main.position.raw", "main.albedo.raw", "main.accum.raw", "main.scene.raw", "main.sky.raw", "main.weather.raw"};

// The planes that carry no scene generation.
void samePlanes(const std::string& what, const fs::path& a, const fs::path& b)
{
    for (const char* name : planes)
    {
        const auto left = read(a / name);
        check(what + ": " + name, !left.empty() && left == read(b / name));
    }
}

bool submit(const vk_game::Api& api, const vk_frame::Frame& frame, vk_frame::Status status, const std::string& token,
    const std::string& what, uint32_t section = vk_frame::unused)
{
    vk_frame::Result result{};
    result.bytes = sizeof(result);
    const bool accepted = api.submitFrame(&frame, &result);
    const bool ok = result.status == static_cast<uint32_t>(status) && token == result.token &&
        result.section == section && accepted == (status == vk_frame::Status::Submitted);
    check(what + (ok ? "" : " (status " + std::to_string(result.status) + " token '" + result.token + "')"), ok);
    return ok;
}

bool uploadLevel(const vk_game::Api& api, const scene::Level& level, uint32_t generation)
{
    vk_frame::LevelBuffers buffers{};
    buffers.bytes = sizeof(buffers);
    buffers.worldGeneration = generation;
    buffers.sets[0] = {level.vertexSources, &level.indexSource, 2, 1};
    return api.uploadLevel(&buffers) && textures(api, level, generation) && surface(api, level, generation);
}

// Which pixels of one quad (draw 1 static, 2 static with parallax, 3 tree) the
// given alphaRef covers. Skips pixels near quad and alpha band edges. Returns
// the number of pixels that disagree with main.depth.raw.
struct Coverage { uint32_t tested = 0, wrong = 0; };
Coverage coverage(const std::vector<char>& depthBytes, uint32_t draw, float alphaRef, bool parallax)
{
    Coverage out;
    if (depthBytes.size() != size_t(scene::width) * scene::height * 4)
        return out;
    const auto depth = [&](uint32_t x, uint32_t y) {
        float value;
        std::memcpy(&value, depthBytes.data() + (size_t(y) * scene::width + x) * 4, 4);
        return value;
    };
    const float background = depth(1, 1), left = scene::quadLeft[draw], z = scene::quadDepth;
    for (uint32_t py = 0; py < scene::height; ++py)
        for (uint32_t px = 0; px < scene::width; ++px)
        {
            const float x = ((px + 0.5f) / (scene::width / 2.f) - 1.f) * z / scene::m0;
            const float y = (1.f - (py + 0.5f) / (scene::height / 2.f)) * z / scene::m5;
            const float margin = 0.08f;
            if (x < left + margin || x > left + scene::quadSize - margin || y < scene::quadBottom + margin ||
                y > scene::quadBottom + scene::quadSize - margin)
                continue;
            float u = (x - left) / scene::quadSize;
            // Classic parallax with height 1: uv + 0.5 * height * eye.xy.
            if (parallax)
                u += 0.5f * scene::parallaxHeight * -x / std::sqrt(x * x + y * y + z * z);
            const float edge = 0.02f;
            if (u < edge || u > 1.f - edge || std::fabs(u - 1.f / 3.f) < edge || std::fabs(u - 2.f / 3.f) < edge)
                continue;
            const float alpha = u < 1.f / 3.f ? 0.f : u < 2.f / 3.f ? 64.f / 255.f : 191.f / 255.f;
            ++out.tested;
            out.wrong += (depth(px, py) != background) != (alpha >= alphaRef);
        }
    return out;
}

// UI pixels: opaque rectangles equal the old route's, pixels outside every UI
// draw are untouched by the UI.
void checkUi(const fs::path& newDir, const fs::path& oldUi, const std::string& tag)
{
    const auto before = read(newDir / "before.raw"), after = read(newDir / "after.raw");
    const auto oldBefore = read(oldUi / (tag + ".before.raw")), oldAfter = read(oldUi / (tag + ".after.raw"));
    const size_t bytes = size_t(scene::width) * scene::height * 4;
    check("ui sizes " + tag, before.size() == bytes && after.size() == bytes && oldBefore.size() == bytes &&
                                 oldAfter.size() == bytes);
    if (before.size() != bytes || after.size() != bytes || oldBefore.size() != bytes || oldAfter.size() != bytes)
        return;
    const auto draws = read(newDir / "draws.bin");
    check("ui draws.bin " + tag, !draws.empty() && draws == read(oldUi / (tag + ".draws.bin")));
    const int boxes[][4] = {{458, 278, 522, 342}, {538, 278, 602, 342}, {398, 278, 442, 342}, {468, 258, 592, 263},
        {618, 268, 623, 342}};
    uint32_t opaqueWrong = 0, outsideWrong = 0, covered = 0, undrawn = 0;
    for (int y = 0; y < int(scene::height); ++y)
        for (int x = 0; x < int(scene::width); ++x)
        {
            const size_t at = (size_t(y) * scene::width + x) * 4;
            for (const auto& r : scene::opaqueRects)
                if (x >= r[0] && x < r[2] && y >= r[1] && y < r[3])
                {
                    ++covered;
                    opaqueWrong += std::memcmp(&after[at], &oldAfter[at], 4) != 0;
                    undrawn += std::memcmp(&after[at], &before[at], 4) == 0 ||
                        std::memcmp(&oldAfter[at], &oldBefore[at], 4) == 0;
                }
            bool inside = false;
            for (const auto& b : boxes)
                inside = inside || (x >= b[0] && x < b[2] && y >= b[1] && y < b[3]);
            if (!inside)
                outsideWrong += std::memcmp(&before[at], &after[at], 4) != 0 ||
                    std::memcmp(&oldBefore[at], &oldAfter[at], 4) != 0;
        }
    check("ui opaque pixels equal the old route " + tag, covered == 7200 && opaqueWrong == 0);
    check("ui opaque pixels are drawn in both routes " + tag, undrawn == 0);
    check("ui leaves other pixels alone " + tag, outsideWrong == 0);
}

void newMode(const Module& module, const fs::path& out, const fs::path& old)
{
    const vk_game::Api& api = *module.api;
    const scene::Level level;
    const auto options = [](int32_t capturePlay, scene::Plant plant = scene::Plant::None) {
        scene::Options o;
        o.worldGeneration = 101;
        o.capturePlay = capturePlay;
        o.plant = plant;
        return o;
    };
    fs::create_directories(out / "output");
    check("capture directory", captureRoot(out / "world"));
    check("output directory", SetEnvironmentVariableW(L"OGSR_VK_OUTPUT", fs::absolute(out / "output").c_str()) != 0);
    check("createDeferred", api.createDeferred(module.window, log, true));
    check("uploadLevel, textures, surfaceBegin", uploadLevel(api, level, 101));

    // The same frames as the old route, byte for byte.
    for (int32_t i = 0; i < static_cast<int32_t>(std::size(cases)); ++i)
    {
        const scene::Frame frame(level, options(i, cases[i].plant));
        check(std::string("packet ") + frame.error, frame.packet != nullptr);
        if (!frame.packet)
            return;
        submit(api, frame.frame, vk_frame::Status::Submitted, "", std::string("submitFrame ") + cases[i].name);
    }
    for (size_t i = 0; i < std::size(cases); ++i)
    {
        // The submit route stores R4's offset depth: lighting planes differ
        // from the old route, the geometry planes do not.
        const fs::path before = old / "world" / ("f" + std::to_string(i));
        const fs::path after = out / "world" / ("f" + std::to_string(i));
        for (const char* name : {"main.id.raw", "main.depth.raw", "main.issued", "main.albedo.raw",
                 "main.sky.raw", "main.weather.raw"})
        {
            const auto left = read(before / name);
            check(std::string("old = new ") + cases[i].name + ": " + name,
                !left.empty() && left == read(after / name));
        }
    }
    const fs::path baseline = out / "world" / "f0";

    // R4's stored depth per static mode; the old route is the zero offset.
    {
        const fs::path before = old / "world" / "f0";
        const struct { const char* name; uint32_t x; float k; } flat[] = {
            {"static Flat", spots[0].x, 0.025f}, {"static Flat cutout quad", draw1X, 0.025f},
            {"tree Flat", spots[1].x, 0.025f}, {"static parallax Bump height 1", draw2X, 0.05f}};
        for (const auto& c : flat)
        {
            const Position now = positionAt(baseline, c.x, spots[0].y);
            std::printf("  %s nz=%.4f depth=%.4f expected=%.4f\n", c.name, now.nz, now.depth,
                scene::quadDepth + now.nz * c.k);
            check(std::string("stored depth ") + c.name, now.nz < -0.5f && storedDepth(now, c.k));
            check(std::string("zero offset told apart: ") + c.name, !storedDepth(now, 0.f));
        }
        // The old route offsets parallax only.
        for (uint32_t i = 0; i < 3; ++i)
            check(std::string("planted zero offset detected: ") + flat[i].name,
                !storedDepth(positionAt(before, flat[i].x, spots[0].y), flat[i].k));
        for (const uint32_t i : {2u, 3u})
            check(std::string("stored depth Bump without parallax: ") + spots[i].name,
                storedDepth(positionAt(baseline, spots[i].x, spots[i].y), 0.f));

        const auto draw = [&](int32_t play, uint32_t glossMode, uint32_t modelMode) {
            scene::Options o = options(play);
            o.glossMode = glossMode;
            o.modelMode = modelMode;
            o.steepFoliage = modelMode == 11;
            o.generation = 200u + static_cast<uint32_t>(play);
            const scene::Frame frame(level, o);
            check("packet depth mode " + frame.error, frame.packet != nullptr);
            if (frame.packet)
                submit(api, frame.frame, vk_frame::Status::Submitted, "", "depth mode frame");
            return out / "world" / ("f" + std::to_string(play));
        };
        const struct { int32_t play; level_gloss::Mode mode; float k; const char* name; } statics[] = {
            {30, level_gloss::Mode::Foliage, 0.f, "static Foliage"},
            {31, level_gloss::Mode::Terrain, 0.025f, "static Terrain"},
            {32, level_gloss::Mode::TerrainFlat, 0.025f, "static TerrainFlat"}};
        for (const auto& c : statics)
        {
            const Position now = positionAt(draw(c.play, static_cast<uint32_t>(c.mode), 0), draw1X, spots[0].y);
            std::printf("  %s nz=%.4f depth=%.4f expected=%.4f\n", c.name, now.nz, now.depth,
                scene::quadDepth + now.nz * c.k);
            check(std::string("normal leans enough to see an offset: ") + c.name, std::fabs(now.nz) > 0.5f);
            check(std::string("stored depth ") + c.name, storedDepth(now, c.k));
            if (c.k != 0.f)
            {
                check(std::string("zero offset told apart: ") + c.name, !storedDepth(now, 0.f));
                check(std::string("planted zero offset detected: ") + c.name,
                    !storedDepth(positionAt(old / "world" / ("f" + std::to_string(c.play)), draw1X, spots[0].y), c.k));
            }
        }
        const struct { int32_t play; uint32_t mode; float k; const char* name; } modes[] = {
            {33, 1, 0.025f, "Flat"}, {34, 10, 0.025f, "FlatDetail"}, {35, 11, 0.f, "ArefFoliage"}};
        for (const auto& c : modes)
        {
            const fs::path dir = draw(c.play, 0, c.mode);
            for (const uint32_t i : {2u, 3u})
            {
                const Position now = positionAt(dir, spots[i].x, spots[i].y);
                std::printf("  model %s %s nz=%.4f depth=%.4f expected=%.4f\n", c.name, spots[i].name, now.nz,
                    now.depth, scene::quadDepth + now.nz * c.k);
                check(std::string("normal leans enough to see an offset: model ") + c.name + " " + spots[i].name,
                    std::fabs(now.nz) > 0.5f);
                check(std::string("stored depth model ") + c.name + " " + spots[i].name, storedDepth(now, c.k));
                // Both routes draw models with the offset, so no old frame has
                // none; the check is that this frame cannot pass as zero.
                if (c.k != 0.f)
                    check(std::string("zero offset told apart: model ") + c.name + " " + spots[i].name,
                        !storedDepth(now, 0.f));
            }
        }
    }

    // A new scene generation on the same level, with rigid, skinned and hands draws.
    {
        scene::Options o = options(8);
        o.generation = 202;
        const scene::Frame frame(level, o);
        submit(api, frame.frame, vk_frame::Status::Submitted, "", "new scene generation");
        samePlanes("new scene generation", baseline, out / "world" / "f8");
    }

    // StaticExtra cutout: draw 1 static, 2 static with parallax, 3 tree.
    const struct { int32_t play; uint32_t draw; bool parallax; float unchanged; const char* name; } cutouts[] = {
        {9, 1, false, 0.f, "static"}, {10, 3, false, scene::treeBindingRef, "tree"},
        {11, 2, true, 0.f, "static with parallax"}};
    for (const auto& c : cutouts)
    {
        scene::Frame frame(level, options(c.play));
        frame.extra[c.draw] = {scene::cutoutRef, 1, 0, 0};
        submit(api, frame.frame, vk_frame::Status::Submitted, "", std::string("cutout ") + c.name);
        const auto depth = read(out / "world" / ("f" + std::to_string(c.play)) / "main.depth.raw");
        const Coverage got = coverage(depth, c.draw, scene::cutoutRef, c.parallax);
        const Coverage ignored = coverage(depth, c.draw, c.unchanged, false);
        std::printf("  cutout %s tested=%u wrong=%u ignoredOverrideWrong=%u\n", c.name, got.tested, got.wrong,
            ignored.wrong);
        check(std::string("cutout coverage ") + c.name, got.tested > 1000 && got.wrong == 0);
        check(std::string("ignored override detected ") + c.name, ignored.wrong > 100);
        if (c.parallax)
            check("unshifted clip detected", coverage(depth, c.draw, scene::cutoutRef, false).wrong > 100);
    }

    // Wind without the Wind section is drawn still and logged once.
    for (const int32_t play : {12, 13})
    {
        scene::Frame frame(level, options(play));
        frame.extra[3].wind = 1;
        submit(api, frame.frame, vk_frame::Status::Submitted, "", "static wind");
        samePlanes("static wind drawn still", baseline, out / "world" / ("f" + std::to_string(play)));
    }
    size_t logs = 0;
    for (size_t at = lines.find("static wind ignored draws=1"); at != std::string::npos;
         at = lines.find("static wind ignored draws=1", at + 1))
        ++logs;
    check("static wind logged once", logs == 1);

    // R4's main-view state on this route: back faces culled, LESS_OR_EQUAL. The
    // front-facing quads of every frame above are the control that no draw type
    // disappears.
    {
        const auto winding = [&](int32_t play, uint32_t backFaces, bool coincident) {
            scene::Options o = options(play);
            o.backFaces = backFaces;
            o.coincident = coincident;
            const scene::Frame frame(level, o);
            check("packet winding " + frame.error, frame.packet != nullptr);
            if (frame.packet)
                submit(api, frame.frame, vk_frame::Status::Submitted, "", "winding frame");
            return out / "world" / ("f" + std::to_string(play));
        };
        for (uint32_t bit = 0; bit < 5; ++bit)
        {
            const fs::path turned = winding(55 + int32_t(bit), 1u << bit, false);
            for (uint32_t i = 0; i < 5; ++i)
            {
                const uint32_t before = idAt(baseline, spots[i].x, spots[i].y);
                const uint32_t after = idAt(turned, spots[i].x, spots[i].y);
                check(std::string("turned ") + spots[bit].name + ", " + spots[i].name +
                        (i == bit ? " culled" : " still drawn"),
                    before != 0 && before != ~0u && after == (i == bit ? 0u : before));
            }
        }
        // Tessellated: the patch pipelines must cull the same side.
        const auto patch = [&](int32_t play, uint32_t backFaces) {
            scene::Options o = options(play);
            o.backFaces = backFaces;
            o.modelMode = 6; // BumpPN on the rigid and skinned quads
            o.generation = 200u + static_cast<uint32_t>(play);
            const scene::Frame frame(level, o);
            check("packet tessellated " + frame.error, frame.packet != nullptr);
            if (frame.packet)
                submit(api, frame.frame, vk_frame::Status::Submitted, "", "tessellated winding frame");
            return out / "world" / ("f" + std::to_string(play));
        };
        const fs::path front = patch(63, 0);
        for (const uint32_t i : {2u, 3u})
        {
            const uint32_t id = idAt(front, spots[i].x, spots[i].y);
            check(std::string("tessellated front face drawn: ") + spots[i].name,
                id != 0 && id == idAt(baseline, spots[i].x, spots[i].y));
        }
        for (const uint32_t bit : {2u, 3u})
        {
            const fs::path turned = patch(62 + int32_t(bit), 1u << bit);
            for (const uint32_t i : {2u, 3u})
            {
                const uint32_t before = idAt(front, spots[i].x, spots[i].y);
                check(std::string("tessellated, turned ") + spots[bit].name + ", " + spots[i].name +
                        (i == bit ? " culled" : " still drawn"),
                    before != 0 && before != ~0u && idAt(turned, spots[i].x, spots[i].y) == (i == bit ? 0u : before));
            }
        }

        const fs::path twice = winding(60, 0, true);
        const uint32_t first = idAt(baseline, spots[0].x, spots[0].y);
        const uint32_t second = idAt(twice, spots[0].x, spots[0].y);
        check("the later of two equal depths wins", second != first && second != 0 && second != ~0u);
    }

    // Unused entries in the image, cube and mesh tables.
    {
        scene::Frame frame(level, options(14));
        const scene::UnusedTables tables(frame);
        submit(api, frame.frame, vk_frame::Status::Submitted, "", "unused table entries");
        samePlanes("unused table entries", baseline, out / "world" / "f14");
    }

    // Model modes 10-12 (the N7 modules) on the rigid and skinned quads.
    {
        // Centres of the two quads: (-12,-4,10) and (-4,-4,10).
        const size_t pixels[] = {252u * scene::width + 104u, 252u * scene::width + 248u};
        const auto draw = [&](int32_t play, const scene::Options& overrides, const std::string& what) {
            scene::Options o = overrides;
            o.worldGeneration = 101;
            o.capturePlay = play;
            o.generation = 200u + static_cast<uint32_t>(play);
            const scene::Frame frame(level, o);
            check("packet " + what + " " + frame.error, frame.packet != nullptr);
            if (frame.packet)
                submit(api, frame.frame, vk_frame::Status::Submitted, "", what);
            return out / "world" / ("f" + std::to_string(play));
        };
        const auto texel = [](const fs::path& dir, const char* name, size_t pixel, size_t size) {
            const auto bytes = read(dir / name);
            return bytes.size() >= (pixel + 1) * size
                ? std::vector<char>(bytes.begin() + pixel * size, bytes.begin() + (pixel + 1) * size)
                : std::vector<char>{};
        };
        // albedo is RGBA8, gloss in alpha.
        const auto gloss = [&](const fs::path& dir, size_t pixel) {
            const auto value = texel(dir, "main.albedo.raw", pixel, 4);
            return value.empty() ? -1 : int(static_cast<uint8_t>(value[3]));
        };
        const auto mode = [](uint32_t value) {
            scene::Options o;
            o.modelMode = value;
            return o;
        };
        const fs::path flatDetail = draw(15, mode(10), "mode 10 FlatDetail");
        const fs::path foliage = draw(16, mode(11), "mode 11 ArefFoliage");
        const fs::path color = draw(17, mode(12), "mode 12 ColorClassic");
        scene::Options o = mode(10);
        o.detailScale = 1.f;
        const fs::path wrongScale = draw(18, o, "planted mode 10 scale");
        o = mode(11);
        o.foliageGloss = 0.f;
        const fs::path noGloss = draw(19, o, "planted mode 11 gloss");
        o = mode(11);
        o.wetness = 0.9f;
        const fs::path wet = draw(20, o, "mode 11 wet");
        for (const size_t pixel : pixels)
        {
            const std::string at = pixel == pixels[0] ? " rigid" : " skinned";
            for (const auto& [dir, name] : {std::pair{flatDetail, "10"}, std::pair{foliage, "11"},
                     std::pair{color, "12"}})
            {
                const auto albedo = texel(dir, "main.albedo.raw", pixel, 4);
                check(std::string("mode ") + name + " drawn" + at, !albedo.empty() &&
                    albedo != texel(baseline, "main.albedo.raw", pixel, 4) &&
                    texel(dir, "main.id.raw", pixel, 4) == texel(baseline, "main.id.raw", pixel, 4));
            }
            check("mode 10 gloss" + at, gloss(flatDetail, pixel) == 2);
            check("mode 11 gloss" + at, std::abs(gloss(foliage, pixel) - 153) <= 1);
            check("planted zero foliage gloss detected" + at, gloss(noGloss, pixel) == 0);
            check("mode 11 wetness moves the normal" + at,
                texel(foliage, "main.position.raw", pixel, 8) != texel(wet, "main.position.raw", pixel, 8));
        }
        check("planted wrong detail scale detected",
            read(flatDetail / "main.albedo.raw") != read(wrongScale / "main.albedo.raw"));
    }

    // UI over the lit frame.
    for (const bool planted : {false, true})
    {
        scene::Frame frame(level, options(-1));
        const scene::Ui ui(planted ? 502 : 501, planted);
        frame.frame.ui = &ui.frame;
        frame.frame.deviceFrame = ui.frame.deviceFrame;
        const std::string tag = planted ? "planted" : "baseline";
        submit(api, frame.frame, vk_frame::Status::Submitted, "", "ui " + tag);
        checkUi(out / "output" / "flat" / ("d" + std::to_string(ui.frame.deviceFrame)), old / "ui", tag);
    }
    check("planted ui difference visible", read(out / "output" / "flat" / "d501" / "after.raw") !=
        read(out / "output" / "flat" / "d502" / "after.raw"));

    // Every section is rejected by name, and the device stays usable.
    const char* const sections[] = {"wind", "sun", "local", "wallmarks", "meadow", "equipment", "emissive",
        "forward", "blended"};
    for (uint32_t i = 0; i < 9; ++i)
    {
        scene::Frame frame(level, options(-1));
        frame.view.sections = 1u << i;
        submit(api, frame.frame, vk_frame::Status::Rejected, std::string("section_") + sections[i] + "_not_drawn",
            std::string("reject section ") + sections[i], 1u << i);
    }
    {
        const scene::Frame frame(level, options(-1));
        submit(api, frame.frame, vk_frame::Status::Submitted, "", "submit after rejections");
    }

    // Unload and a second level.
    check("unload", api.unloadWorld(101));
    check("second capture directory", captureRoot(out / "world2"));
    check("second level", uploadLevel(api, level, 102));
    {
        scene::Options o = options(0);
        o.worldGeneration = 102;
        o.generation = 103;
        const scene::Frame frame(level, o);
        submit(api, frame.frame, vk_frame::Status::Submitted, "", "second level frame");
        samePlanes("second level", baseline, out / "world2" / "f0");
    }
    check("second unload", api.unloadWorld(102));
    check("destroy clean", api.destroy());
    check("no validation messages", logged("validationErrors=0 validationWarnings=0"));
    SetEnvironmentVariableW(L"OGSR_VK_WORLD_CAPTURE", nullptr);
    SetEnvironmentVariableW(L"OGSR_VK_OUTPUT", nullptr);

    // Old frame calls are rejected by name on an uploadLevel level.
    lines.clear();
    check("create for old calls", api.createDeferred(module.window, log, true));
    check("level for old calls", uploadLevel(api, level, 101));
    check("worldFrame rejected", !api.worldFrame(101, nullptr, nullptr, 0, -1));
    check("treeFrame rejected", !api.treeFrame(101, nullptr, nullptr, 0, -1, nullptr, 0));
    check("litFrame rejected", !api.litFrame(101, nullptr, nullptr, 0, -1, nullptr, 0, nullptr));
    check("rigidFrame rejected", !api.rigidFrame(101, nullptr, nullptr, 0, -1, nullptr, 0, nullptr, nullptr, 0));
    check("skinFrame rejected",
        !api.skinFrame(101, nullptr, nullptr, 0, -1, nullptr, 0, nullptr, nullptr, 0, nullptr, 0));
    check("handsFrame rejected", !api.handsFrame(101, nullptr, nullptr, 0, -1, nullptr, 0, nullptr, nullptr, 0,
                                     nullptr, 0, nullptr, 0, nullptr));
    check("deferredFrame rejected", !api.deferredFrame(nullptr, nullptr));
    check("flatFrame rejected", !api.flatFrame(nullptr, nullptr, nullptr));
    for (const char* call : {"worldFrame", "treeFrame", "litFrame", "rigidFrame", "skinFrame", "handsFrame",
             "deferredFrame", "flatFrame"})
        check(std::string("named ") + call, logged((std::string(call) + "_rejected_on_uploadLevel_level").c_str()));
    check("unload after old calls", api.unloadWorld(101));
    check("destroy reports the rejections", !api.destroy());
    check("no validation messages after old calls", logged("validationErrors=0 validationWarnings=0"));
    check("nothing left loaded", !logged("unreleased"));
}

// Planted frames must differ from the baseline in at least one pixel plane.
bool planesDiffer(const fs::path& a, const fs::path& b)
{
    for (const char* name : {"main.id.raw", "main.color.raw", "main.depth.raw", "main.albedo.raw", "main.accum.raw",
             "main.scene.raw", "main.sky.raw", "main.weather.raw", "main.position.raw"})
    {
        const auto left = read(a / name), right = read(b / name);
        if (!left.empty() && left != right)
            return true;
    }
    return false;
}
}

int main(int argc, char** argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "compare" && argc == 4)
    {
        compare("compare", argv[2], argv[3]);
    }
    else if (mode == "old" && argc == 4 && !fs::exists(argv[3]))
    {
        Module module;
        if (!module.open(argv[2]))
        {
            std::printf("FAIL module, ABI or window\n");
            return 2;
        }
        const fs::path out = argv[3];
        oldMode(module, out);
        for (size_t i = 1; i < std::size(cases); ++i)
            check(std::string("planted difference visible: ") + cases[i].name,
                planesDiffer(out / "world" / "f0", out / "world" / ("f" + std::to_string(i))));
        check("planted difference visible: ui",
            read(out / "ui" / "baseline.after.raw") != read(out / "ui" / "planted.after.raw"));
    }
    else if (mode == "new" && argc == 5 && !fs::exists(argv[3]) && fs::is_directory(argv[4]))
    {
        Module module;
        if (!module.open(argv[2]))
        {
            std::printf("FAIL module, ABI or window\n");
            return 2;
        }
        newMode(module, argv[3], argv[4]);
    }
    else
    {
        std::printf("usage: n7_module_frames old <dll> <new outdir> | compare <dirA> <dirB> | "
                    "new <dll> <new outdir> <olddir>\n");
        return 2;
    }
    std::printf("RESULT %s failures=%d\n", failures ? "fail" : "pass", failures);
    return failures ? 1 : 0;
}
