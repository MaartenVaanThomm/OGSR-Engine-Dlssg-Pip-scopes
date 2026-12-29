// n7_module_frames: the synthetic level of module_frames_scene.h drawn through
// the module's DLL table. Resize tests show the window without activation.
// Run under the shared test lock with R5_WINDOW_POS=x,y and -bg_window last.
//   old <renderer_r5_vk.dll> <outdir>      old calls only (createDeferred and
//                                          flatFrame), works with a base DLL
//   compare <dirA> <dirB>                  byte comparison of two old outputs
//   new <renderer_r5_vk.dll> <outdir> <olddir>
//                                          uploadLevel and submitFrame, checked
//                                          against the old output
// outdir must not exist yet.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "level_local.h"
#include "window_mode.h"
#include "level_texture.h"
#include "module_frames_sections.h"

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
    bool planted = false; // renderer_r5_vk_planted.dll

    bool open(const char* path)
    {
        const HMODULE module = LoadLibraryA(path);
        const auto query = module ? reinterpret_cast<vk_game::Query>(GetProcAddress(module, "GetVkGameApi")) : nullptr;
        api = query ? query() : nullptr;
        planted = module && GetProcAddress(module, "r5vkPlanted");
        if (!api || api->abi != vk_game::version || api->bytes != sizeof(vk_game::Api) ||
            api->frameLayout != vk_frame::layout)
            return false;
        const auto& position = window_mode::position();
        if (window_mode::background() && !position.valid)
            return false;
        window = CreateWindowExA(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "STATIC", "n7_module_frames", WS_POPUP, position.x, position.y,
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

// One capture directory per play number under the current root: the module
// fails the frame that reuses one, and the files of the first would be scored.
std::set<std::string> claimedPlays;
std::string currentRoot;

void claimPlay(int32_t play)
{
    if (play >= 0 && !claimedPlays.insert(currentRoot + "/f" + std::to_string(play)).second)
        check("capture play used once: " + currentRoot + "/f" + std::to_string(play), false);
}

// The module reads this when it creates the level's World.
bool captureRoot(const fs::path& root)
{
    currentRoot = root.string();
    std::error_code error;
    fs::create_directories(root, error);
    return SetEnvironmentVariableW(L"OGSR_VK_WORLD_CAPTURE", fs::absolute(root).c_str()) != 0;
}

std::vector<uint32_t> receiptOf(const scene::Ui& ui) { return level_ui::receipt(ui.portable()); }

constexpr float fogTestNear = 13.f, fogTestFar = 40.f;

// Strong fog on the z = 10 quads, where R4's blend into the sky is large.
constexpr float skyTestNear = 2.f, skyTestFar = 14.f;

scene::Options fogOptions(int32_t capturePlay, bool fogged, float nearFog = fogTestNear, float farFog = fogTestFar)
{
    scene::Options o;
    o.capturePlay = capturePlay;
    o.sunActive = false;
    o.sunAhead = true;
    if (fogged)
        o.fogNear = nearFog, o.fogFar = farFog;
    return o;
}

float halfToFloat(uint16_t h)
{
    const int exponent = (h >> 10) & 31, mantissa = h & 1023;
    const float value = exponent ? std::ldexp(float(mantissa + 1024), exponent - 25) : std::ldexp(float(mantissa), -24);
    return h & 0x8000 ? -value : value;
}

// R4 is the expectation; the other two are planted faults of its sky blend.
enum class Blend { R4, Skipped, Linear };

// R4's screenspace_fog.h and combine_1 sky blend on the pixels of the z = 10 quads, against the same
// frame without fog. The view is identity, so view and world coordinates agree.
struct Fog { uint32_t clear = 0, clearChanged = 0, fogged = 0, visible = 0, wrong = 0; };
Fog fogCheck(const fs::path& base, const fs::path& fogged, Blend blend = Blend::R4,
    float fogNear = fogTestNear, float fogFar = fogTestFar)
{
    Fog out;
    const size_t pixels = size_t(scene::width) * scene::height;
    const auto depth = read(base / "main.depth.raw"), a = read(base / "main.scene.raw"), b = read(fogged / "main.scene.raw"),
               position = read(base / "main.position.raw"), sky = read(fogged / "main.weather.raw");
    if (depth.size() != pixels * 4 || a.size() != pixels * 8 || b.size() != pixels * 8 || position.size() != pixels * 8 ||
        sky.size() != pixels * 8)
        return out;
    // The resolve rebuilds P from the stored view depth, which the submit route
    // offsets from the quads' plane by up to 0.025.
    const float quad = scene::projection[10] + scene::projection[14] / scene::quadDepth;
    const float fog[3] = {0.4f, 0.5f, 0.6f}, sun[3] = {1.f, 0.9f, 0.8f};
    for (uint32_t py = 0; py < scene::height; ++py)
        for (uint32_t px = 0; px < scene::width; ++px)
        {
            const size_t at = size_t(py) * scene::width + px;
            float d;
            std::memcpy(&d, &depth[at * 4], 4);
            if (std::fabs(d - quad) > 2e-6f)
                continue;
            uint16_t stored;
            std::memcpy(&stored, &position[at * 8 + 4], 2);
            const float z = halfToFloat(stored);
            const float x = ((px + 0.5f) / (scene::width / 2.f) - 1.f) * z / scene::m0;
            const float y = (1.f - (py + 0.5f) / (scene::height / 2.f)) * z / scene::m5;
            const float length = std::sqrt(x * x + y * y + z * z);
            const float distance = std::clamp((length - fogNear) / (fogFar - fogNear), 0.f, 1.f);
            if (length < fogNear - 0.05f)
            {
                ++out.clear;
                out.clearChanged += std::memcmp(&a[at * 8], &b[at * 8], 8) != 0;
                continue;
            }
            if (length < fogNear + 0.05f)
                continue;
            const float t = std::clamp((y - 8.f) / -16.f, 0.f, 1.f), height = t * t * (3.f - 2.f * t);
            const float amount = std::clamp(distance + height * distance * 1.3f, 0.f, 1.f);
            const float facing = std::clamp(z / length, 0.f, 1.f);
            ++out.fogged;
            bool visible = false, wrong = false;
            for (uint32_t c = 0; c < 3; ++c)
            {
                uint16_t before, after;
                std::memcpy(&before, &a[at * 8 + c * 2], 2);
                std::memcpy(&after, &b[at * 8 + c * 2], 2);
                const float encoded = std::pow(std::max(halfToFloat(before), 0.f), 1.f / 2.2f);
                const float sunFog = fog[c] + (sun[c] - fog[c]) * facing;
                const float colour = fog[c] + (sunFog - fog[c]) * height * 0.1f;
                float expected = encoded + (colour - encoded) * amount;
                // main.weather.raw holds the encoded sky and clouds.
                uint16_t stored_sky;
                std::memcpy(&stored_sky, &sky[at * 8 + c * 2], 2);
                const float behind = halfToFloat(stored_sky), toSky = distance * distance * distance;
                if (blend == Blend::R4)
                    expected += (behind - expected) * toSky;
                else if (blend == Blend::Linear)
                {
                    const float linear = std::pow(std::max(expected, 0.f), 2.2f);
                    expected = std::pow(linear + (std::pow(std::max(behind, 0.f), 2.2f) - linear) * toSky, 1.f / 2.2f);
                }
                const float got = std::pow(std::max(halfToFloat(after), 0.f), 1.f / 2.2f);
                wrong = wrong || std::fabs(got - expected) > 1.f / 255.f;
                visible = visible || std::fabs(got - encoded) > 6.f / 255.f;
            }
            out.wrong += wrong;
            out.visible += visible;
        }
    return out;
}

// R4's tree hemisphere code on the gradient quad (trunc(saturate(h) * 255.9),
// bits 13..20 of position.w). R4 clamps per vertex; the others are planted faults.
enum class Hemi { PerVertex, None, PerPixel };
struct HemiCount { uint32_t pixels = 0, wrong = 0; };
HemiCount hemiCheck(const fs::path& dir, Hemi how)
{
    HemiCount out;
    const size_t pixels = size_t(scene::width) * scene::height;
    const auto id = read(dir / "main.id.raw"), position = read(dir / "main.position.raw");
    if (id.size() != pixels * 4 || position.size() != pixels * 8)
        return out;
    for (uint32_t py = 0; py < scene::height; ++py)
        for (uint32_t px = 0; px < scene::width; ++px)
        {
            const size_t at = size_t(py) * scene::width + px;
            uint32_t object;
            std::memcpy(&object, &id[at * 4], 4);
            if (object != 104u) // visual 103, the tree (id is visual + 1)
                continue;
            const float y = (1.f - (py + 0.5f) / (scene::height / 2.f)) * scene::quadDepth / scene::m5;
            const float t = std::clamp((y - scene::quadBottom) / scene::quadSize, 0.f, 1.f);
            const float hemi = how == Hemi::PerVertex ? 0.3f + 0.5f * t
                : how == Hemi::PerPixel ? std::max(0.8f * t, 0.3f) : 0.8f * t;
            uint16_t texel;
            std::memcpy(&texel, &position[at * 8 + 6], 2);
            // position.w is stored as RGBA16F, so the code is read back from the half.
            const float word = halfToFloat(texel);
            uint32_t bits;
            std::memcpy(&bits, &word, 4);
            const int code = static_cast<int>((bits >> 13) & 255u);
            ++out.pixels;
            out.wrong += std::abs(code - static_cast<int>(hemi * 255.9f)) > 2;
        }
    return out;
}

// R4's light colour: accum_omni_unshadowed.ps takes it raw, accum_base.ps
// linearises it. The accumulation is the white frame times that factor, so the
// shadowed lights' part is (with them - point only).
struct RawCount { uint32_t pixels = 0, wrong = 0; };
enum class Factor { R4, AllLinear, AllRaw };
struct PointTolerance { double absolute = 0, relative = 0; uint32_t minControl = 0; };
PointTolerance pointTolerance()
{
    PointTolerance out;
    std::ifstream file(POINT_RAW_TOLERANCE);
    for (std::string line; std::getline(file, line);)
    {
        const size_t space = line.find(' ');
        if (line.empty() || line[0] == '#' || space == std::string::npos)
            continue;
        const std::string key = line.substr(0, space);
        const double value = std::stod(line.substr(space + 1));
        if (key == "light_absolute")
            out.absolute = value;
        else if (key == "light_relative")
            out.relative = value;
        else if (key == "min_control_pixels")
            out.minControl = static_cast<uint32_t>(value);
    }
    return out;
}
RawCount colourCheck(const fs::path& pointWhite, const fs::path& white, const fs::path& got, const float (&colour)[3],
    Factor factor, const PointTolerance& tolerance)
{
    RawCount out;
    const size_t pixels = size_t(scene::width) * scene::height;
    const auto id = read(got / "main.id.raw"), p = read(pointWhite / "main.accum.raw"),
               w = read(white / "main.accum.raw"), c = read(got / "main.accum.raw");
    if (id.size() != pixels * 4 || p.size() != pixels * 8 || w.size() != pixels * 8 || c.size() != pixels * 8)
        return out;
    for (size_t at = 0; at < pixels; ++at)
    {
        uint32_t object;
        std::memcpy(&object, &id[at * 4], 4);
        if (!object)
            continue;
        ++out.pixels;
        bool wrong = false;
        for (uint32_t k = 0; k < 3; ++k)
        {
            uint16_t a, b, d;
            std::memcpy(&a, &p[at * 8 + k * 2], 2);
            std::memcpy(&b, &w[at * 8 + k * 2], 2);
            std::memcpy(&d, &c[at * 8 + k * 2], 2);
            const double point = halfToFloat(a), shadowed = halfToFloat(b) - point;
            const double raw = colour[k], linear = std::pow(raw, 2.2);
            const double want = point * (factor == Factor::AllLinear ? linear : raw) +
                shadowed * (factor == Factor::AllRaw ? raw : linear);
            wrong = wrong || std::fabs(halfToFloat(d) - want) > tolerance.absolute + tolerance.relative * std::fabs(want);
        }
        out.wrong += wrong;
    }
    return out;
}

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
        options.fogNear = 0.f, options.fogFar = 100.f;
        const scene::Frame frame(level, options);
        check(std::string("packet ") + cases[i].name + " " + frame.error, frame.packet != nullptr);
        if (!frame.packet)
            break;
        claimPlay(i);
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

    lines.clear();
    check("capture directory without sun", captureRoot(out / "world_nosun"));
    check("createDeferred without sun", api.createDeferred(module.window, log, true));
    check("uploadWorld without sun", api.uploadWorld(&buffers));
    check("textures without sun", textures(api, level, 101));
    check("surfaceBegin without sun", surface(api, level, 101));
    for (int32_t i = 0; i < static_cast<int32_t>(std::size(cases)); ++i)
    {
        scene::Options options;
        options.capturePlay = i;
        options.plant = cases[i].plant;
        options.sunActive = false;
        const scene::Frame frame(level, options);
        check(std::string("packet without sun ") + cases[i].name, frame.packet != nullptr);
        if (!frame.packet)
            break;
        claimPlay(i);
        check(std::string("deferredFrame without sun ") + cases[i].name,
            api.deferredFrame(&frame.flatScene, frame.packet));
    }
    check("unload without sun", api.unloadWorld(101));
    check("destroy without sun clean", api.destroy());
    check("without sun: no validation messages", logged("validationErrors=0 validationWarnings=0"));
    check("sun visible in the old route",
        read(out / "world" / "f0" / "main.accum.raw") != read(out / "world_nosun" / "f0" / "main.accum.raw"));

    // The M1 linear fog, as the planted heightFog=0 for the new route's fog check.
    lines.clear();
    check("capture directory fog", captureRoot(out / "world_fog"));
    check("createDeferred fog", api.createDeferred(module.window, log, true));
    check("uploadWorld fog", api.uploadWorld(&buffers));
    check("textures fog", textures(api, level, 101));
    check("surfaceBegin fog", surface(api, level, 101));
    for (int32_t i = 0; i < 2; ++i)
    {
        scene::Options options = fogOptions(i, i == 1);
        const scene::Frame frame(level, options);
        check("packet fog " + frame.error, frame.packet != nullptr);
        if (!frame.packet)
            break;
        claimPlay(i);
        check("deferredFrame fog", api.deferredFrame(&frame.flatScene, frame.packet));
    }
    check("unload fog", api.unloadWorld(101));
    check("destroy fog clean", api.destroy());
    check("fog: no validation messages", logged("validationErrors=0 validationWarnings=0"));

    // The M1 route culls nothing and keeps the first of two equal depths.
    lines.clear();
    check("capture directory winding", captureRoot(out / "world_winding_nosun"));
    check("createDeferred winding", api.createDeferred(module.window, log, true));
    check("uploadWorld winding", api.uploadWorld(&buffers));
    check("textures winding", textures(api, level, 101));
    check("surfaceBegin winding", surface(api, level, 101));
    for (int32_t i = 0; i < 2; ++i)
    {
        scene::Options options;
        options.capturePlay = i;
        options.sunActive = false;
        options.backFaces = i ? 0u : 31u;
        options.coincident = i == 1;
        const scene::Frame frame(level, options);
        check("packet winding " + frame.error, frame.packet != nullptr);
        if (!frame.packet)
            break;
        claimPlay(i);
        check("deferredFrame winding", api.deferredFrame(&frame.flatScene, frame.packet));
    }
    check("unload winding", api.unloadWorld(101));
    check("destroy winding clean", api.destroy());
    check("winding: no validation messages", logged("validationErrors=0 validationWarnings=0"));
    for (const Spot& spot : spots)
    {
        const uint32_t drawn = idAt(out / "world_nosun" / "f0", spot.x, spot.y);
        check(std::string("M1 draws the back face: ") + spot.name,
            drawn != 0 && drawn != ~0u && idAt(out / "world_winding_nosun" / "f0", spot.x, spot.y) == drawn);
    }
    check("M1 keeps the first of two equal depths",
        idAt(out / "world_winding_nosun" / "f1", spots[0].x, spots[0].y) ==
            idAt(out / "world_nosun" / "f0", spots[0].x, spots[0].y));
    SetEnvironmentVariableW(L"OGSR_VK_WORLD_CAPTURE", nullptr);
}

constexpr const char* planes[] = {"main.id.raw", "main.color.raw", "main.depth.raw", "main.issued",
    "main.position.raw", "main.albedo.raw", "main.accum.raw", "main.scene.raw", "main.sky.raw", "main.weather.raw"};

// The planes that carry no scene generation.
// A draw of mesh 0 moved far to the right of the view.
void offScreen(vk_frame::EmissiveDraw& d, uint32_t image, uint32_t indices)
{
    for (int i = 0; i < 4; ++i)
        d.model.world[i * 5] = d.model.objectWorld[i * 5] = 1.f;
    d.model.world[12] = d.model.objectWorld[12] = 1000.f;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 4; ++k)
                d.model.wvp[r * 4 + c] += d.model.world[r * 4 + k] * scene::projection[k * 4 + c];
    d.model.model = 7;
    d.model.indexCount = indices, d.model.vertexCount = 4;
    d.model.image = vk_frame::unused;
    d.mode = static_cast<uint32_t>(level_emissive::Mode::Emissive);
    d.image = image;
}

