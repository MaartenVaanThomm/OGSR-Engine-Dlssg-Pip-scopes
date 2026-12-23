// n7_module_frames: the synthetic level of module_frames_scene.h drawn through
// the module's DLL table. It creates a GPU device and a window that is never
// shown, so run it under the shared test lock.
//   old <renderer_r5_vk.dll> <outdir>      old calls only (createDeferred and
//                                          flatFrame), works with a base DLL
//   compare <dirA> <dirB>                  byte comparison of two old outputs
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
    check("unload", api.unloadWorld(101));
    check("destroy clean", api.destroy());
    check("no validation messages", logged("validationErrors=0 validationWarnings=0"));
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
        write(out / "ui" / (tag + ".after.raw"), after.data(), after.size());
    }
    check("flat destroy clean", api.destroy());
    check("flat: no validation messages", logged("validationErrors=0 validationWarnings=0"));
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
    else
    {
        std::printf("usage: n7_module_frames old <dll> <new outdir> | compare <dirA> <dirB>\n");
        return 2;
    }
    std::printf("RESULT %s failures=%d\n", failures ? "fail" : "pass", failures);
    return failures ? 1 : 0;
}
