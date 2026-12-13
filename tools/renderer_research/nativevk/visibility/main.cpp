// Phase 4.2: standalone Vulkan GPU visibility compute and indirect draws.
//
// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
//
// Per case: upload geometry.bin only (no expected bits), run the D3D11 frustum
// compute (cull.hlsl, via dxc) and ordered bins, compact into two indirect
// command lists per view, then render every leaf box as an integer ID image:
//   direct   CPU oracle ordered vkCmdDrawIndexed calls
//   fixed    N commands in input order, instanceCount 0/1       vkCmdDrawIndexedIndirect
//   counted  visible commands only + GPU count                  vkCmdDrawIndexedIndirectCount
//   full     all N leaves (control)      one  a single leaf (control)
//   zero     counted path with count 0 (control)
// and compare masks, bins, ordered IDs and pixels (see README.md).
#include "../device.h"
#include "logic.h"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

namespace fs = std::filesystem;
using visvk::kSentinel;

namespace {

struct Options {
    std::string dataset, geometry, mask, name = "custom", shaders = VISVK_SHADER_DIR, json, dump;
    std::vector<std::string> cases;
    std::uint32_t size = 512;
    unsigned fault = 0;  // 0 none, else a Fault value
    bool edges = false, timing = false;
    std::string density;
    unsigned split = 0;
};

// Push-constant fault codes understood by CompactMain (cull_vk.hlsl). 0 is no fault.
enum Fault : unsigned { kNoFault = 0, kSwapViews = 1, kUndercount = 2, kReverseSlots = 3, kRotate = 4 };
const char* const kFaultName[] = {"none", "swap-views", "undercount", "reverse-slots", "rotate"};

[[noreturn]] void usage(const char* why) {
    std::fprintf(stderr, "%s\n\n"
        "visibility_vk --dataset <tree> [--cases all|synthetic,swapped,L064,L0192,L0319]\n"
        "visibility_vk --geometry <geometry.bin> [--mask <oracle.mask>] [--name N]\n"
        "visibility_vk --edges     (synthetic identity geometry: zero, one, all visible for N=64 and 128)\n"
        "  common: [--shaders DIR] [--size PIXELS=512] [--json FILE] [--dump DIR]\n"
        "          [--fault none|swap-views|undercount|reverse-slots|rotate]  (a fault must FAIL)\n"
        "exit: 0 all checks passed, 1 a check failed, 2 usage or device error\n", why);
    std::exit(2);
}

Options parse(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto val = [&] { if (i + 1 >= argc) usage(("missing value for " + a).c_str()); return std::string(argv[++i]); };
        if (a == "--subdivide") o.split = 1;
        else if (a == "--density") o.density = val();
        else if (a == "--timing") o.timing = true;
        else if (a == "--edges") o.edges = true;
        else if (a == "--dataset") o.dataset = val();
        else if (a == "--geometry") o.geometry = val();
        else if (a == "--mask") o.mask = val();
        else if (a == "--name") o.name = val();
        else if (a == "--shaders") o.shaders = val();
        else if (a == "--json") o.json = val();
        else if (a == "--dump") o.dump = val();
        else if (a == "--size") o.size = static_cast<std::uint32_t>(std::stoul(val()));
        else if (a == "--fault") {
            auto f = val(); bool found = false;
            for (unsigned k = 0; k < std::size(kFaultName); ++k) if (f == kFaultName[k]) { o.fault = k; found = true; }
            if (!found) usage("unknown fault");
        }
        else if (a == "--cases") {
            std::stringstream s(val()); std::string c;
            while (std::getline(s, c, ',')) o.cases.push_back(c);
        } else usage(("unknown option " + a).c_str());
    }
    if (o.edges ? !(o.dataset.empty() && o.geometry.empty() && o.mask.empty()) : o.dataset.empty() == o.geometry.empty())
        usage("give exactly one of --dataset, --geometry or --edges");
    if (o.size < 64 || o.size > 4096) usage("--size must be 64..4096");
    if (o.cases.empty() || (o.cases.size() == 1 && o.cases[0] == "all")) o.cases = {"synthetic", "swapped", "L064", "L0192", "L0319"};
    if ((o.split || o.timing) && o.density.empty()) usage("timing requires density output");
    if (!o.density.empty() && (o.fault || o.edges || o.cases.size()!=1 || o.cases[0]!="L064" || o.size!=512 || !o.geometry.empty()))
        usage("density requires --dataset tree --cases L064 at 512");
    return o;
}

// Synthetic identity-camera geometry for the empty/one/full edge cases. View and projection
// are identity (w = 1), so a box is visible iff it overlaps x,y in [-1,1], z in [0,1].
// Leaves sit on a non-overlapping grid (8 rows x n/8 columns) of boxes in z 0.25..0.75; a
// hidden leaf is moved to x 3..5, fully beyond the right plane. "one" keeps a single leaf
// visible, in the second 64-leaf group when n > 64, so the group offset is exercised.
visibility::Geometry edgeGeometry(const std::string& kind, unsigned n) {
    visibility::Geometry geo;
    for (int m = 0; m < 4; ++m)
        for (int i = 0; i < 16; ++i) geo.matrices[m][i] = (i % 5 == 0) ? 1.0f : 0.0f;
    const unsigned cols = n / 8, keep = n == 64 ? 37u : 70u;
    for (unsigned i = 0; i < n; ++i) {
        const double cw = 2.0 / cols, ch = 2.0 / 8, cx = -1 + (i % cols + 0.5) * cw, cy = -1 + (i / cols + 0.5) * ch;
        const bool visible = kind == "all" || (kind == "one" && i == keep);
        const double shift = visible ? 0.0 : 4.0;
        visibility::Leaf leaf;
        leaf.id = i + 1;
        const float b[6] = {float(cx - 0.4 * cw + shift), float(cy - 0.4 * ch), 0.25f, float(cx + 0.4 * cw + shift), float(cy + 0.4 * ch), 0.75f};
        std::copy(b, b + 6, leaf.bounds);
        geo.leaves.push_back(leaf);
    }
    return geo;
}