// The accumulation may differ by one half-float step per channel: the split
// stores the sun before the lights are added.
void sameWithinHalfStep(const std::string& what, const fs::path& a, const fs::path& b)
{
    const auto left = read(a / "main.accum.raw"), right = read(b / "main.accum.raw");
    int largest = left.empty() || left.size() != right.size() ? 1 << 30 : 0;
    size_t differing = 0;
    for (size_t at = 0; at + 2 <= left.size() && left.size() == right.size(); at += 2)
    {
        uint16_t p, q;
        std::memcpy(&p, &left[at], 2);
        std::memcpy(&q, &right[at], 2);
        const auto ordered = [](uint16_t h) { return h & 0x8000 ? -int(h & 0x7fff) : int(h); };
        const int steps = std::abs(ordered(p) - ordered(q));
        largest = std::max(largest, steps);
        differing += steps != 0;
    }
    std::printf("  %s: largest accumulation difference %d half-float steps, %zu channels differ\n", what.c_str(),
        largest, differing);
    check(what + ": accumulation within one half-float step", largest <= 1);
    for (const char* name : {"main.id.raw", "main.albedo.raw", "main.position.raw"})
        check(what + ": " + name, read(a / name) == read(b / name));
}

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
    if (status != vk_frame::Status::Rejected && frame.views && frame.views[0].scene)
        claimPlay(frame.views[0].scene->capturePlay);
    const bool accepted = api.submitFrame(&frame, &result);
    const bool ok = result.status == static_cast<uint32_t>(status) && token == result.token &&
        result.section == section && accepted == (status == vk_frame::Status::Submitted || status == vk_frame::Status::Skipped);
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
        const fs::path before = old / "world_nosun" / ("f" + std::to_string(i));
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
    check("the host runs with -r5_frame_log: frame log on and per-frame rows",
        logged("R5VK frame log on") && logged("R5VK world presented "));

    // Height fog: nothing before fogNear, R4's formula beyond it.
    {
        for (const int32_t play : {61, 62})
        {
            scene::Options o = fogOptions(play, play == 62);
            o.worldGeneration = 101;
            const scene::Frame frame(level, o);
            submit(api, frame.frame, vk_frame::Status::Submitted, "", play == 62 ? "fog frame" : "fog base frame");
        }
        const Fog got = fogCheck(out / "world" / "f61", out / "world" / "f62");
        std::printf("  fog clear=%u clearChanged=%u fogged=%u visible=%u wrong=%u\n", got.clear, got.clearChanged,
            got.fogged, got.visible, got.wrong);
        check("no fog before fogNear", got.clear > 500 && got.clearChanged == 0);
        check("fog visible at distance", got.fogged > 1000 && got.visible > 1000);
        check("fog matches R4's height fog", got.fogged > 1000 && got.wrong == 0);
        for (const int32_t play : {361, 362})
        {
            scene::Options o = fogOptions(play, play == 362, skyTestNear, skyTestFar);
            o.worldGeneration = 101;
            const scene::Frame frame(level, o);
            submit(api, frame.frame, vk_frame::Status::Submitted, "", play == 362 ? "sky blend frame" : "sky blend base frame");
        }
        const fs::path clearSky = out / "world" / "f361", foggedSky = out / "world" / "f362";
        const Fog blended = fogCheck(clearSky, foggedSky, Blend::R4, skyTestNear, skyTestFar);
        const Fog skipped = fogCheck(clearSky, foggedSky, Blend::Skipped, skyTestNear, skyTestFar);
        const Fog inLinear = fogCheck(clearSky, foggedSky, Blend::Linear, skyTestNear, skyTestFar);
        std::printf("  sky blend fogged=%u wrong=%u, planted skipped wrong=%u, planted linear wrong=%u\n",
            blended.fogged, blended.wrong, skipped.wrong, inLinear.wrong);
        check("fog blends into the sky as R4's combine_1", blended.fogged > 1000 && blended.wrong == 0);
        check("planted skipped sky blend detected", skipped.wrong > 500);
        check("planted linear sky blend detected", inLinear.wrong > 500);
        const Fog linear = fogCheck(old / "world_fog" / "f0", old / "world_fog" / "f1");
        std::printf("  planted heightFog=0 fogged=%u wrong=%u\n", linear.fogged, linear.wrong);
        check("planted heightFog=0 detected", linear.wrong > 500);
    }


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

        // The old route keeps its play numbers; 30-35 are the sun frames here.
        const auto draw = [&](int32_t oldPlay, uint32_t glossMode, uint32_t modelMode) {
            const int32_t play = oldPlay + 36;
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

    // Tree wind. Draw 3 is the only tree; its instance stands on quadBottom.
    {
        const auto windy = [&](int32_t play, uint32_t mode, float direction, float strength, const std::string& what) {
            scene::Frame frame(level, options(play));
            vk_frame::Wind wind{};
            wind.image = 1;
            wind.direction = direction;
            wind.velocity = 1000.f * strength;
            wind.anim[2] = 0.3f - scene::quadBottom; // phase 0.3: a strong wave
            wind.setup[1] = 1.f, wind.setup[2] = 4.f, wind.setup[3] = strength;
            frame.extra[3].wind = mode;
            frame.view.sections = vk_frame::Section::wind;
            frame.view.wind = &wind;
            submit(api, frame.frame, vk_frame::Status::Submitted, "", what);
            return out / "world" / ("f" + std::to_string(play));
        };
        // Mean x of the tree's own id; taken at the centre of the still quad.
        const auto centroid = [&](const fs::path& dir) {
            const auto ids = read(dir / "main.id.raw"), stillIds = read(baseline / "main.id.raw");
            const float z = scene::quadDepth, x = scene::quadLeft[3] + scene::quadSize / 2;
            const float y = scene::quadBottom + scene::quadSize / 2;
            const auto px = uint32_t((x * scene::m0 / z + 1) * scene::width / 2);
            const auto py = uint32_t((1 - y * scene::m5 / z) * scene::height / 2);
            double sum = 0, count = 0;
            if (ids.size() == size_t(scene::width) * scene::height * 4 && ids.size() == stillIds.size() &&
                px < scene::width && py < scene::height)
                for (uint32_t row = 0; row < scene::height; ++row)
                    for (uint32_t column = 0; column < scene::width; ++column)
                        if (!std::memcmp(&ids[(size_t(row) * scene::width + column) * 4],
                                &stillIds[(size_t(py) * scene::width + px) * 4], 4))
                            sum += column, ++count;
            return count ? sum / count : 0.;
        };
        const float east = 1.57079f, west = -1.57079f;
        const fs::path trunk = windy(20, 1, east, 1.f, "trunk wind");
        const fs::path again = windy(21, 1, east, 1.f, "trunk wind again");
        samePlanes("trunk wind repeats", trunk, again);
        const fs::path weak = windy(22, 1, east, 0.1f, "trunk wind, weaker");
        const fs::path wrong = windy(23, 1, west, 1.f, "trunk wind, wrong direction");
        const double still = centroid(baseline), moved = centroid(trunk);
        std::printf("  tree centroid still=%.2f east=%.2f weak=%.2f west=%.2f\n", still, moved, centroid(weak),
            centroid(wrong));
        check("trunk wind moves the tree east", still > 0 && moved > still + 1);
        check("weaker wind moves it less", centroid(weak) > still && centroid(weak) < moved - 0.5);
        check("wrong direction detected", centroid(wrong) < still - 1);
        samePlanes("still tree mode under wind", baseline, windy(24, 2, east, 1.f, "still tree under wind"));
        check("branch wind moves the tree",
            read(windy(25, 3, east, 1.f, "branch wind") / "main.depth.raw") != read(baseline / "main.depth.raw"));
        // No velocity and no minimum speed (setup[3]): the trunk and branch
        // modules must reproduce the still tree in every plane.
        samePlanes("trunk wind of speed zero", baseline, windy(27, 1, east, 0.f, "trunk wind, speed zero"));
        samePlanes("branch wind of speed zero", baseline, windy(28, 3, east, 0.f, "branch wind, speed zero"));
        scene::Frame frame(level, options(26));
        frame.extra[3].wind = 1;
        submit(api, frame.frame, vk_frame::Status::Submitted, "", "after wind, section inactive");
        samePlanes("inactive wind after active", baseline, out / "world" / "f26");
    }

    // Tree hemisphere: R4 clamps to 0.3..1 per vertex for deffer_tree and
    // deffer_tree_branch with a bump texture, and not otherwise.
    {
        const auto leaf = [&](int32_t play, uint32_t mode, bool bump, bool section, const std::string& what) {
            scene::Options o = options(play);
            o.leafHemi = true;
            o.treeBump = bump;
            scene::Frame frame(level, o);
            vk_frame::Wind wind{};
            wind.image = 1;
            wind.setup[1] = 1.f, wind.setup[2] = 4.f; // speed zero: the quad stays put
            frame.extra[3].wind = mode;
            if (section)
                frame.view.sections = vk_frame::Section::wind, frame.view.wind = &wind;
            submit(api, frame.frame, vk_frame::Status::Submitted, "", what);
            return out / "world" / ("f" + std::to_string(play));
        };
        const auto expect = [&](const fs::path& dir, bool clamped, const std::string& what) {
            const HemiCount r4 = hemiCheck(dir, clamped ? Hemi::PerVertex : Hemi::None);
            const HemiCount none = hemiCheck(dir, clamped ? Hemi::None : Hemi::PerVertex);
            const HemiCount late = hemiCheck(dir, Hemi::PerPixel);
            std::printf("  %s: pixels=%u wrong=%u, planted %s wrong=%u, planted per-pixel wrong=%u\n", what.c_str(),
                r4.pixels, r4.wrong, clamped ? "no clamp" : "clamp", none.wrong, late.wrong);
            check(what + " hemisphere as R4", r4.pixels > 500 && r4.wrong == 0);
            check(what + (clamped ? ": planted no clamp detected" : ": planted clamp detected"), none.wrong > 200);
            check(what + ": planted per-pixel clamp detected", late.wrong > 200);
        };
        expect(leaf(371, 1, true, true, "leaf trunk"), true, "trunk bump tree");
        expect(leaf(372, 3, true, true, "leaf branch"), true, "branch bump tree");
        expect(leaf(373, 1, true, false, "leaf still pipeline"), true, "bump tree without the wind section");
        expect(leaf(374, 2, true, true, "leaf s tree"), false, "s bump tree");
        expect(leaf(375, 1, false, true, "leaf flat tree"), false, "flat tree");
    }

    // Sun. One static caster at depth 0.25 of a light looking along +z, in
    // front of the receivers (z = 10 is depth 0.5); only cascade 0 is used.
    {
        constexpr float half = 20.f;
        enum class Caster { None, Level, AlphaModel };
        const auto sunny = [&](int32_t play, Caster caster, float shift, const std::string& what) {
            scene::Frame frame(level, options(play));
            const float transform[16] = {1 / half, 0, 0, 0, 0, 1 / half, 0, 0, 0, 0, 0, 0, shift / half, 0, 0.25f, 1};
            const float quadOnly[16] = {1 / half, 0, 0, 0, 0, 1 / half, 0, 0, 0, 0, 0.025f, 0, 0, 0, 0, 1};
            vk_frame::Wind wind{};
            wind.image = 1;
            wind.setup[1] = 1.f, wind.setup[2] = 4.f;
            vk_frame::SunShadows sun{};
            for (uint32_t c = 0; c < 3; ++c)
            {
                std::memcpy(sun.cascades[c].transform, transform, sizeof(transform));
                float* v = sun.volume[c];
                v[0] = v[5] = 1 / 50.f, v[14] = 0.8f, v[15] = 1.f;
                float* s = sun.shadow[c];
                s[0] = 0.5f / half, s[5] = -0.5f / half, s[10] = 0.05f, s[12] = s[13] = 0.5f, s[15] = 1.f;
            }
            sun.nearEdge = 1536, sun.farEdge = 1024;

            const vk_frame::PassItem staticItem{0, static_cast<uint32_t>(vk_frame::ItemKind::Level), 0};
            vk_frame::LevelDraw statics{};
            const level_view::Draw& quad = frame.draws[0];
            statics.visual = quad.visual, statics.material = quad.material;
            statics.stride = quad.stride, statics.baseVertex = quad.baseVertex;
            statics.vertexCount = quad.vertexCount, statics.firstIndex = quad.firstIndex;
            statics.indexCount = quad.indexCount, statics.lod = -1;
            statics.image = vk_frame::unused;
            statics.mode = static_cast<uint32_t>(level_shadow::Mode::Opaque);

            // The same quad as a rigid model, its left half cut out by alpha.
            struct ModelVertex { float position[3], uv[2]; uint16_t joints[4]; float weights[4]; };
            static_assert(sizeof(ModelVertex) == 44);
            const float l = scene::quadLeft[0], b = scene::quadBottom, e = scene::quadSize, z = scene::quadDepth;
            const ModelVertex vertices[4] = {{{l, b, z}, {0, 1}}, {{l, b + e, z}, {0, 0}},
                {{l + e, b + e, z}, {1, 0}}, {{l + e, b, z}, {1, 1}}};
            const uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
            const vk_frame::Mesh mesh{1, vertices, indices, static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel),
                44, 4, 6, 0, 0};
            std::vector<uint8_t> bands(64, 255);
            for (uint32_t i = 0; i < 16; ++i)
                bands[i * 4 + 3] = (i % 4) < 2 ? 0 : 255;
            std::vector<vk_game::DeferredModelImage> images;
            vk_game::DeferredPacket packet{};
            vk_frame::ModelDraw model{};
            const vk_frame::PassItem modelItem{0, static_cast<uint32_t>(vk_frame::ItemKind::Model), 0};

            vk_frame::CasterGraph& graph = sun.cascades[0];
            if (caster == Caster::Level)
            {
                graph.order = {&staticItem, 1, 0};
                graph.statics = &statics;
                graph.staticCount = 1;
            }
            else if (caster == Caster::AlphaModel && frame.packet)
            {
                packet = *frame.packet;
                images.assign(packet.modelImages, packet.modelImages + packet.modelImageCount);
                static const char name[] = "bands";
                images.push_back({name, 5, 4, 4, 1, static_cast<uint32_t>(level_texture::Format::RGBA8),
                    level_model_surface::hashBytes(bands.data(), bands.size()), bands.data(), 64});
                packet.modelImages = images.data();
                packet.modelImageCount = static_cast<uint32_t>(images.size());
                frame.view.deferred = &packet;
                frame.frame.images = images.data();
                frame.frame.imageCount = packet.modelImageCount;
                for (int i = 0; i < 4; ++i)
                    model.objectWorld[i * 5] = model.world[i * 5] = 1.f;
                std::memcpy(model.wvp, quadOnly, sizeof(quadOnly));
                model.model = 7;
                model.indexCount = 6, model.vertexCount = 4;
                model.image = packet.modelImageCount - 1;
                model.alphaRef = 0.5f;
                graph.order = {&modelItem, 1, 0};
                graph.models = &model;
                graph.modelCount = 1;
                frame.frame.meshes = &mesh;
                frame.frame.meshCount = 1;
            }
            frame.view.sections = vk_frame::Section::wind | vk_frame::Section::sun;
            frame.view.wind = &wind;
            frame.view.sun = &sun;
            submit(api, frame.frame, vk_frame::Status::Submitted, "", what);
            return out / "world" / ("f" + std::to_string(play));
        };
        // Accum pixels inside one static quad (0 or 1), away from its edges,
        // columns [from, from + 40) of the quad: darker and brighter counts.
        struct Change { uint32_t tested = 0, darker = 0, brighter = 0; };
        const auto change = [&](const fs::path& a, const fs::path& b, uint32_t quad, uint32_t from) {
            const auto before = read(a / "main.accum.raw"), after = read(b / "main.accum.raw");
            Change got;
            if (before.size() != size_t(scene::width) * scene::height * 8 || after.size() != before.size())
                return got;
            const uint32_t left = quad ? 182 : 38;
            for (uint32_t y = 46; y < 134; ++y)
                for (uint32_t x = left + from; x < left + from + 40; ++x)
                {
                    uint16_t p[4], q[4];
                    std::memcpy(p, &before[(size_t(y) * scene::width + x) * 8], 8);
                    std::memcpy(q, &after[(size_t(y) * scene::width + x) * 8], 8);
                    // Non-negative halves order as their bits.
                    ++got.tested;
                    got.darker += q[0] < p[0];
                    got.brighter += q[0] > p[0];
                }
            return got;
        };
        const fs::path lit = sunny(30, Caster::None, 0.f, "sun, no caster");
        const fs::path occluded = sunny(31, Caster::Level, 0.f, "sun, caster");
        const fs::path again = sunny(32, Caster::Level, 0.f, "sun, caster again");
        samePlanes("sun repeats", occluded, again);
        const fs::path moved = sunny(33, Caster::Level, 8.f, "sun, caster moved");
        const Change sunlit = change(baseline, lit, 0, 0), here = change(lit, occluded, 0, 0),
            there = change(lit, occluded, 1, 0), movedHere = change(lit, moved, 0, 0),
            movedThere = change(lit, moved, 1, 0);
        std::printf("  sun lit: brighter=%u/%u; caster: quad0 darker=%u quad1 darker=%u; moved: quad0 darker=%u "
                    "quad1 darker=%u\n",
            sunlit.brighter, sunlit.tested, here.darker, there.darker, movedHere.darker, movedThere.darker);
        check("sun lights the frame", sunlit.brighter == sunlit.tested && sunlit.tested > 0);
        check("caster shadows its quad", here.darker == here.tested && here.tested > 0 && !here.brighter);
        check("caster leaves the other quad", !there.darker && !there.brighter);
        check("wrong caster transform detected",
            !movedHere.darker && movedThere.darker == movedThere.tested && movedThere.tested > 0);
        const fs::path alpha = sunny(34, Caster::AlphaModel, 0.f, "sun, alpha model caster");
        const Change cut = change(lit, alpha, 0, 0), solid = change(lit, alpha, 0, 55);
        std::printf("  sun alpha caster: cut half darker=%u opaque half darker=%u/%u\n", cut.darker, solid.darker,
            solid.tested);
        check("alpha model caster shadows its opaque half only",
            !cut.darker && solid.darker == solid.tested && solid.tested > 0);

        {
            scene::Frame frame(level, options(35));
            submit(api, frame.frame, vk_frame::Status::Submitted, "", "after sun, section inactive");
            samePlanes("inactive sun after active", baseline, out / "world" / "f35");
        }
        const vk_frame::SunShadows sun{};
        vk_frame::Wind wind{};
        wind.image = 1;
        {
            scene::Frame frame(level, options(-1));
            frame.view.sections = vk_frame::Section::sun;
            frame.view.sun = &sun;
            submit(api, frame.frame, vk_frame::Status::Rejected, "sun_needs_wind", "sun without wind", 1u);
        }
        {
            scene::Options o = options(-1);
            o.sunActive = false;
            scene::Frame frame(level, o);
            frame.view.sections = vk_frame::Section::wind | vk_frame::Section::sun;
            frame.view.wind = &wind;
            frame.view.sun = &sun;
            submit(api, frame.frame, vk_frame::Status::Rejected, "sun_inactive", "sun section with the sun off", 1u);
        }
        {
            scene::Frame frame(level, options(36));
            submit(api, frame.frame, vk_frame::Status::Submitted, "", "after rejected sun frames");
            samePlanes("after rejected sun frames", baseline, out / "world" / "f36");
        }
    }

    // The winding frames before any local light and again straight after the
    // 80-volume cases: nothing of those may carry over. By Claude Sonnet 5.6.
    const auto windingSet = [&](int32_t first, const std::string& when) {
        for (uint32_t bit = 0; bit < 5; ++bit)
        {
            const int32_t play = first + int32_t(bit);
            scene::Options o = options(play);
            o.backFaces = 1u << bit;
            const scene::Frame frame(level, o);
            check("packet winding " + when + frame.error, frame.packet != nullptr);
            if (frame.packet)
                submit(api, frame.frame, vk_frame::Status::Submitted, "", "winding frame " + when);
        }
    };
    const auto windingDir = [&](int32_t play) { return out / "world" / ("f" + std::to_string(play)); };
    windingSet(180, "before local lights");

    // Local. Shadowed lights 6 in front of quad 0; the caster is a model quad
    // halfway, so its shadow is twice its size.
    {
        enum class Caster { Nothing, Outside, Front };
        struct Lamp
        {
            uint32_t lights = 1, volumes = 1;
            Caster caster = Caster::Outside;
            bool spot = false, halfCookie = false, sun = false, wind = true;
            // Volume i takes cookie i % cookies; halfSecond blackens the left
            // half of cookie 1 as halfCookie does of cookie 0.
            uint32_t cookies = 1;
            bool halfSecond = false;
            float casterShift = 0.f; // planted: the model's wvp moved along x
            // Frame::images entries nothing refers to, after the cookies or,
            // with extrasFirst, before them; twin adds cookie 0's bytes as a
            // 16 x 16 image.
            uint32_t extras = 0;
            bool extrasFirst = false, twin = false;
            bool glow = false; // an Emissive section whose one draw is off screen
            const float* colour = nullptr; // every light's colour
            // With cookie2At >= 0 only that volume takes cookie 1, chosen
            // through the packer's mask; mask64 plants a 64-bit read of it.
            int cookie2At = -1;
            bool mask64 = false;
        };
        const auto lamp = [&](int32_t play, const Lamp& set, const std::string& what,
                              vk_frame::Status status = vk_frame::Status::Submitted, const char* token = "",
                              uint32_t section = vk_frame::unused) {
            scene::Options o = options(play);
            o.shadowed = set.lights;
            o.spot = set.spot;
            o.lightColor = set.colour;
            scene::Frame frame(level, o);
            const std::filesystem::path dir = out / "world" / ("f" + std::to_string(play));
            if (!frame.packet)
            {
                check(what + ": packet " + frame.error, false);
                return dir;
            }
            // Row vectors, looking along +z, 90 degrees, near 0.1, far 20.
            constexpr float a = 20.f / 19.9f;
            const float* at = scene::shadowedAt;
            const float clip[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, a, 1, -at[0], -at[1], -0.1f * a - a * at[2], -at[2]};
            const auto adjusted = [&](bool shadow, float (&result)[16]) {
                float t[16];
                level_local::detail::texelAdjust(1024, shadow, t, 3072);
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 4; ++j)
                    {
                        result[i * 4 + j] = 0;
                        for (int k = 0; k < 4; ++k)
                            result[i * 4 + j] += clip[i * 4 + k] * t[k * 4 + j];
                    }
            };

            struct ModelVertex { float position[3], uv[2]; uint16_t joints[4]; float weights[4]; };
            const float shift = set.caster == Caster::Front ? 0.f : 40.f;
            const float x = at[0] - 1 + shift, y = at[1] - 1;
            const ModelVertex vertices[4] = {{{x, y, 7}}, {{x, y + 2, 7}}, {{x + 2, y + 2, 7}}, {{x + 2, y, 7}}};
            const uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
            const vk_frame::Mesh mesh{1, vertices, indices, static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel),
                44, 4, 6, 0, 0};
            vk_frame::ModelDraw model{};
            for (int i = 0; i < 4; ++i)
                model.objectWorld[i * 5] = model.world[i * 5] = 1.f;
            std::memcpy(model.wvp, clip, sizeof(clip));
            model.wvp[12] += set.casterShift;
            model.model = 7;
            model.indexCount = 6, model.vertexCount = 4;
            model.image = vk_frame::unused;
            const vk_frame::PassItem item{0, static_cast<uint32_t>(vk_frame::ItemKind::Model), 0};

            std::vector<vk_game::DeferredModelImage> images;
            // Spot cookies, in Frame::images after the model images.
            std::vector<uint8_t> texels[3];
            vk_game::DeferredPacket packet = *frame.packet;
            images.assign(packet.modelImages, packet.modelImages + packet.modelImageCount);
            std::vector<uint8_t> extraTexels[2];
            const auto addExtras = [&] {
                static const char* const extraNames[2] = {"extra0", "extra1"};
                for (uint32_t e = 0; e < set.extras; ++e)
                {
                    extraTexels[e].assign(64, static_cast<uint8_t>(10 + e));
                    images.push_back({extraNames[e], 6, 4, 4, 1, static_cast<uint32_t>(level_texture::Format::RGBA8),
                        level_model_surface::hashBytes(extraTexels[e].data(), 64), extraTexels[e].data(), 64});
                }
            };
            if (set.extrasFirst)
                addExtras();
            const uint32_t firstCookie = static_cast<uint32_t>(images.size());
            static const char* const names[3] = {"cookie0", "cookie1", "cookie2"};
            for (uint32_t c = 0; c < set.cookies; ++c)
            {
                // 64 texels wide: the filtered edge between the halves is a few
                // pixels, clear of the columns compared. With 4 texels it
                // spanned a quarter of the light's projection.
                texels[c].assign(1024, 255);
                const bool half = (c == 0 && set.halfCookie) || (c == 1 && set.halfSecond);
                for (uint32_t i = 0; half && i < 256; ++i)
                    if (i % 64 < 32)
                        texels[c][i * 4] = texels[c][i * 4 + 1] = texels[c][i * 4 + 2] = 0;
                images.push_back({names[c], 7, 64, 4, 1, static_cast<uint32_t>(level_texture::Format::RGBA8),
                    level_model_surface::hashBytes(texels[c].data(), texels[c].size()), texels[c].data(), 1024});
            }
            if (!set.extrasFirst)
                addExtras();
            if (set.twin)
                images.push_back({"twin", 4, 16, 16, 1, static_cast<uint32_t>(level_texture::Format::RGBA8),
                    level_model_surface::hashBytes(texels[0].data(), texels[0].size()), texels[0].data(), 1024});
            packet.modelImages = images.data();
            packet.modelImageCount = static_cast<uint32_t>(images.size());
            frame.view.deferred = &packet;
            frame.frame.images = images.data();
            frame.frame.imageCount = packet.modelImageCount;
            frame.frame.meshes = &mesh;
            frame.frame.meshCount = 1;

            std::vector<vk_frame::LocalVolume> volumes(set.volumes);
            for (uint32_t i = 0; i < set.volumes; ++i)
            {
                vk_frame::LocalVolume& v = volumes[i];
                std::memcpy(v.graph.transform, clip, sizeof(clip));
                if (set.caster != Caster::Nothing)
                {
                    v.graph.order = {&item, 1, 0};
                    v.graph.models = &model;
                    v.graph.modelCount = 1;
                }
                adjusted(true, v.shadow);
                adjusted(false, v.lmap);
                v.light = i;
                v.edge = 1024;
                uint32_t slot = i % set.cookies;
                if (set.cookie2At >= 0)
                {
                    level_local::CookieMask mask;
                    mask.set(static_cast<size_t>(set.cookie2At));
                    if (set.mask64)
                        mask = level_local::CookieMask(level_local::maskLow(mask));
                    slot = level_local::secondCookie(mask, i) ? 1u : 0u;
                }
                v.cookie = set.spot ? firstCookie + slot : vk_frame::unused;
            }
            const vk_frame::LocalShadows local{volumes.data(), set.volumes, 3072, 1536, 1024};
            vk_frame::Wind wind{};
            wind.image = 1;
            wind.setup[1] = 1.f, wind.setup[2] = 4.f;
            vk_frame::SunShadows sun{};
            for (uint32_t c = 0; c < 3; ++c)
            {
                sun.cascades[c].transform[15] = 1.f;
                sun.volume[c][0] = sun.volume[c][5] = 1 / 50.f;
                sun.volume[c][14] = 0.8f, sun.volume[c][15] = 1.f;
                float* s = sun.shadow[c];
                s[0] = 0.025f, s[5] = -0.025f, s[10] = 0.05f, s[12] = s[13] = 0.5f, s[15] = 1.f;
            }
            sun.nearEdge = 1536, sun.farEdge = 1024;
            frame.view.sections = vk_frame::Section::local;
            frame.view.local = &local;
            if (set.wind)
                frame.view.sections |= vk_frame::Section::wind, frame.view.wind = &wind;
            if (set.sun)
                frame.view.sections |= vk_frame::Section::sun, frame.view.sun = &sun;
            vk_frame::EmissiveDraw hidden{};
            offScreen(hidden, 0, 6);
            const vk_frame::Emissive glow{&hidden, 1, 1.f};
            if (set.glow)
                frame.view.sections |= vk_frame::Section::emissive, frame.view.emissive = &glow;
            submit(api, frame.frame, status, token, what, section);
            return dir;
        };
        // Accum red inside a pixel box of quad 0: darker and brighter counts.
        struct Change { uint32_t tested = 0, darker = 0, brighter = 0; };
        const auto change = [&](const fs::path& a, const fs::path& b, uint32_t x0, uint32_t x1) {
            const auto before = read(a / "main.accum.raw"), after = read(b / "main.accum.raw");
            Change got;
            if (before.size() != size_t(scene::width) * scene::height * 8 || after.size() != before.size())
                return got;
            for (uint32_t y = 64; y < 116; ++y)
                for (uint32_t x = x0; x < x1; ++x)
                {
                    uint16_t p, q;
                    std::memcpy(&p, &before[(size_t(y) * scene::width + x) * 8], 2);
                    std::memcpy(&q, &after[(size_t(y) * scene::width + x) * 8], 2);
                    ++got.tested;
                    got.darker += q < p;
                    got.brighter += q > p;
                }
            return got;
        };
        const auto all = [](const Change& c, uint32_t Change::*kind) { return c.tested && c.*kind == c.tested; };
        const auto same = [](const Change& c) { return c.tested && !c.darker && !c.brighter; };

        // Light colours. Point only, through LightStage (the off-screen
        // emissive) and through the deferred pass (no sun, local or emissive);
        // then with a shadowed omni and a spot.
        {
            static const float colours[3][3] = {{1.f, 1.f, 1.f}, {1.f, 1.1f, 1.2f}, {0.5f, 0.6f, 0.7f}};
            const PointTolerance tolerance = pointTolerance();
            check("point colour tolerance read", tolerance.absolute > 0 && tolerance.relative > 0 && tolerance.minControl > 0);
            const char* const kinds[4] = {"point", "point, deferred pass", "omni and point", "spot and point"};
            fs::path frames[4][3];
            for (uint32_t c = 0; c < 3; ++c)
                for (uint32_t k = 0; k < 4; ++k)
                {
                    Lamp set{k < 2 ? 0u : 1u, k < 2 ? 0u : 1u};
                    set.spot = k == 3;
                    set.glow = k == 0;
                    set.colour = colours[c];
                    frames[k][c] = lamp(401 + static_cast<int32_t>(c * 4 + k), set,
                        std::string("colour ") + std::to_string(c) + " " + kinds[k]);
                }
            for (uint32_t c = 1; c < 3; ++c)
                for (uint32_t k = 0; k < 4; ++k)
                {
                    const fs::path& pointWhite = frames[k == 1 ? 1 : 0][0];
                    const auto count = [&](Factor factor) {
                        return colourCheck(pointWhite, k < 2 ? pointWhite : frames[k][0], frames[k][c], colours[c],
                            factor, tolerance);
                    };
                    const RawCount r4 = count(Factor::R4), linear = count(Factor::AllLinear), raw = count(Factor::AllRaw);
                    const std::string what = std::string(kinds[k]) + (c == 1 ? ", colour above 1" : ", colour below 1");
                    std::printf("  %s: pixels=%u wrong=%u, planted pointRaw 0 wrong=%u, planted all raw wrong=%u\n",
                        what.c_str(), r4.pixels, r4.wrong, linear.wrong, raw.wrong);
                    check(what + ": colour as R4", r4.pixels > 1000 && r4.wrong == 0);
                    check(what + ": planted pointRaw 0 detected", linear.wrong >= tolerance.minControl);
                    // A point light alone is raw in R4, so this plant only shows with another light.
                    if (k >= 2)
                        check(what + ": planted all raw detected", raw.wrong >= tolerance.minControl);
                }
        }
        samePlanes("zero local volumes", baseline,
            lamp(40, {0, 0}, "local section without shadowed lights"));
        const fs::path lit = lamp(41, {}, "local, caster outside");
        const fs::path front = lamp(42, {1, 1, Caster::Front}, "local, caster in front");
        samePlanes("local repeats", front, lamp(43, {1, 1, Caster::Front}, "local, caster in front again"));
        check("shadowed light lights quad 0", all(change(baseline, lit, 60, 112), &Change::brighter));
        check("local caster shadows its box", all(change(lit, front, 60, 112), &Change::darker));
        check("local caster leaves the rest of the quad", same(change(lit, front, 34, 46)));
        // A light whose volume holds no caster gets nothing, as in R4: it needs
        // mapNormalCount or mapMatrixCount above 0 (r2_R_lights.cpp:49) and is
        // otherwise erased from the light task (r2_R_lights.cpp:91-101).
        const fs::path empty = lamp(44, {1, 1, Caster::Nothing}, "local volume without casters");
        check("a volume without casters is not lit unshadowed", all(change(lit, empty, 60, 112), &Change::darker));
        const fs::path most = lamp(45, {64, 64}, "64 local volumes");
        check("64 volumes add up", all(change(lit, most, 60, 112), &Change::brighter));
        const fs::path white = lamp(46, {1, 1, Caster::Outside, true}, "spot with a white cookie");
        const fs::path half = lamp(47, {1, 1, Caster::Outside, true, true}, "spot with a half cookie");
        check("cookie darkens its black half", all(change(white, half, 60, 76), &Change::darker));
        check("cookie keeps its white half", same(change(white, half, 96, 112)));
        const fs::path both = lamp(48, {1, 1, Caster::Outside, false, false, true}, "sun and local");
        const fs::path bothFront = lamp(49, {1, 1, Caster::Front, false, false, true}, "sun and local, caster");
        check("sun adds to the local light", all(change(lit, both, 60, 112), &Change::brighter));
        check("local caster shadows under the sun", all(change(both, bothFront, 60, 112), &Change::darker));
        sameWithinHalfStep("empty emissive, shadowed local", front,
            lamp(140, {1, 1, Caster::Front, false, false, false, true, 1, false, 0.f, 0, false, false, true},
                "local with an emissive section that covers no pixel"));
        sameWithinHalfStep("empty emissive, sun and shadowed local", bothFront,
            lamp(141, {1, 1, Caster::Front, false, false, true, true, 1, false, 0.f, 0, false, false, true},
                "sun and local with an emissive section that covers no pixel"));

        // The planted shift moves the shadow off the box and onto the strip.
        const fs::path moved = lamp(51, {1, 1, Caster::Front, false, false, false, true, 1, false, -1.5f},
            "local, caster transform wrong");
        check("wrong local transform detected", same(change(lit, moved, 80, 112)) &&
            all(change(lit, moved, 34, 46), &Change::darker));
        // Two equal spots, so a cookie bound to the wrong slot changes nothing
        // between them: only the half cookie's presence darkens.
        const auto pair = [&](int32_t play, bool first, bool second, const std::string& what) {
            return lamp(play, {2, 2, Caster::Outside, true, first, false, true, 2, second}, what);
        };
        const fs::path whites = pair(52, false, false, "two white cookies");
        const fs::path secondHalf = pair(53, false, true, "second cookie half");
        const fs::path firstHalf = pair(54, true, false, "first cookie half");
        check("second cookie is sampled", all(change(whites, secondHalf, 60, 76), &Change::darker) &&
            same(change(whites, secondHalf, 96, 112)));
        check("first cookie is sampled", all(change(whites, firstHalf, 60, 76), &Change::darker));
        samePlanes("each cookie has its own slot", firstHalf, secondHalf);
        lamp(-1, {3, 3, Caster::Outside, true, false, false, true, 3}, "three spot cookies",
            vk_frame::Status::Rejected, "local_cookie_limit");

        // Light images are shared between the two slots' sets. Frames
        // alternate slots; an unchanged set logs nothing (noRow).
        constexpr int noRow = -1, any = -2;
        const auto images = [&](int32_t play, uint32_t extras, bool first, bool twin, int uploads,
                                const std::string& what) {
            const size_t mark = lines.size();
            const fs::path dir = lamp(play, {1, 1, Caster::Outside, true, false, false, true, 1, false, 0.f,
                extras, first, twin}, what);
            const size_t at = lines.find("R5VK light images", mark);
            const size_t field = at == std::string::npos ? at : lines.find("uploaded=", at);
            const int got = field == std::string::npos ? -1 : std::atoi(lines.c_str() + field + 9);
            check(what + (uploads == any || got == uploads ? "" : " (uploaded " + std::to_string(got) + ")"),
                uploads == any || got == uploads);
            return dir;
        };
        samePlanes("shared images draw the white cookie", white, images(90, 1, false, false, any, "one extra image"));
        images(-1, 1, false, false, 0, "the other slot uploads nothing");
        images(-1, 2, false, false, 1, "one added image uploads one");
        images(-1, 2, false, false, 0, "the other slot uploads nothing for it");
        samePlanes("reordered images draw the same", white, images(91, 2, true, false, 0, "reordered images"));
        images(-1, 1, false, false, 0, "a removed image");
        images(-1, 1, false, false, 0, "the slot that held it is reused");
        images(-1, 2, false, false, 0, "an image that left both sets comes back without an upload");
        images(-1, 1, false, false, noRow, "and leaves again, to the set its slot holds");
        samePlanes("a twin draws the same", white,
            images(92, 1, false, true, 1, "equal bytes with another size are uploaded"));

        // A level's end empties the pool, and an upload without its read-back
        // (read once, at device creation) draws the same.
        for (const bool verify : {false, true})
        {
            const size_t mark = lines.size();
            check("unload for upload check", api.unloadWorld(101));
            check("the pool reports at unload", lines.find("R5VK light image pool peak_mb=", mark) != std::string::npos);
            check("destroy for upload check", api.destroy());
            SetEnvironmentVariableA("OGSR_VK_NO_UPLOAD_VERIFY", verify ? nullptr : "1");
            // A new World wants an empty capture directory, and the checks below read every capture from
            // out/world: the earlier ones step aside while the level is created.
            const fs::path root = out / "world", kept = out / "world_kept";
            fs::rename(root, kept);
            check("capture directory for upload check", captureRoot(root));
            check("createDeferred for upload check", api.createDeferred(module.window, log, true));
            check("the upload check state is logged", lines.find(verify ? "R5VK light image upload verify=on"
                : "R5VK light image upload verify=off", mark) != std::string::npos);
            check("uploadLevel after upload check", uploadLevel(api, level, 101));
            std::vector<fs::path> earlier;
            for (const auto& entry : fs::directory_iterator(kept))
                earlier.push_back(entry.path());
            for (const fs::path& from : earlier)
                fs::rename(from, root / from.filename());
            fs::remove(kept);
            const size_t uploads = lines.size();
            const fs::path again = images(verify ? 94 : 93, 1, false, false, any,
                verify ? "verified upload after a level end" : "unverified upload after a level end");
            const size_t at = lines.find("uploaded=", uploads);
            check("a new level uploads again", at != std::string::npos && std::atoi(lines.c_str() + at + 9) > 0);
            samePlanes(verify ? "verified upload draws the same" : "unverified upload draws the same", white, again);
        }

        {
            scene::Options o = options(-1);
            o.shadowed = 1;
            const scene::Frame frame(level, o);
            submit(api, frame.frame, vk_frame::Status::Rejected, "local_shadow_missing",
                "shadowed light without the Local section");
        }
        // vk_frame::validate reports a section by its index, not its bit.
        constexpr uint32_t localIndex = 2;
        lamp(-1, {1, 0}, "shadowed light without its volume", vk_frame::Status::Rejected, "local_volume_count",
            localIndex);
        lamp(-1, {81, 81}, "81 local volumes", vk_frame::Status::Rejected, "local_count_limit",
            localIndex);
        // M2: 80 volumes, and the second cookie on a volume beyond bit 63.
        const fs::path eighty = lamp(170, {80, 80}, "80 local volumes");
        check("80 volumes add up", all(change(most, eighty, 60, 112), &Change::brighter));
        const auto beyond = [&](int32_t play, bool half, bool mask64, const std::string& what) {
            Lamp set{72, 72, Caster::Outside, true, false, false, true, 2, half};
            set.cookie2At = 70, set.mask64 = mask64;
            return lamp(play, set, what);
        };
        const fs::path farWhite = beyond(171, false, false, "volume 70, white second cookie");
        const fs::path farHalf = beyond(172, true, false, "volume 70, half second cookie");
        check("cookie on volume 70 is sampled", all(change(farWhite, farHalf, 60, 76), &Change::darker) &&
            same(change(farWhite, farHalf, 96, 112)));
        const fs::path farLost = beyond(173, true, true, "volume 70, mask read as 64 bits");
        check("planted 64-bit cookie mask detected", same(change(farWhite, farLost, 60, 76)));
        windingSet(185, "after 80 volumes");
        for (uint32_t bit = 0; bit < 5; ++bit)
            samePlanes(std::string("winding after 80 volumes equals before: ") + spots[bit].name,
                windingDir(180 + int32_t(bit)), windingDir(185 + int32_t(bit)));
        lamp(-1, {1, 1, Caster::Outside, false, false, false, false}, "local without wind",
            vk_frame::Status::Rejected, "local_needs_wind", 2u);
        {
            scene::Frame frame(level, options(50));
            submit(api, frame.frame, vk_frame::Status::Submitted, "", "after local, section inactive");
            samePlanes("inactive local after active", baseline, out / "world" / "f50");
        }
    }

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
        const fs::path wet = draw(29, o, "mode 11 wet");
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

    // The Meadow section: the distant-grass fixture's LOD quads and grass in
    // front of the module scene (R4 lods r4_R_render.cpp:608, Details :610).
    {
        sections::Meadow meadow;
        enum class Wrong { Nothing, Object, Wind };
        const auto grassed = [&](int32_t play, Wrong wrong, const std::string& token, const std::string& what) {
            scene::Frame frame(level, options(play));
            meadow.apply(frame);
            if (wrong == Wrong::Wind)
                frame.view.sections = vk_frame::Section::meadow, frame.view.wind = nullptr;
            auto& batch = meadow.fixture.batches[0];
            const uint32_t object = batch.object;
            if (wrong == Wrong::Object)
                batch.object = level_meadow::kMaxObjects;
            // vk_frame::validate reports a section by its index, not its bit; a
            // missing section is found before any section is read.
            submit(api, frame.frame,
                token.empty() ? vk_frame::Status::Submitted : vk_frame::Status::Rejected, token, what,
                wrong == Wrong::Object || wrong == Wrong::Wind ? 4u : vk_frame::unused);
            batch.object = object;
            return out / "world" / ("f" + std::to_string(play));
        };
        const fs::path on = grassed(120, Wrong::Nothing, "", "meadow section");
        const fs::path again = grassed(121, Wrong::Nothing, "", "meadow section again");
        samePlanes("meadow repeats", on, again);
        const auto before = read(baseline / "main.id.raw"), after = read(on / "main.id.raw");
        size_t grass = 0, lod = 0, other = 0;
        for (size_t at = 0; at + 4 <= after.size() && after.size() == before.size(); at += 4)
        {
            uint32_t was = 0, is = 0;
            std::memcpy(&was, &before[at], 4);
            std::memcpy(&is, &after[at], 4);
            if ((is & 0xf0000000u) == 0x40000000u)
                ++grass;
            else if ((is & 0xf0000000u) == 0x50000000u)
                ++lod;
            else
                other += is != was;
        }
        std::printf("  meadow: grass=%zu lod=%zu other changed=%zu\n", grass, lod, other);
        check("meadow draws grass and LODs and nothing else", grass > 1000 && lod > 1000 && !other);
        grassed(-1, Wrong::Object, "meadow_object", "meadow with a wrong object");
        grassed(-1, Wrong::Wind, "meadow_needs_wind", "meadow without wind");
        {
            scene::Frame frame(level, options(122));
            submit(api, frame.frame, vk_frame::Status::Submitted, "", "after meadow, section inactive");
            samePlanes("inactive meadow after active", baseline, out / "world" / "f122");
        }
    }

    // The Equipment section: the equipment fixture's quads in the HUD depth
    // range, through the module's hands projection.
    {
        sections::Equipment items;
        const auto equipped = [&](int32_t play, const std::string& token, const std::string& what) {
            scene::Frame frame(level, options(play));
            items.apply(frame);
            auto& equipment = items.fixture.equipment;
            const uint32_t reserved = equipment.reserved;
            if (!token.empty())
                equipment.reserved = 1;
            submit(api, frame.frame, token.empty() ? vk_frame::Status::Submitted : vk_frame::Status::Rejected, token,
                what, token.empty() ? vk_frame::unused : 5u);
            equipment.reserved = reserved;
            return out / "world" / ("f" + std::to_string(play));
        };
        const fs::path on = equipped(123, "", "equipment section");
        samePlanes("equipment repeats", on, equipped(124, "", "equipment section again"));
        const auto before = read(baseline / "main.id.raw"), after = read(on / "main.id.raw");
        size_t drawnItems = 0, other = 0;
        for (size_t at = 0; at + 4 <= after.size() && after.size() == before.size(); at += 4)
        {
            uint32_t was = 0, is = 0;
            std::memcpy(&was, &before[at], 4);
            std::memcpy(&is, &after[at], 4);
            if (is != was)
                ++((is & 0xf0000000u) == 0xf0000000u ? drawnItems : other);
        }
        std::printf("  equipment: drawn=%zu other changed=%zu\n", drawnItems, other);
        check("equipment draws its items and nothing else", drawnItems > 1000 && !other);
        equipped(-1, "equipment_reserved", "equipment with a wrong reserved field");
        {
            scene::Frame frame(level, options(125));
            submit(api, frame.frame, vk_frame::Status::Submitted, "", "after equipment, section inactive");
            samePlanes("inactive equipment after active", baseline, out / "world" / "f125");
        }
    }

    // The Wallmarks section: one mark on the first static quad's geometry. It
    // changes that quad's albedo only, so it runs after the geometry and before
    // the lighting.
    {
        const auto marked = [&](int32_t play, const std::string& token, const std::string& what) {
            scene::Frame frame(level, options(play));
            sections::Wallmark mark;
            mark.apply(frame);
            mark.draw.mode = token.empty() ? 1u : 0u; // 1 alpha; 0 is unset
            submit(api, frame.frame, token.empty() ? vk_frame::Status::Submitted : vk_frame::Status::Rejected, token,
                what, token.empty() ? vk_frame::unused : 3u);
            return out / "world" / ("f" + std::to_string(play));
        };
        const fs::path on = marked(126, "", "wallmarks section");
        samePlanes("wallmarks repeat", on, marked(127, "", "wallmarks section again"));
        for (const char* name : {"main.id.raw", "main.position.raw"})
            check(std::string("wallmarks leave ") + name, read(baseline / name) == read(on / name));
        const auto before = read(baseline / "main.albedo.raw"), after = read(on / "main.albedo.raw");
        const auto ids = read(baseline / "main.id.raw");
        const uint32_t quadId = idAt(baseline, 92, 90); // the middle of the first quad
        size_t marked0 = 0, other = 0;
        for (size_t at = 0; at + 4 <= after.size() && after.size() == before.size() && ids.size() == after.size();
             at += 4)
        {
            if (!std::memcmp(&before[at], &after[at], 4))
                continue;
            uint32_t id = 0;
            std::memcpy(&id, &ids[at], 4);
            ++(id == quadId ? marked0 : other);
        }
        std::printf("  wallmarks: quad0 changed=%zu other changed=%zu\n", marked0, other);
        check("wallmark changes its quad only", quadId != 0 && marked0 > 1000 && !other);
        marked(-1, "wallmark_mode", "wallmarks with a wrong mode");
        {
            scene::Frame frame(level, options(128));
            submit(api, frame.frame, vk_frame::Status::Submitted, "", "after wallmarks, section inactive");
            samePlanes("inactive wallmarks after active", baseline, out / "world" / "f128");
        }
    }

    // The Emissive section: the emissive fixture's quads at z = 5. They replace
    // the sun's accumulation and take the local lights on top, so the sun does
    // not reach them and a changed point light does.
    {
        sections::Glow glow;
        const vk_frame::SunShadows sun = sections::openSun();
        vk_frame::Wind wind{};
        wind.image = 1;
        const auto lamp = [&](int32_t play, bool sunny, scene::Plant plant, const std::string& token,
                              const std::string& what) {
            scene::Options o = options(play);
            o.plant = plant;
            scene::Frame frame(level, o);
            frame.view.sections = 0;
            if (sunny)
            {
                frame.view.sections = vk_frame::Section::wind | vk_frame::Section::sun;
                frame.view.wind = &wind;
                frame.view.sun = &sun;
            }
            glow.apply(frame);
            auto& first = glow.fixture.draws[0];
            const uint32_t mode = first.mode;
            if (!token.empty())
                first.mode = 0xffu;
            submit(api, frame.frame, token.empty() ? vk_frame::Status::Submitted : vk_frame::Status::Rejected, token,
                what, token.empty() ? vk_frame::unused : 6u);
            first.mode = mode;
            return out / "world" / ("f" + std::to_string(play));
        };
        const fs::path on = lamp(129, false, scene::Plant::None, "", "emissive section");
        samePlanes("emissive repeats", on, lamp(130, false, scene::Plant::None, "", "emissive section again"));
        const fs::path sunlit = lamp(131, true, scene::Plant::None, "", "emissive under the sun");
        const fs::path relit = lamp(132, false, scene::Plant::Light, "", "emissive, changed point light");
        for (const char* plane : {"main.id.raw", "main.albedo.raw", "main.position.raw"})
            check(std::string("emissive leaves ") + plane, read(baseline / plane) == read(on / plane));
        const auto before = read(baseline / "main.accum.raw"), after = read(on / "main.accum.raw"),
                   under = read(sunlit / "main.accum.raw"), moved = read(relit / "main.accum.raw");
        size_t glowing = 0, sunReached = 0, lightReached = 0;
        for (size_t at = 0; at + 8 <= after.size() && after.size() == before.size() && under.size() == after.size() &&
             moved.size() == after.size(); at += 8)
        {
            if (!std::memcmp(&before[at], &after[at], 8))
                continue;
            ++glowing;
            sunReached += std::memcmp(&after[at], &under[at], 8) != 0;
            lightReached += std::memcmp(&after[at], &moved[at], 8) != 0;
        }
        std::printf("  emissive: pixels=%zu sun reaches=%zu changed light reaches=%zu\n", glowing, sunReached,
            lightReached);
        check("emissive writes the accumulation", glowing > 1000);
        check("emissive replaces the sun", glowing && !sunReached);
        check("local lights are added over emissive", lightReached > 0);
        // Planted wrong orders, under the sun: each must change emissive pixels.
        for (const auto& [fault, play] : {std::pair{"emissive_after_locals", 142},
                 std::pair{"emissive_before_sun", 143}, std::pair{"emissive_added", 144}})
        {
            if (!module.planted)
                break;
            SetEnvironmentVariableA("OGSR_VK_PLANT", fault);
            const size_t mark = lines.size();
            const fs::path planted = lamp(play, true, scene::Plant::None, "", std::string("planted ") + fault);
            SetEnvironmentVariableA("OGSR_VK_PLANT", nullptr);
            check(std::string("plant armed ") + fault,
                lines.find(std::string("R5VK planted fault ") + fault, mark) != std::string::npos);
            const auto got = read(planted / "main.accum.raw");
            size_t wrong = 0;
            for (size_t at = 0; at + 8 <= after.size() && got.size() == after.size() && under.size() == after.size();
                 at += 8)
                if (std::memcmp(&before[at], &after[at], 8))
                    wrong += std::memcmp(&under[at], &got[at], 8) != 0;
            std::printf("  planted %s: wrong emissive pixels=%zu\n", fault, wrong);
            check(std::string("planted fault detected: ") + fault, wrong > 0);
        }
        // The same frames with an emissive draw that covers no pixel: sun only,
        // and neither sun nor local lights.
        glow.hide();
        sameWithinHalfStep("empty emissive, no light sections", baseline,
            lamp(145, false, scene::Plant::None, "", "emissive section that covers no pixel"));
        {
            scene::Frame frame(level, options(146));
            frame.view.sections = vk_frame::Section::wind | vk_frame::Section::sun;
            frame.view.wind = &wind;
            frame.view.sun = &sun;
            submit(api, frame.frame, vk_frame::Status::Submitted, "", "sun without emissive");
        }
        sameWithinHalfStep("empty emissive, sun", out / "world" / "f146",
            lamp(147, true, scene::Plant::None, "", "sun with an emissive section that covers no pixel"));
        lamp(-1, false, scene::Plant::None, "emissive_mode", "emissive with a wrong mode");
        {
            scene::Frame frame(level, options(133));
            submit(api, frame.frame, vk_frame::Status::Submitted, "", "after emissive, section inactive");
            samePlanes("inactive emissive after active", baseline, out / "world" / "f133");
        }
    }

    // Wallmarks over grass: a mark at 0.3 of the second quad's distance, in
    // front of the meadow, as R4 draws marks after the grass and the HUD.
    {
        sections::Meadow meadow;
        sections::Wallmark mark;
        const auto grassMarked = [&](int32_t play, bool marked, const std::string& what) {
            scene::Frame frame(level, options(play));
            meadow.apply(frame);
            if (marked)
                mark.apply(frame, 1, 0.3f);
            submit(api, frame.frame, vk_frame::Status::Submitted, "", what);
            return out / "world" / ("f" + std::to_string(play));
        };
        const fs::path grass = grassMarked(148, false, "meadow without a mark");
        const fs::path both = grassMarked(149, true, "mark over meadow");
        const auto ids = read(grass / "main.id.raw"), plain = read(grass / "main.albedo.raw"),
                   over = read(both / "main.albedo.raw");
        const auto onGrass = [&](size_t at) {
            uint32_t id = 0;
            std::memcpy(&id, &ids[at], 4);
            return (id & 0xe0000000u) == 0x40000000u; // grass or LOD
        };
        const bool sized = ids.size() == plain.size() && over.size() == plain.size();
        size_t covered = 0;
        for (size_t at = 0; sized && at + 4 <= over.size(); at += 4)
            covered += onGrass(at) && std::memcmp(&plain[at], &over[at], 4);
        std::printf("  mark over meadow: grass pixels changed=%zu\n", covered);
        check("a mark in front of the grass draws over it", covered > 100);
        if (module.planted)
        {
            SetEnvironmentVariableA("OGSR_VK_PLANT", "wallmarks_before_grass");
            const size_t armed = lines.size();
            const fs::path early = grassMarked(150, true, "planted wallmarks_before_grass");
            SetEnvironmentVariableA("OGSR_VK_PLANT", nullptr);
            check("plant armed wallmarks_before_grass",
                lines.find("R5VK planted fault wallmarks_before_grass", armed) != std::string::npos);
            const auto got = read(early / "main.albedo.raw");
            size_t lost = 0;
            for (size_t at = 0; sized && got.size() == over.size() && at + 4 <= over.size(); at += 4)
                lost += onGrass(at) && std::memcmp(&over[at], &got[at], 4);
            std::printf("  planted wallmarks_before_grass: grass pixels wrong=%zu\n", lost);
            check("planted fault detected: wallmarks_before_grass", lost > 0);
        }
        else
            std::printf("  planted faults skipped: production module\n");
    }

    // Every section the module does not draw on its own is rejected by name,
    // and the device stays usable: forward and blended need the display section.
    const char* const sections[] = {"wind", "sun", "local", "wallmarks", "meadow", "equipment", "emissive",
        "forward", "blended"};
    constexpr uint32_t drawn = vk_frame::Section::wind | vk_frame::Section::sun | vk_frame::Section::local |
        vk_frame::Section::wallmarks | vk_frame::Section::meadow | vk_frame::Section::equipment |
        vk_frame::Section::emissive;
    for (uint32_t i = 0; i < 9; ++i)
    {
        if (drawn & 1u << i)
            continue;
        scene::Frame frame(level, options(-1));
        frame.view.sections = 1u << i;
        submit(api, frame.frame, vk_frame::Status::Rejected, "draws_without_display_not_drawn",
            std::string("reject section ") + sections[i], i);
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

// Out-of-date injection and a real window resize. recording counts submitFrame
// calls that reach the swapchain.
void swapchainMode(const Module& module, const fs::path& out, const fs::path& baselineDir)
{
    const vk_game::Api& api = *module.api;
    const scene::Level level;
    const auto options = [](int32_t capturePlay) {
        scene::Options o;
        o.worldGeneration = 101;
        o.capturePlay = capturePlay;
        return o;
    };
    lines.clear();
    check("swapchain capture directory", captureRoot(out / "swapchain"));
    check("swapchain output directory",
        SetEnvironmentVariableW(L"OGSR_VK_OUTPUT", fs::absolute(out / "swapchain_output").c_str()) != 0);
    // 2: present on a captured frame, 4: acquire, 6: present on a UI frame,
    // 10: the window changes size between the size check and the acquire.
    SetEnvironmentVariableA("OGSR_VK_INJECT_OUT_OF_DATE", "present:2,acquire:4,present:6,resize_:10");
    check("create with injection", api.createDeferred(module.window, log, true));
    SetEnvironmentVariableA("OGSR_VK_INJECT_OUT_OF_DATE", nullptr);
    check("injection logged", logged("test inject armed present:2,acquire:4,present:6,resize_:10"));
    check("level for injection", uploadLevel(api, level, 101));

    const auto captured = [&](int32_t play, vk_frame::Status status, const char* token, const std::string& what) {
        const scene::Frame frame(level, options(play));
        submit(api, frame.frame, status, token, what);
        samePlanes(what, baselineDir, out / "swapchain" / ("f" + std::to_string(play)));
    };
    captured(0, vk_frame::Status::Submitted, "", "before injection");
    captured(1, vk_frame::Status::Skipped, "present_out_of_date", "dropped present, captured");
    captured(2, vk_frame::Status::Submitted, "", "after dropped present");
    captured(3, vk_frame::Status::Submitted, "", "out-of-date acquire recreates and submits");
    captured(4, vk_frame::Status::Submitted, "", "after out-of-date acquire");
    for (const bool dropped : {true, false})
    {
        scene::Frame frame(level, options(-1));
        const scene::Ui ui(dropped ? 601 : 602, false);
        frame.frame.ui = &ui.frame;
        frame.frame.deviceFrame = ui.frame.deviceFrame;
        const std::string what = dropped ? "dropped present, ui" : "ui after dropped present";
        submit(api, frame.frame, dropped ? vk_frame::Status::Skipped : vk_frame::Status::Submitted,
            dropped ? "present_out_of_date" : "", what);
        const fs::path dir = out / "swapchain_output" / "flat" / ("d" + std::to_string(ui.frame.deviceFrame));
        check(what + ": capture complete", read(dir / "after.raw").size() == size_t(scene::width) * scene::height * 4 &&
            read(dir / "before.raw").size() == size_t(scene::width) * scene::height * 4 && !read(dir / "draws.bin").empty());
    }
    check("ui capture of a dropped frame equals the next",
        read(out / "swapchain_output" / "flat" / "d601" / "after.raw") ==
            read(out / "swapchain_output" / "flat" / "d602" / "after.raw"));

    // A real resize, same aspect ratio.
    const uint32_t width = 800, height = 450;
    const UINT keep = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
    check("resize window", SetWindowPos(module.window, nullptr, 0, 0, width, height, keep) != 0);
    {
        const scene::Frame frame(level, options(-1));
        submit(api, frame.frame, vk_frame::Status::Rejected, "view_extent", "stale extent after resize");
        check("rejected resize has no new world extent", !logged("R5VK world extent=800x450 "));
    }
    {
        scene::Frame frame(level, options(5));
        frame.view.width = width, frame.view.height = height;
        submit(api, frame.frame, vk_frame::Status::Submitted, "", "resized frame");
        check("resized world presented at requested extent", logged("R5VK world extent=800x450 generation=101 serial="));
        check("resized capture extent",
            read(out / "swapchain" / "f5" / "main.depth.raw").size() == size_t(width) * height * 4);
    }
    check("restore window",
        SetWindowPos(module.window, nullptr, 0, 0, scene::width, scene::height, keep) != 0);
    captured(6, vk_frame::Status::Submitted, "", "after resizing back");

    // Recording 10.
    {
        const scene::Frame frame(level, options(-1));
        submit(api, frame.frame, vk_frame::Status::Skipped, "extent_changed", "size changed before acquire");
        check("resize injected", logged("test inject resize recording=10"));
    }
    check("restore after injected resize",
        SetWindowPos(module.window, nullptr, 0, 0, scene::width, scene::height, keep) != 0);
    captured(7, vk_frame::Status::Submitted, "", "after size change before acquire");

    // Minimised with UI, then restored. Neither call takes focus.
    ShowWindow(module.window, SW_SHOWMINNOACTIVE);
    RECT client{};
    check("window minimised", IsIconic(module.window) && GetClientRect(module.window, &client) && !client.right);
    for (int i = 0; i < 2; ++i)
    {
        scene::Frame frame(level, options(-1));
        const scene::Ui ui(603 + i, false);
        frame.frame.ui = &ui.frame;
        frame.frame.deviceFrame = ui.frame.deviceFrame;
        submit(api, frame.frame, vk_frame::Status::Skipped, "not_acquired", "minimised with ui");
    }
    ShowWindow(module.window, SW_SHOWNOACTIVATE);
    ShowWindow(module.window, SW_HIDE);
    check("window restored", !IsIconic(module.window) && GetClientRect(module.window, &client) &&
                                 client.right == LONG(scene::width) && client.bottom == LONG(scene::height));
    captured(8, vk_frame::Status::Submitted, "", "after restore");

    check("swapchain unload", api.unloadWorld(101));
    check("swapchain destroy clean", api.destroy());
    check("swapchain counts", logged("acquireOutOfDate=1 presentOutOfDate=2"));
    check("swapchain: no validation messages", logged("validationErrors=0 validationWarnings=0"));
    check("swapchain: no other warnings", logged("warnings other=0 "));
    SetEnvironmentVariableW(L"OGSR_VK_WORLD_CAPTURE", nullptr);
    SetEnvironmentVariableW(L"OGSR_VK_OUTPUT", nullptr);
}

// Menu frames between world frames on a deferred device. The world frames have
// the display section with a slow exposure adaptation, so the last one depends
// on the history. release module: with and without the menu frames it is
// byte-identical; planted module: a menu path that resets the history differs.
void menuMode(const Module& module, const fs::path& out)
{
    const vk_game::Api& api = *module.api;
    const scene::Level level;
    const UINT keep = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
    const auto world = [&](int32_t play, uint32_t generation, const std::string& what) {
        scene::Options o;
        o.worldGeneration = generation;
        o.capturePlay = play;
        scene::Frame frame(level, o);
        vk_frame::Display display{};
        display.middleGray[0] = 1.f, display.middleGray[2] = 1.f, display.middleGray[3] = 0.25f;
        display.blur[0] = 1.f;
        display.exposure = display.gamma = display.saturation = 1.f;
        display.sunDirection[1] = -1.f;
        display.final.brightness[0] = display.final.brightness[1] = display.final.brightness[2] = 1.f;
        frame.view.display = &display;
        frame.view.sections |= vk_frame::Section::display;
        submit(api, frame.frame, vk_frame::Status::Submitted, "", what);
    };
    const auto menu = [&](uint32_t deviceFrame, uint32_t width, uint32_t height, const std::string& what) {
        const scene::Ui ui(deviceFrame, false);
        vk_game::FlatFrame frame = ui.frame;
        frame.menu = true, frame.sample = false;
        frame.width = width, frame.height = height;
        vk_game::FlatResult result{};
        check(what, api.flatFrame(nullptr, &frame, &result) && result.issued == frame.count);
    };
    // Three world frames; returns the directory of the last.
    const auto sequence = [&](const std::string& name, bool menus) {
        const fs::path root = out / name;
        lines.clear();
        check(name + ": capture directory", captureRoot(root));
        check(name + ": createDeferred", api.createDeferred(module.window, log, true));
        check(name + ": level", uploadLevel(api, level, 101));
        world(1, 101, name + ": world 1");
        world(2, 101, name + ": world 2");
        if (menus)
        {
            menu(701, scene::width, scene::height, name + ": menu");
            menu(702, scene::width, scene::height, name + ": menu again");
            check(name + ": resize", SetWindowPos(module.window, nullptr, 0, 0, 800, 450, keep) != 0);
            menu(703, 800, 450, name + ": menu after resize");
            check(name + ": restore",
                SetWindowPos(module.window, nullptr, 0, 0, scene::width, scene::height, keep) != 0);
            menu(704, scene::width, scene::height, name + ": menu after resizing back");
        }
        world(3, 101, name + ": world 3");
        check(name + ": unload", api.unloadWorld(101));
        check(name + ": destroy clean", api.destroy());
        check(name + ": no validation messages", logged("validationErrors=0 validationWarnings=0"));
        return root / "f3";
    };

    SetEnvironmentVariableW(L"OGSR_VK_OUTPUT", nullptr);
    SetEnvironmentVariableA("OGSR_VK_V5_FAULT", nullptr);
    const fs::path plain = sequence("plain", false);
    const auto exposure = read(plain / "main.exposure.raw");
    check("the history moves the exposure",
        !exposure.empty() && exposure != read(out / "plain" / "f1" / "main.exposure.raw"));
    if (module.planted)
    {
        SetEnvironmentVariableA("OGSR_VK_V5_FAULT", "menu_resets_exposure");
        const fs::path broken = sequence("planted", true);
        SetEnvironmentVariableA("OGSR_VK_V5_FAULT", nullptr);
        check("planted menu_resets_exposure detected", files(broken) != files(plain));
        return;
    }
    const fs::path menus = sequence("menus", true);
    check("world frame after menu frames is byte-identical", !files(plain).empty() && files(plain) == files(menus));

    // No level: at the start, and after leaving one (main menu, then load).
    lines.clear();
    check("no level: capture directory", captureRoot(out / "nolevel"));
    check("no level: createDeferred", api.createDeferred(module.window, log, true));
    menu(801, scene::width, scene::height, "menu with no level");
    check("no level: level", uploadLevel(api, level, 101));
    world(1, 101, "world after the first menu");
    menu(802, scene::width, scene::height, "menu over a loaded level");
    check("no level: unload", api.unloadWorld(101));
    menu(803, scene::width, scene::height, "menu after disconnect");
    // Each uploaded level takes a new World, which demands an empty capture directory.
    check("no level: second capture directory", captureRoot(out / "nolevel2"));
    check("no level: second level", uploadLevel(api, level, 102));
    world(2, 102, "world after loading again");
    check("no level: second unload", api.unloadWorld(102));
    menu(804, scene::width, scene::height, "menu before quit");
    ShowWindow(module.window, SW_SHOWMINNOACTIVE);
    {
        const scene::Ui ui(805, false);
        vk_game::FlatFrame frame = ui.frame;
        frame.menu = true, frame.sample = false;
        vk_game::FlatResult result{};
        check("minimised menu frame is skipped", api.flatFrame(nullptr, &frame, &result) && !result.issued);
    }
    ShowWindow(module.window, SW_SHOWNOACTIVATE);
    ShowWindow(module.window, SW_HIDE);
    menu(806, scene::width, scene::height, "menu after restore");
    check("no level: destroy clean", api.destroy());
    check("no level: no validation messages", logged("validationErrors=0 validationWarnings=0"));
}

// Without -r5_frame_log: no per-frame row, the first presented frame of each level
// generation once, and the same planes as the run with the rows.
void quietMode(const Module& module, const fs::path& out, const fs::path& baseline)
{
    const vk_game::Api& api = *module.api;
    const scene::Level level;
    const auto count = [](const char* text) {
        size_t n = 0;
        for (size_t at = lines.find(text); at != std::string::npos; at = lines.find(text, at + 1))
            ++n;
        return n;
    };
    SetEnvironmentVariableW(L"OGSR_VK_OUTPUT", nullptr);
    lines.clear();
    check("quiet: capture directory", captureRoot(out / "world"));
    check("quiet: createDeferred", api.createDeferred(module.window, log, true));
    for (const uint32_t generation : {101u, 102u})
    {
        const fs::path root = out / (generation == 101 ? "world" : "world2");
        check("quiet: second capture directory", generation == 101 || captureRoot(root));
        check("quiet: level", uploadLevel(api, level, generation));
        for (const int32_t play : {0, 1})
        {
            scene::Options o;
            o.worldGeneration = generation;
            o.generation = generation == 101 ? 101 : 103; // as the "new" mode
            o.capturePlay = play;
            const scene::Frame frame(level, o);
            submit(api, frame.frame, vk_frame::Status::Submitted, "", "quiet frame");
        }
        samePlanes("quiet frame", baseline, root / "f0");
        check("quiet: unload", api.unloadWorld(generation));
    }
    check("quiet: destroy clean", api.destroy());
    check("quiet: frame log off", logged("R5VK frame log off"));
    check("quiet: one first presented line per generation", count("R5VK world first presented ") == 2);
    for (const char* row : {"R5VK world presented ", "R5VK world extent=", "R5VK world recorded ", "R5VK sections recorded ",
             "R5VK deferred lighting recorded ", "R5VK deferred surface prepared ",
             "R5VK deferred surface recorded ", "R5VK deferred models prepared ",
             "R5VK light targets prepared ", "R5VK flat presented ",
             "R5VK drawcounts "})
        check(std::string("quiet: no '") + row + "' row", !logged(row));
    // Weather and model asset rows are written only for new uploads.
    check("quiet: no weather row without an upload", !logged(" uploads=0"));
    check("quiet: no model assets row without an upload", !logged("newImages=0 newGeometries=0"));
    check("quiet: no validation messages", logged("validationErrors=0 validationWarnings=0"));
    SetEnvironmentVariableW(L"OGSR_VK_WORLD_CAPTURE", nullptr);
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
    if (argc > 1 && !std::strcmp(argv[argc - 1], "-bg_window"))
        --argc;
    // -r5_frame_log is for the module, which reads the process command line; it is not a host argument.
    bool frameLog = false;
    if (argc > 1 && !std::strcmp(argv[argc - 1], "-r5_frame_log"))
        frameLog = true, --argc;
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
    else if (mode == "menu" && argc == 4 && !fs::exists(argv[3]))
    {
        Module module;
        if (!module.open(argv[2]))
        {
            std::printf("FAIL module, ABI or window\n");
            return 2;
        }
        fs::create_directories(argv[3]);
        menuMode(module, argv[3]);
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
        swapchainMode(module, argv[3], fs::path(argv[3]) / "world" / "f0");
    }
    else if (mode == "quiet" && argc == 5 && !frameLog && !fs::exists(argv[3]) && fs::is_directory(argv[4]))
    {
        Module module;
        if (!module.open(argv[2]))
        {
            std::printf("FAIL module, ABI or window\n");
            return 2;
        }
        quietMode(module, argv[3], argv[4]);
    }
    else
    {
        std::printf("usage: n7_module_frames old <dll> <new outdir> | compare <dirA> <dirB> | "
                    "new <dll> <new outdir> <olddir> -r5_frame_log | menu <dll> <new outdir> | "
                    "quiet <dll> <new outdir> <newdir>\\world\\f0\n");
        return 2;
    }
    std::printf("RESULT %s failures=%d\n", failures ? "fail" : "pass", failures);
    return failures ? 1 : 0;
}