struct Check { std::string name; bool pass; std::string detail; };

std::string slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + p.string());
    std::ostringstream s; s << f.rdbuf();
    return s.str();
}

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += (c == '\n' ? ' ' : c); }
    return o;
}

// ---- Vulkan context ----
struct DebugGuard {
    VkInstance i = nullptr; VkDebugUtilsMessengerEXT m = nullptr; PFN_vkDestroyDebugUtilsMessengerEXT f = nullptr;
    DebugGuard() = default;
    DebugGuard(const DebugGuard&) = delete;
    DebugGuard& operator=(const DebugGuard&) = delete;
    ~DebugGuard() { if (f && m) f(i, m, nullptr); }
};

struct Gpu {
    UniqueInstance instance;
    DebugGuard guard;
    PhysicalDevice phys;
    UniqueDevice device;
    Queue queue;
    uint32_t family = 0;
    std::string adapter;

    UniqueDeviceMemory allocate(MemoryRequirements req, MemoryPropertyFlags flags) const {
        auto mp = phys.getMemoryProperties();
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
            if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & flags) == flags)
                return device->allocateMemoryUnique({req.size, i});
        throw std::runtime_error("memory type unavailable");
    }
    Buffer buffer(DeviceSize size, BufferUsageFlags usage) const {
        Buffer b;
        b.buffer = device->createBufferUnique({{}, std::max<DeviceSize>(size, 16), usage});
        b.memory = allocate(device->getBufferMemoryRequirements(*b.buffer),
                            MemoryPropertyFlagBits::eHostVisible | MemoryPropertyFlagBits::eHostCoherent);
        device->bindBufferMemory(*b.buffer, *b.memory, 0);
        return b;
    }
    void put(const Buffer& b, const void* data, size_t n, size_t at = 0) const {
        void* p = device->mapMemory(*b.memory, 0, VK_WHOLE_SIZE);
        std::memcpy(static_cast<char*>(p) + at, data, n);
        device->unmapMemory(*b.memory);
    }
    void fill(const Buffer& b, size_t bytes, uint32_t word) const {
        void* p = device->mapMemory(*b.memory, 0, VK_WHOLE_SIZE);
        auto* w = static_cast<uint32_t*>(p);
        std::fill(w, w + bytes / 4, word);
        device->unmapMemory(*b.memory);
    }
    template <class T> std::vector<T> get(const Buffer& b, size_t count, size_t byteOffset = 0) const {
        std::vector<T> out(count);
        void* p = device->mapMemory(*b.memory, 0, VK_WHOLE_SIZE);
        std::memcpy(out.data(), static_cast<char*>(p) + byteOffset, count * sizeof(T));
        device->unmapMemory(*b.memory);
        return out;
    }
};

std::unique_ptr<Gpu> openGpu(bool timing, bool fp64) {
    auto g = std::make_unique<Gpu>();
    const char* layers[] = {"VK_LAYER_KHRONOS_validation"};
    const char* extensions[] = {VK_EXT_DEBUG_UTILS_EXTENSION_NAME, VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME};
    ValidationFeatureEnableEXT enables[] = {ValidationFeatureEnableEXT::eSynchronizationValidation};
    ValidationFeaturesEXT vf(1, enables);
    ApplicationInfo app("visibility_vk", 1, "research", 1, VK_API_VERSION_1_3);
    InstanceCreateInfo ici({}, &app, 1, layers, 2, extensions);
    ici.pNext = &vf;
    if (timing) ici = InstanceCreateInfo({}, &app);
    g->instance = createInstanceUnique(ici);
    if (!timing) {
    auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(g->instance->getProcAddr("vkCreateDebugUtilsMessengerEXT"));
    auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(g->instance->getProcAddr("vkDestroyDebugUtilsMessengerEXT"));
    if (!create || !destroy) throw std::runtime_error("debug utils unavailable");
    VkDebugUtilsMessengerCreateInfoEXT di{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    di.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    di.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                     VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    di.pfnUserCallback = report;
    VkDebugUtilsMessengerEXT messenger{};
    if (create(static_cast<VkInstance>(*g->instance), &di, nullptr, &messenger) != VK_SUCCESS) throw std::runtime_error("debug messenger");
    g->guard.i = static_cast<VkInstance>(*g->instance);
    g->guard.m = messenger;
    g->guard.f = destroy;
    }

    for (auto candidate : g->instance->enumeratePhysicalDevices()) {
        auto props = candidate.getProperties();
        auto fs2 = candidate.getFeatures2<PhysicalDeviceFeatures2, PhysicalDeviceVulkan12Features, PhysicalDeviceVulkan13Features>();
        auto families = candidate.getQueueFamilyProperties();
        const bool ok = props.apiVersion >= VK_API_VERSION_1_3 &&
                        fs2.get<PhysicalDeviceFeatures2>().features.multiDrawIndirect &&
                        (!fp64 || fs2.get<PhysicalDeviceFeatures2>().features.shaderFloat64) &&
                        fs2.get<PhysicalDeviceVulkan12Features>().drawIndirectCount &&
                        fs2.get<PhysicalDeviceVulkan13Features>().dynamicRendering &&
                        fs2.get<PhysicalDeviceVulkan13Features>().synchronization2;
        for (uint32_t i = 0; ok && i < families.size(); ++i)
            if ((families[i].queueFlags & QueueFlagBits::eGraphics) && (families[i].queueFlags & QueueFlagBits::eCompute)) {
                g->phys = candidate; g->family = i; break;
            }
        if (g->phys) break;
    }
    if (!g->phys) throw std::runtime_error("no Vulkan 1.3 device with multiDrawIndirect, drawIndirectCount, dynamicRendering, synchronization2");
    g->adapter = g->phys.getProperties().deviceName.data();
    std::printf("adapter: %s; %s\n", g->adapter.c_str(), timing ? "timing without validation" : "validation + synchronization validation enabled");
    float priority = 1;
    DeviceQueueCreateInfo qi({}, g->family, 1, &priority);
    PhysicalDeviceVulkan13Features f13; f13.dynamicRendering = true; f13.synchronization2 = true;
    PhysicalDeviceVulkan12Features f12; f12.drawIndirectCount = true; f12.pNext = &f13;
    PhysicalDeviceFeatures f; f.multiDrawIndirect = true; f.shaderFloat64 = fp64;
    DeviceCreateInfo dc({}, qi);
    dc.pNext = &f12; dc.pEnabledFeatures = &f;
    g->device = g->phys.createDeviceUnique(dc);
    g->queue = g->device->getQueue(g->family, 0);
    return g;
}

// ---- pipelines shared by all cases ----
struct Pipelines {
    UniqueDescriptorSetLayout setLayout;
    UniquePipelineLayout layout;
    UniqueShaderModule cullModule, compactModule, vert, frag;
    UniquePipeline cull, compact, raster;
};

constexpr Format kColor = Format::eR32Uint;
constexpr Format kDepth = Format::eD32Sfloat;
constexpr uint32_t kBindings = 9;  // 0 camera, 1 leaves, 2 masks, 3 bins, 4/5 direct pip/main, 6/7 counted pip/main, 8 counts

Pipelines makePipelines(const Gpu& g, const std::string& dir, bool fp64) {
    auto d = *g.device;
    for (Format f : {kColor, kDepth}) {
        auto fp = g.phys.getFormatProperties(f);
        const auto need = f == kColor ? FormatFeatureFlagBits::eColorAttachment | FormatFeatureFlagBits::eTransferSrc
                                      : FormatFeatureFlagBits::eDepthStencilAttachment;
        if ((fp.optimalTilingFeatures & need) != need) throw std::runtime_error("render target format unsupported");
    }
    Pipelines p;
    std::vector<DescriptorSetLayoutBinding> bindings;
    for (uint32_t b = 0; b < kBindings; ++b)
        bindings.push_back({b, b == 0 ? DescriptorType::eUniformBuffer : DescriptorType::eStorageBuffer, 1,
                            ShaderStageFlagBits::eCompute | ShaderStageFlagBits::eVertex});
    p.setLayout = d.createDescriptorSetLayoutUnique({{}, bindings});
    PushConstantRange push(ShaderStageFlagBits::eCompute | ShaderStageFlagBits::eVertex, 0, 8);
    auto setLayout = *p.setLayout;
    p.layout = d.createPipelineLayoutUnique({{}, 1, &setLayout, 1, &push});
    p.cullModule = shader(d, dir + (fp64 ? "/CSMain64.spv" : "/CSMain.spv"));
    p.compactModule = shader(d, dir + "/CompactMain.spv");
    p.vert = shader(d, dir + "/raster.vert.spv");
    p.frag = shader(d, dir + "/raster.frag.spv");
    auto compute = [&](ShaderModule m, const char* entry) {
        return d.createComputePipelineUnique({}, ComputePipelineCreateInfo({}, PipelineShaderStageCreateInfo({}, ShaderStageFlagBits::eCompute, m, entry), *p.layout)).value;
    };
    p.cull = compute(*p.cullModule, "CSMain");
    p.compact = compute(*p.compactModule, "CompactMain");

    PipelineShaderStageCreateInfo stages[] = {
        {{}, ShaderStageFlagBits::eVertex, *p.vert, "main"}, {{}, ShaderStageFlagBits::eFragment, *p.frag, "main"}};
    PipelineVertexInputStateCreateInfo vi;
    PipelineInputAssemblyStateCreateInfo ia({}, PrimitiveTopology::eTriangleList);
    PipelineViewportStateCreateInfo vp({}, 1, nullptr, 1, nullptr);
    PipelineRasterizationStateCreateInfo rs({}, false, false, PolygonMode::eFill, CullModeFlagBits::eNone, FrontFace::eCounterClockwise, false, 0, 0, 0, 1);
    PipelineMultisampleStateCreateInfo ms({}, SampleCountFlagBits::e1);
    PipelineDepthStencilStateCreateInfo ds({}, true, true, CompareOp::eLess);
    PipelineColorBlendAttachmentState blend;
    blend.colorWriteMask = ColorComponentFlagBits::eR | ColorComponentFlagBits::eG | ColorComponentFlagBits::eB | ColorComponentFlagBits::eA;
    PipelineColorBlendStateCreateInfo cb({}, false, LogicOp::eCopy, 1, &blend);
    DynamicState dyn[] = {DynamicState::eViewport, DynamicState::eScissor};
    PipelineDynamicStateCreateInfo dy({}, 2, dyn);
    Format colorFormat = kColor;
    PipelineRenderingCreateInfo rendering(0, 1, &colorFormat, kDepth);
    GraphicsPipelineCreateInfo gp({}, 2, stages, &vi, &ia, nullptr, &vp, &rs, &ms, &ds, &cb, &dy, *p.layout);
    gp.pNext = &rendering;
    p.raster = d.createGraphicsPipelineUnique({}, gp).value;
    return p;
}

// ---- barriers ----
void memoryBarrier(CommandBuffer c, PipelineStageFlags2 s, AccessFlags2 sa, PipelineStageFlags2 dst, AccessFlags2 da) {
    MemoryBarrier2 mb(s, sa, dst, da);
    DependencyInfo di; di.memoryBarrierCount = 1; di.pMemoryBarriers = &mb;
    c.pipelineBarrier2(di);
}
void imageBarrier(CommandBuffer c, Image img, ImageAspectFlags aspect, ImageLayout from, ImageLayout to,
                  PipelineStageFlags2 s, AccessFlags2 sa, PipelineStageFlags2 dst, AccessFlags2 da) {
    ImageMemoryBarrier2 ib(s, sa, dst, da, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img, ImageSubresourceRange(aspect, 0, 1, 0, 1));
    DependencyInfo di; di.imageMemoryBarrierCount = 1; di.pImageMemoryBarriers = &ib;
    c.pipelineBarrier2(di);
}

struct RenderTarget { Target color, depth; };

RenderTarget makeTarget(const Gpu& g, uint32_t size) {
    auto d = *g.device;
    RenderTarget t;
    auto make = [&](Target& out, Format format, ImageUsageFlags usage, ImageAspectFlags aspect) {
        ImageCreateInfo ci({}, ImageType::e2D, format, {size, size, 1}, 1, 1, SampleCountFlagBits::e1, ImageTiling::eOptimal, usage);
        out.image = d.createImageUnique(ci);
        out.memory = g.allocate(d.getImageMemoryRequirements(*out.image), MemoryPropertyFlagBits::eDeviceLocal);
        d.bindImageMemory(*out.image, *out.memory, 0);
        out.view = d.createImageViewUnique({{}, *out.image, ImageViewType::e2D, format, {}, ImageSubresourceRange(aspect, 0, 1, 0, 1)});
    };
    make(t.color, kColor, ImageUsageFlagBits::eColorAttachment | ImageUsageFlagBits::eTransferSrc, ImageAspectFlagBits::eColor);
    make(t.depth, kDepth, ImageUsageFlagBits::eDepthStencilAttachment, ImageAspectFlagBits::eDepth);
    return t;
}

enum Mode { kDirect, kCounted, kFull, kZero, kOne, kFixed, kModes };
const char* kModeName[] = {"direct", "counted", "full", "zero", "one", "fixed"};

struct CaseResult {
    std::string name;
    std::uint32_t frame = 0, leaves = 0;
    std::string oracle;
    std::vector<Check> checks;
    std::map<std::string, std::size_t> litPixels[2];  // per view: mode -> lit pixels
    std::size_t distinctIds[2] = {0, 0};
    std::uint32_t visible[2] = {0, 0}, oneLeafId[2] = {0, 0};
    double gpuMs = 0;
    bool pass() const { for (auto& c : checks) if (!c.pass) return false; return true; }
};

// expectVisible >= 0 additionally requires exactly that many visible leaves per view (edge cases).
CaseResult runCase(const Gpu& g, const Pipelines& pl, const Options& opt, const std::string& name,
                   visibility::Geometry geo, const fs::path& maskPath, int expectVisible = -1) {
    auto d = *g.device;
    CaseResult r;
    r.name = name;
    if (opt.split > 1) {
        auto source = std::move(geo.leaves);
        geo.leaves.clear();
        // Keep the original bounds union, assigning each slab its own stable ID.
        for (auto leaf : source) {
            unsigned axis = 0;
            for (unsigned a = 1; a < 3; ++a)
                if (leaf.bounds[a+3]-leaf.bounds[a] > leaf.bounds[axis+3]-leaf.bounds[axis]) axis = a;
            const double lo = leaf.bounds[axis], hi = leaf.bounds[axis+3];
            for (unsigned k=0; k<opt.split; ++k) {
                leaf.bounds[axis] = float(lo + (hi-lo)*k/opt.split);
                leaf.bounds[axis+3] = float(lo + (hi-lo)*(k+1)/opt.split);
                leaf.id = uint32_t(geo.leaves.size()+1);
                geo.leaves.push_back(leaf);
            }
        }
    }
    const uint32_t n = static_cast<uint32_t>(geo.leaves.size()), groups = static_cast<uint32_t>(visvk::groupCount(n));
    r.frame = geo.frame; r.leaves = n;
    visvk::MaskFile oracle;
    if (maskPath.empty() || opt.split > 1) { oracle = visvk::cpuMask(geo); r.oracle = "cpu-double (computed here)"; }
    else { oracle = visvk::parseMask(slurp(maskPath)); r.oracle = maskPath.generic_string(); }
    if (oracle.count != n) throw std::runtime_error("oracle leaf count differs from geometry");
    auto add = [&](const std::string& what, bool ok, const std::string& detail = "") { r.checks.push_back({what, ok, detail}); };
    const unsigned errorsBefore = errors.load();
    const uint32_t S = opt.size;
    const size_t pxBytes = size_t(S) * S * 4;

    // Buffers. Only the camera block and the leaf rows come from geometry.bin.
    constexpr auto kStorage = BufferUsageFlagBits::eStorageBuffer | BufferUsageFlagBits::eIndirectBuffer;
    struct { float m[4][16]; uint32_t count, pad[3]; } camera{};
    std::memcpy(camera.m, geo.matrices, sizeof camera.m);
    camera.count = n;
    auto bCamera = g.buffer(sizeof camera, BufferUsageFlagBits::eUniformBuffer);
    g.put(bCamera, &camera, sizeof camera);
    static_assert(sizeof(visibility::Leaf) == 28);
    auto bLeaves = g.buffer(n * 28ull, BufferUsageFlagBits::eStorageBuffer);
    g.put(bLeaves, geo.leaves.data(), n * 28ull);
    auto bMasks = g.buffer(n * 12ull, kStorage), bBins = g.buffer(groups * 130ull * 4, kStorage);
    Buffer bDirect[2] = {g.buffer(n * 20ull, kStorage), g.buffer(n * 20ull, kStorage)};
    Buffer bCounted[2] = {g.buffer(n * 20ull, kStorage), g.buffer(n * 20ull, kStorage)};
    auto bCounts = g.buffer(8, kStorage);
    g.fill(bMasks, n * 12ull, kSentinel); g.fill(bBins, groups * 130ull * 4, kSentinel);
    for (int v = 0; v < 2; ++v) { g.fill(bDirect[v], n * 20ull, kSentinel); g.fill(bCounted[v], n * 20ull, kSentinel); }
    g.fill(bCounts, 8, kSentinel);
    // Controls written by the host: all leaves, one leaf per view (filled later), zero count.
    auto bOneCount = g.buffer(4, kStorage);
    const uint32_t oneCount = 1;
    g.put(bOneCount, &oneCount, 4);
    auto bFull = g.buffer(n * 20ull, kStorage), bOne = g.buffer(40, kStorage), bZero = g.buffer(8, kStorage);
    {
        std::vector<uint32_t> full(n * 5ull);
        for (uint32_t i = 0; i < n; ++i) { auto* c = &full[i * 5ull]; c[0] = 36; c[1] = 1; c[2] = 0; c[3] = i * 8; c[4] = 0; }
        g.put(bFull, full.data(), full.size() * 4);
        g.fill(bOne, 40, 0); g.fill(bZero, 8, 0);
    }
    const uint16_t boxIndices[36] = {0, 2, 6, 0, 6, 4, 1, 3, 7, 1, 7, 5, 0, 1, 5, 0, 5, 4,
                                     2, 3, 7, 2, 7, 6, 0, 1, 3, 0, 3, 2, 4, 5, 7, 4, 7, 6};
    auto bIndex = g.buffer(sizeof boxIndices, BufferUsageFlagBits::eIndexBuffer);
    g.put(bIndex, boxIndices, sizeof boxIndices);
    auto bRead = g.buffer(pxBytes * kModes * 2, BufferUsageFlagBits::eTransferDst);

    // Descriptor set.
    DescriptorPoolSize sizes[] = {{DescriptorType::eUniformBuffer, 1}, {DescriptorType::eStorageBuffer, kBindings - 1}};
    auto pool = d.createDescriptorPoolUnique({{}, 1, 2, sizes});
    auto setLayout = *pl.setLayout;
    auto set = d.allocateDescriptorSets({*pool, 1, &setLayout})[0];
    const Buffer* bound[kBindings] = {&bCamera, &bLeaves, &bMasks, &bBins, &bDirect[0], &bDirect[1], &bCounted[0], &bCounted[1], &bCounts};
    std::vector<DescriptorBufferInfo> infos;
    infos.reserve(kBindings);
    std::vector<WriteDescriptorSet> writes;
    for (uint32_t b = 0; b < kBindings; ++b) {
        infos.push_back({*bound[b]->buffer, 0, VK_WHOLE_SIZE});
        writes.push_back(WriteDescriptorSet().setDstSet(set).setDstBinding(b).setDescriptorCount(1)
            .setDescriptorType(b == 0 ? DescriptorType::eUniformBuffer : DescriptorType::eStorageBuffer).setPBufferInfo(&infos.back()));
    }
    d.updateDescriptorSets(writes, {});

    auto cmdPool = d.createCommandPoolUnique({CommandPoolCreateFlagBits::eResetCommandBuffer, g.family});
    auto cmd = d.allocateCommandBuffers({*cmdPool, CommandBufferLevel::ePrimary, 1})[0];
    auto fence = d.createFenceUnique({});

    std::vector<RenderTarget> targets;
    for (int i = 0; i < 2 * kModes; ++i) targets.push_back(makeTarget(g, S));
    auto slot = [](Mode m, int view) { return int(m) * 2 + view; };

    auto renderOne = [&](Mode mode, int view, unsigned copies = 1, bool copy = true) {
        auto& t = targets[slot(mode, view)];
        const PipelineStageFlags2 attach = PipelineStageFlagBits2::eColorAttachmentOutput;
        imageBarrier(cmd, *t.color.image, ImageAspectFlagBits::eColor, ImageLayout::eUndefined, ImageLayout::eColorAttachmentOptimal,
                     PipelineStageFlagBits2::eNone, AccessFlagBits2::eNone, attach, AccessFlagBits2::eColorAttachmentWrite);
        imageBarrier(cmd, *t.depth.image, ImageAspectFlagBits::eDepth, ImageLayout::eUndefined, ImageLayout::eDepthAttachmentOptimal,
                     PipelineStageFlagBits2::eNone, AccessFlagBits2::eNone,
                     PipelineStageFlagBits2::eEarlyFragmentTests | PipelineStageFlagBits2::eLateFragmentTests,
                     AccessFlagBits2::eDepthStencilAttachmentRead | AccessFlagBits2::eDepthStencilAttachmentWrite);
        RenderingAttachmentInfo color(*t.color.view, ImageLayout::eColorAttachmentOptimal, ResolveModeFlagBits::eNone, {}, ImageLayout::eUndefined,
                                      AttachmentLoadOp::eClear, AttachmentStoreOp::eStore, ClearValue(ClearColorValue(std::array<uint32_t, 4>{0, 0, 0, 0})));
        RenderingAttachmentInfo depth(*t.depth.view, ImageLayout::eDepthAttachmentOptimal, ResolveModeFlagBits::eNone, {}, ImageLayout::eUndefined,
                                      AttachmentLoadOp::eClear, AttachmentStoreOp::eDontCare, ClearValue(ClearDepthStencilValue(1.0f, 0)));
        RenderingInfo ri({}, Rect2D({0, 0}, {S, S}), 1, 0, 1, &color, &depth);
        cmd.beginRendering(ri);
        cmd.bindPipeline(PipelineBindPoint::eGraphics, *pl.raster);
        cmd.bindDescriptorSets(PipelineBindPoint::eGraphics, *pl.layout, 0, set, {});
        const std::array<uint32_t, 2> push = {uint32_t(view), 0};
        cmd.pushConstants<uint32_t>(*pl.layout, ShaderStageFlagBits::eCompute | ShaderStageFlagBits::eVertex, 0, push);
        cmd.setViewport(0, Viewport(0, 0, float(S), float(S), 0, 1));
        cmd.setScissor(0, Rect2D({0, 0}, {S, S}));
        cmd.bindIndexBuffer(*bIndex.buffer, 0, IndexType::eUint16);
        for (unsigned j=0; j<copies; ++j) switch (mode) {
        case kDirect:
            for (uint32_t i = 0; i < n; ++i)
                if (oracle.rows[i].view[view]) cmd.drawIndexed(36, 1, 0, i * 8, 0);
            break;
        case kFixed: cmd.drawIndexedIndirect(*bDirect[view].buffer, 0, n, 20); break;
        case kCounted: cmd.drawIndexedIndirectCount(*bCounted[view].buffer, 0, *bCounts.buffer, view * 4, n, 20); break;
        case kFull: cmd.drawIndexedIndirect(*bFull.buffer, 0, n, 20); break;
        case kZero: cmd.drawIndexedIndirectCount(*bCounted[view].buffer, 0, *bZero.buffer, 0, n, 20); break;
        case kOne: cmd.drawIndexedIndirectCount(*bOne.buffer, view * 20, *bOneCount.buffer, 0, 1, 20); break;
        default: break;
        }
        cmd.endRendering();
        if (!copy) return;
        imageBarrier(cmd, *t.color.image, ImageAspectFlagBits::eColor, ImageLayout::eColorAttachmentOptimal, ImageLayout::eTransferSrcOptimal,
                     attach, AccessFlagBits2::eColorAttachmentWrite, PipelineStageFlagBits2::eCopy, AccessFlagBits2::eTransferRead);
        cmd.copyImageToBuffer(*t.color.image, ImageLayout::eTransferSrcOptimal, *bRead.buffer,
                              BufferImageCopy(pxBytes * slot(mode, view), 0, 0, ImageSubresourceLayers(ImageAspectFlagBits::eColor, 0, 0, 1), {0, 0, 0}, {S, S, 1}));
    };
    auto submit = [&](auto record) {
        cmd.reset();
        cmd.begin({CommandBufferUsageFlagBits::eOneTimeSubmit});
        record();
        memoryBarrier(cmd, PipelineStageFlagBits2::eAllCommands, AccessFlagBits2::eMemoryWrite, PipelineStageFlagBits2::eHost, AccessFlagBits2::eHostRead);
        cmd.end();
        auto start = std::chrono::steady_clock::now();
        CommandBufferSubmitInfo ci(cmd);
        SubmitInfo2 si; si.commandBufferInfoCount = 1; si.pCommandBufferInfos = &ci;
        g.queue.submit2(si, *fence);
        if (d.waitForFences(*fence, true, 30'000'000'000ull) != Result::eSuccess) throw std::runtime_error("GPU wait timed out");
        d.resetFences(*fence);
        r.gpuMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };

    // Submission A: cull, bins, compaction, then four render modes for both views.
    auto classify = [&] {
        const std::array<uint32_t, 2> push = {0, opt.fault};
        cmd.bindDescriptorSets(PipelineBindPoint::eCompute, *pl.layout, 0, set, {});
        cmd.pushConstants<uint32_t>(*pl.layout, ShaderStageFlagBits::eCompute | ShaderStageFlagBits::eVertex, 0, push);
        cmd.bindPipeline(PipelineBindPoint::eCompute, *pl.cull);
        cmd.dispatch(groups, 1, 1);
        memoryBarrier(cmd, PipelineStageFlagBits2::eComputeShader, AccessFlagBits2::eShaderStorageWrite,
                      PipelineStageFlagBits2::eComputeShader, AccessFlagBits2::eShaderStorageRead);
        cmd.bindPipeline(PipelineBindPoint::eCompute, *pl.compact);
        cmd.dispatch(groups, 1, 1);
        memoryBarrier(cmd, PipelineStageFlagBits2::eComputeShader, AccessFlagBits2::eShaderStorageWrite,
                      PipelineStageFlagBits2::eDrawIndirect | PipelineStageFlagBits2::eVertexShader,
                      AccessFlagBits2::eIndirectCommandRead | AccessFlagBits2::eShaderStorageRead);
    };
    submit([&] {
        classify();
        for (Mode m : {kDirect, kFixed, kCounted, kFull, kZero})
            for (int v = 0; v < 2; ++v) renderOne(m, v);
    });

    // Read back compute results.
    auto gpuMasks = g.get<uint32_t>(bMasks, n * 3ull);
    auto gpuBins = g.get<uint32_t>(bBins, groups * 130ull);
    auto counts = g.get<uint32_t>(bCounts, 2);
    std::vector<uint32_t> direct[2], counted[2];
    for (int v = 0; v < 2; ++v) { direct[v] = g.get<uint32_t>(bDirect[v], n * 5ull); counted[v] = g.get<uint32_t>(bCounted[v], n * 5ull); }
    auto pixels = [&](Mode m, int v) { return g.get<uint32_t>(bRead, size_t(S) * S, pxBytes * slot(m, v)); };

    // Pick the "one" control from the full image: the leaf covering the most pixels.
    for (int v = 0; v < 2; ++v) {
        auto stats = visvk::imageStats(pixels(kFull, v));
        r.distinctIds[v] = stats.ids.size();
        std::uint32_t pick = 0; std::size_t most = 0;
        for (auto& [id, cnt] : stats.ids) if (cnt > most) { most = cnt; pick = id; }
        r.oneLeafId[v] = pick;
        for (uint32_t i = 0; i < n; ++i)
            if (geo.leaves[i].id == pick) { const uint32_t c[5] = {36, 1, 0, i * 8, 0}; g.put(bOne, c, 20, v * 20); }
    }
    submit([&] {
        cmd.bindDescriptorSets(PipelineBindPoint::eCompute, *pl.layout, 0, set, {});
        for (int v = 0; v < 2; ++v) renderOne(kOne, v);
    });

    // ---- checks ----
    {   // masks
        size_t bad = 0; std::string first;
        for (uint32_t i = 0; i < n; ++i) {
            const auto& o = oracle.rows[i];
            if (gpuMasks[i * 3] != o.id || gpuMasks[i * 3 + 1] != o.view[0] || gpuMasks[i * 3 + 2] != o.view[1]) {
                if (!bad++) first = "first at leaf " + std::to_string(i) + " id " + std::to_string(o.id) + " gpu " + std::to_string(gpuMasks[i * 3 + 1]) + "/" + std::to_string(gpuMasks[i * 3 + 2]) + " oracle " + std::to_string(o.view[0]) + "/" + std::to_string(o.view[1]);
            }
        }
        add("masks_match_oracle", bad == 0, bad ? std::to_string(bad) + " rows differ; " + first : "");
    }
    {   // bins, including untouched tail slots
        size_t bad = 0;
        for (uint32_t gr = 0; gr < groups; ++gr)
            for (int v = 0; v < 2; ++v) {
                const auto& want = oracle.bins[v][gr];
                const uint32_t* b = &gpuBins[gr * 130ull + v * 65ull];
                bool ok = b[0] == want.size();
                for (size_t k = 0; ok && k < 64; ++k) ok = b[1 + k] == (k < want.size() ? want[k] : kSentinel);
                bad += !ok;
            }
        add("bins_match_oracle", bad == 0, bad ? std::to_string(bad) + " bins differ" : "");
    }
    std::vector<uint32_t> want[2];
    for (int v = 0; v < 2; ++v) {
        want[v] = visvk::visibleIds(oracle, v);
        r.visible[v] = static_cast<uint32_t>(want[v].size());
        if (expectVisible >= 0)
            add(std::string("edge_visible_count_") + (v ? "main" : "pip"), want[v].size() == size_t(expectVisible),
                "oracle " + std::to_string(want[v].size()) + " expected " + std::to_string(expectVisible));
    }
    std::vector<uint32_t> directIds[2], countedIds[2];
    for (int v = 0; v < 2; ++v) {
        const char* vn = v ? "main" : "pip";
        // direct: every entry well formed, instanceCount equals the oracle flag
        size_t bad = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t* c = &direct[v][i * 5ull];
            const bool ok = c[0] == 36 && c[2] == 0 && c[3] == i * 8 && c[4] == 0 && c[1] == oracle.rows[i].view[v];
            bad += !ok;
            if (c[1] == 1 && c[3] / 8 < n) directIds[v].push_back(oracle.rows[c[3] / 8].id);
        }
        add(std::string("direct_commands_") + vn, bad == 0, bad ? std::to_string(bad) + " commands differ" : "");
        // counted: count, ordered IDs, untouched tail
        add(std::string("counted_count_") + vn, counts[v] == want[v].size(), "gpu " + std::to_string(counts[v]) + " oracle " + std::to_string(want[v].size()));
        bool wellFormed = counts[v] <= n;
        for (uint32_t k = 0; wellFormed && k < counts[v]; ++k) {
            const uint32_t* c = &counted[v][k * 5ull];
            if (!(c[0] == 36 && c[1] == 1 && c[2] == 0 && c[4] == 0 && c[3] % 8 == 0 && c[3] / 8 < n)) wellFormed = false;
            else countedIds[v].push_back(oracle.rows[c[3] / 8].id);
        }
        add(std::string("counted_commands_") + vn, wellFormed);
        add(std::string("counted_ids_ordered_") + vn, countedIds[v] == want[v]);
        bool tail = counts[v] <= n;
        for (size_t k = std::min<size_t>(counts[v], n); tail && k < n; ++k)
            for (int w = 0; w < 5; ++w) tail &= counted[v][k * 5 + w] == kSentinel;
        add(std::string("counted_tail_untouched_") + vn, tail);
        add(std::string("direct_ids_equal_counted_") + vn, directIds[v] == countedIds[v]);
    }
    for (int v = 0; v < 2; ++v) {
        const char* vn = v ? "main" : "pip";
        std::vector<uint32_t> img[kModes];
        for (Mode m : {kDirect, kFixed, kCounted, kFull, kZero, kOne}) img[m] = pixels(m, v);
        for (Mode m : {kDirect, kFixed, kCounted, kFull, kZero, kOne}) r.litPixels[v][kModeName[m]] = visvk::imageStats(img[m]).lit;
        long long first = 0;
        auto same = [&](Mode a, Mode b) {
            size_t diff = visvk::diffPixels(img[a], img[b], first);
            add(std::string("pixels_") + kModeName[a] + "_equals_" + kModeName[b] + "_" + vn, diff == 0,
                diff ? std::to_string(diff) + " differ, first at x=" + std::to_string(first % S) + " y=" + std::to_string(first / S) : "");
        };
        same(kDirect, kFixed);
        same(kDirect, kCounted);
        same(kCounted, kFull);   // conservative culling must not change any pixel
        auto sd = visvk::imageStats(img[kDirect]);
        const std::set<uint32_t> visibleSet(want[v].begin(), want[v].end());
        bool inside = true;
        for (auto& [id, cnt] : sd.ids) inside &= visibleSet.count(id) > 0;
        add(std::string("pixel_ids_are_visible_") + vn, inside);
        // Nonblank is required only when something is visible; an empty visible set must render blank.
        const bool expectLit = !want[v].empty();
        add(std::string("control_full_nonblank_") + vn, (sd.lit > 0) == expectLit,
            std::to_string(sd.lit) + " lit pixels, " + std::to_string(sd.ids.size()) + " distinct IDs" + (expectLit ? "" : " (blank expected: nothing visible)"));
        auto sz = visvk::imageStats(img[kZero]);
        add(std::string("control_zero_blank_") + vn, sz.lit == 0, std::to_string(sz.lit) + " lit");
        auto so = visvk::imageStats(img[kOne]);
        add(std::string("control_one_single_leaf_") + vn, so.ids.size() == (r.oneLeafId[v] ? 1u : 0u) && (so.ids.empty() || so.ids.begin()->first == r.oneLeafId[v]),
            "leaf id " + std::to_string(r.oneLeafId[v]) + ", " + std::to_string(so.lit) + " lit");
        // The controls only discriminate when they differ from the culled image.
        long long dummy = 0;
        add(std::string("control_one_differs_from_full_") + vn, sd.ids.size() <= 1 || visvk::diffPixels(img[kOne], img[kFull], dummy) > 0,
            sd.ids.size() <= 1 ? "vacuous: one visible ID" : "");
        if (!opt.dump.empty()) {
            fs::create_directories(opt.dump);
            for (Mode m : {kDirect, kFixed, kCounted, kFull, kZero, kOne}) {
                std::ofstream f(fs::path(opt.dump) / (name + "_" + vn + "_" + kModeName[m] + ".u32"), std::ios::binary);
                f.write(reinterpret_cast<const char*>(img[m].data()), img[m].size() * 4);
            }
        }
    }
    if (!opt.density.empty() && r.pass()) {
        std::ofstream out(opt.density, opt.split>1 ? std::ios::app : std::ios::trunc);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        if (opt.split<=1) out << "block,copies,mode,sample,us\n";
        // Paired series. Direct uses the static oracle. Counted reclassifies once per pair of views.
        const auto ref0 = pixels(kDirect, 0), ref1 = pixels(kDirect, 1);
        for (unsigned block=0; block<(opt.timing ? 5u : 1u); ++block)
            for (unsigned level=0; level<(opt.split ? 1u : 8u); ++level) {
                unsigned copies=opt.split ? opt.split : 1u << (block%2 ? 7-level : level);
                for (unsigned k=0; k<2; ++k) {
                    const Mode mode = (block+k+level)%2 ? kCounted : kDirect;
                    auto run = [&](bool read) {
                        submit([&] {
                            if (mode==kCounted) classify();
                            for (int v=0; v<2; ++v) renderOne(mode,v,opt.split ? 1u : copies,read);
                        });
                    };
                    auto verify = [&] {
                        run(true);
                        if (pixels(mode,0)!=ref0 || pixels(mode,1)!=ref1)
                            throw std::runtime_error("density image mismatch");
                    };
                    verify();
                    if (opt.timing) {
                        for (int i=0;i<8;++i) run(false);
                        std::array<double,64> samples{};
                        for (auto& sample : samples) {
                            auto begin=std::chrono::steady_clock::now();
                            run(false);
                            sample=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count();
                        }
                        verify();
                        for (size_t i=0; i<samples.size(); ++i)
                            out << block << ',' << copies << ',' << kModeName[mode] << ',' << i << ',' << samples[i] << '\n';
                    }
                }
            }
        out.close();
    }
    add("validation_errors_zero", errors.load() == errorsBefore, std::to_string(errors.load() - errorsBefore) + " new");
    return r;
}

std::string toJson(const Options& opt, const Gpu& g, const std::vector<CaseResult>& results, bool allPass) {
    std::ostringstream j;
    j << "{\"phase\":\"4.2\",\"adapter\":\"" << jsonEscape(g.adapter) << "\",\"image_size\":" << opt.size
      << ",\"fault\":\"" << kFaultName[opt.fault] << "\",\"pass\":" << (allPass ? "true" : "false") << ",\"cases\":[";
    for (size_t i = 0; i < results.size(); ++i) {
        auto& r = results[i];
        j << (i ? "," : "") << "{\"name\":\"" << r.name << "\",\"frame\":" << r.frame << ",\"leaves\":" << r.leaves
          << ",\"oracle\":\"" << jsonEscape(r.oracle) << "\",\"visible\":{\"pip\":" << r.visible[0] << ",\"main\":" << r.visible[1]
          << "},\"distinct_pixel_ids\":{\"pip\":" << r.distinctIds[0] << ",\"main\":" << r.distinctIds[1]
          << "},\"one_leaf_id\":{\"pip\":" << r.oneLeafId[0] << ",\"main\":" << r.oneLeafId[1] << "},\"lit_pixels\":{";
        for (int v = 0; v < 2; ++v) {
            j << (v ? "," : "") << "\"" << (v ? "main" : "pip") << "\":{";
            bool first = true;
            for (auto& [mode, lit] : r.litPixels[v]) { j << (first ? "" : ",") << "\"" << mode << "\":" << lit; first = false; }
            j << "}";
        }
        j << "},\"submit_wait_ms\":" << r.gpuMs << ",\"pass\":" << (r.pass() ? "true" : "false") << ",\"checks\":[";
        for (size_t k = 0; k < r.checks.size(); ++k)
            j << (k ? "," : "") << "{\"name\":\"" << r.checks[k].name << "\",\"pass\":" << (r.checks[k].pass ? "true" : "false")
              << ",\"detail\":\"" << jsonEscape(r.checks[k].detail) << "\"}";
        j << "]}";
    }
    j << "]}\n";
    return j.str();
}

}  // namespace

int main(int argc, char** argv) {
    try {
        Options opt = parse(argc, argv);
        if (opt.edges && opt.timing) usage("--edges cannot be combined with timing");
        auto gpu = openGpu(opt.timing, opt.split != 0);
        auto pipelines = makePipelines(*gpu, opt.shaders, opt.split != 0);
        std::vector<CaseResult> results;
        auto run = [&](const std::string& name, const fs::path& geometry, const fs::path& mask) {
            results.push_back(runCase(*gpu, pipelines, opt, name, visibility::read(geometry), mask));
            std::fprintf(stderr, "%-10s %s\n", name.c_str(), results.back().pass() ? "PASS" : "FAIL");
            for (auto& c : results.back().checks) if (!c.pass) std::fprintf(stderr, "  FAIL %s %s\n", c.name.c_str(), c.detail.c_str());
        };
        if (opt.edges) {
            for (const char* kind : {"zero", "one", "all"})
                for (unsigned n : {64u, 128u}) {
                    const std::string name = std::string("edge-") + kind + "-" + std::to_string(n);
                    results.push_back(runCase(*gpu, pipelines, opt, name, edgeGeometry(kind, n), {},
                                              std::string(kind) == "zero" ? 0 : std::string(kind) == "one" ? 1 : int(n)));
                    std::fprintf(stderr, "%-14s %s\n", name.c_str(), results.back().pass() ? "PASS" : "FAIL");
                    for (auto& c : results.back().checks) if (!c.pass) std::fprintf(stderr, "  FAIL %s %s\n", c.name.c_str(), c.detail.c_str());
                }
        } else if (!opt.geometry.empty()) run(opt.name, opt.geometry, opt.mask);
        else {
            fs::path root = opt.dataset;
            for (auto& c : opt.cases) {
                fs::path geometry = c == "synthetic" ? root / "controls.bin" : c == "swapped" ? root / "swapped.bin" : root / "captures" / c / "visibility" / "geometry.bin";
                auto mask = root / "oracle" / (c + ".mask");
                if (opt.split) {
                    for (opt.split=1; opt.split<=64; opt.split*=2)
                        run(c+"-x"+std::to_string(opt.split), geometry, mask);
                } else run(c, geometry, mask);
            }
        }
        gpu->device->waitIdle();
        bool all = true;
        for (auto& r : results) all &= r.pass();
        auto json = toJson(opt, *gpu, results, all);
        std::cout << json;
        if (!opt.json.empty()) std::ofstream(opt.json) << json;
        return all ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 2;
    }
}
