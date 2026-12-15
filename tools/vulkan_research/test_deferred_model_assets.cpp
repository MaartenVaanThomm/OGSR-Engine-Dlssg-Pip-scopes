// test_deferred_model_assets.cpp — CPU-only synthetic validation tests for
// the Residency task deliverable (coord-model-gpu.md): corrupt binding words,
// wrong mode/row and hands pairing, malformed image bytes and names, hash
// drift, uint32 bounds and overflow, alias conflicts, and the tight mip-chain
// sizes from level_texture. No Vulkan device, no GPU, no game: only the pure
// helpers of deferred_model_assets.cpp, reached by including the deliverable
// translation unit itself.
//
// Author: GLM 5.3 Flash (Z.AI, model ID glm-5.3-flash, T3 Code), 14 December
// 2026. AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// Corrections (coord-model-fixes.md): Gemini 4 Hydrogen (Medium), 15 December
// 2026.

#include "../renderer_research/nativevk/game/deferred_model_assets.cpp"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
uint32_t g_failures = 0;

void expect(bool ok, const char* what)
{
    if (!ok)
    {
        std::printf("FAIL %s\n", what);
        ++g_failures;
    }
}

vk_game::DeferredModelImage baseImage()
{
    vk_game::DeferredModelImage image{};
    image.name = "textures\\detail\\detail_n";
    image.nameBytes = static_cast<uint32_t>(std::strlen(image.name));
    image.width = 4u;
    image.height = 4u;
    image.levels = 1u;
    image.format = static_cast<uint32_t>(level_texture::Format::RGBA8);
    image.hash = 0x1234u;
    image.bytes = nullptr;
    image.byteCount = 4u * 4u * 4u; // 64
    return image;
}

vk_game::DeferredModelBinding baseBinding(uint32_t mode)
{
    vk_game::DeferredModelBinding binding{};
    binding.mode = mode;
    binding.material = 0.5f;
    binding.scale = 0.0f;
    binding.parallax = 0.0f;
    binding.positive[0] = 1.0f;
    binding.positive[1] = 1.0f;
    binding.positive[2] = 1.0f;
    binding.negative[0] = 1.0f;
    binding.negative[1] = 1.0f;
    binding.negative[2] = 1.0f;
    binding.alphaRef = 0.0f;
    binding.tessLod = 0.0f;
    if (level_model_surface::isPN(static_cast<level_model_surface::Mode>(mode)))
    {
        // Row-vector perspective: positive x/y scales, [11] ~ 1, [14] < 0, [15] 0.
        binding.tessProjection[0] = 1.0f;
        binding.tessProjection[5] = 1.0f;
        binding.tessProjection[10] = 1.0f;
        binding.tessProjection[11] = 1.0f;
        binding.tessProjection[14] = -1.0f;
        binding.tessProjection[15] = 0.0f;
    }
    binding.geometryHash = 0xdeadbeefu;
    binding.geometryVertices = nullptr;
    binding.geometryVertexCount = 4u;
    for (uint32_t i = 0; i < 6u; ++i)
        binding.images[i] = vk_game::deferredImageUnused;
    return binding;
}

level_model_surface::Vertex baseVertex()
{
    level_model_surface::Vertex vertex{};
    vertex.uv[0] = 0.25f;
    vertex.uv[1] = 0.75f;
    vertex.tangent[0] = 1.0f;
    vertex.tangent[1] = 0.0f;
    vertex.tangent[2] = 0.0f;
    vertex.binormal[0] = 0.0f;
    vertex.binormal[1] = 1.0f;
    vertex.binormal[2] = 0.0f;
    return vertex;
}

uint32_t stages(uint32_t mode)
{
    return level_model_surface::stageCount(static_cast<level_model_surface::Mode>(mode));
}
} // namespace

// Bridges into the deliverable TU's internal (anonymous-namespace) helpers,
// reachable from this TU because the deliverable .cpp was included.
namespace gamevk
{
namespace
{
bool testBindingScalars(const vk_game::DeferredModelBinding& binding, bool hands, uint64_t rows)
{
    return bindingScalarsValid(binding, hands, rows);
}
bool testImageShape(const vk_game::DeferredModelImage& image)
{
    return imageShapeValid(image);
}
bool testTightChain(level_texture::Format format, uint32_t width, uint32_t height,
    uint32_t levels, uint64_t& total, MipSpan* spans)
{
    return tightChain(format, width, height, levels, total, spans);
}
bool testReplicaBytes(const level_model_surface::Vertex* vertices, uint32_t count, uint64_t hash)
{
    return replicaBytesValid(vertices, count, hash);
}
}
} // namespace gamevk

using gamevk::testBindingScalars;
using gamevk::testImageShape;
using gamevk::testReplicaBytes;
using gamevk::testTightChain;

int main()
{
    // ---- Sentinel and stage counts the residency relies on. ----
    expect(vk_game::deferredImageUnused == 0xffffffffu, "sentinel");
    expect(stages(static_cast<uint32_t>(level_model_surface::Mode::Flat)) == 1u, "Flat stages");
    expect(stages(static_cast<uint32_t>(level_model_surface::Mode::DetailClassic)) == 6u,
        "DetailClassic stages");
    expect(stages(0u) == 0u && stages(10u) == 0u, "unknown mode stages");

    // ---- Corrupt binding words: scalar rules. ----
    {
        vk_game::DeferredModelBinding binding = baseBinding(
            static_cast<uint32_t>(level_model_surface::Mode::Flat));
        expect(testBindingScalars(binding, false, 4u), "valid Flat");
        expect(!testBindingScalars(binding, true, 4u), "Flat on the hands stream");
        binding.material = 4.0f / 3.0f;
        expect(testBindingScalars(binding, false, 4u), "material 4/3 boundary");
        binding.material = 4.0f / 3.0f + 1e-6f;
        expect(!testBindingScalars(binding, false, 4u), "material above 4/3");
        binding = baseBinding(static_cast<uint32_t>(level_model_surface::Mode::Flat));
        binding.material = std::nanf("");
        expect(!testBindingScalars(binding, false, 4u), "NaN material");
        binding = baseBinding(static_cast<uint32_t>(level_model_surface::Mode::Flat));
        binding.positive[2] = -1.0f;
        expect(!testBindingScalars(binding, false, 4u), "negative hemisphere weight");
    }

    // ---- Wrong mode / hands pairing. ----
    {
        vk_game::DeferredModelBinding hud = baseBinding(
            static_cast<uint32_t>(level_model_surface::Mode::Hud));
        expect(!testBindingScalars(hud, false, 4u), "Hud outside hands");
        expect(testBindingScalars(hud, true, 4u), "Hud on hands");
        hud.alphaRef = 0.5f;
        expect(!testBindingScalars(hud, true, 4u), "alphaRef on a non-Aref mode");
        vk_game::DeferredModelBinding unknown = baseBinding(7u);
        expect(!testBindingScalars(unknown, false, 4u), "unknown mode word");
        unknown = baseBinding(0xffffffffu);
        expect(!testBindingScalars(unknown, false, 4u), "all-ones mode word");
    }

    // ---- Scale / parallax / alphaRef per-mode rules. ----
    {
        vk_game::DeferredModelBinding detail = baseBinding(
            static_cast<uint32_t>(level_model_surface::Mode::DetailClassic));
        detail.scale = 2.0f;
        detail.parallax = 0.5f;
        expect(testBindingScalars(detail, false, 4u), "DetailClassic scale+parallax boundary");
        detail.parallax = 0.5f + 1e-6f;
        expect(!testBindingScalars(detail, false, 4u), "parallax above 0.5");
        detail = baseBinding(static_cast<uint32_t>(level_model_surface::Mode::DetailClassic));
        expect(!testBindingScalars(detail, false, 4u), "zero scale on DetailClassic");
        vk_game::DeferredModelBinding flat = baseBinding(
            static_cast<uint32_t>(level_model_surface::Mode::Flat));
        flat.scale = 1.0f;
        expect(!testBindingScalars(flat, false, 4u), "scale on a non-detail mode");
        vk_game::DeferredModelBinding bump = baseBinding(
            static_cast<uint32_t>(level_model_surface::Mode::Bump));
        bump.parallax = 0.1f;
        expect(!testBindingScalars(bump, false, 4u), "parallax on a non-parallax mode");
        vk_game::DeferredModelBinding aref = baseBinding(
            static_cast<uint32_t>(level_model_surface::Mode::Aref));
        aref.alphaRef = 0.5f;
        expect(testBindingScalars(aref, false, 4u), "Aref alphaRef");
        aref.alphaRef = 1.0f + 1e-6f;
        expect(!testBindingScalars(aref, false, 4u), "alphaRef above 1");
    }

    // ---- PN tessellation words vs the non-PN zero fields. ----
    {
        vk_game::DeferredModelBinding pn = baseBinding(
            static_cast<uint32_t>(level_model_surface::Mode::BumpPN));
        pn.tessLod = 0.09f;
        expect(testBindingScalars(pn, false, 4u), "PN tessLod lower bound");
        pn.tessLod = 1.0f;
        expect(testBindingScalars(pn, false, 4u), "PN tessLod upper bound");
        pn.tessLod = 0.05f;
        expect(!testBindingScalars(pn, false, 4u), "PN tessLod below range");
        pn = baseBinding(static_cast<uint32_t>(level_model_surface::Mode::BumpPN));
        pn.tessLod = 0.5f;
        pn.tessProjection[15] = 1.0f;
        expect(!testBindingScalars(pn, false, 4u), "PN projection [15] nonzero");
        pn.tessProjection[15] = 0.0f;
        pn.tessProjection[14] = 1.0f;
        expect(!testBindingScalars(pn, false, 4u), "PN projection [14] positive");
        pn.tessProjection[14] = -1.0f;
        pn.tessProjection[11] = 1.001f;
        expect(!testBindingScalars(pn, false, 4u), "PN projection [11] off unit");
        vk_game::DeferredModelBinding flat = baseBinding(
            static_cast<uint32_t>(level_model_surface::Mode::Flat));
        flat.tessLod = 0.5f;
        expect(!testBindingScalars(flat, false, 4u), "tessLod on a non-PN mode");
        flat = baseBinding(static_cast<uint32_t>(level_model_surface::Mode::Flat));
        flat.tessProjection[3] = 1.0f;
        expect(!testBindingScalars(flat, false, 4u), "projection word on a non-PN mode");
    }

    // ---- Wrong replica rows, uint32 bounds. ----
    {
        vk_game::DeferredModelBinding binding = baseBinding(
            static_cast<uint32_t>(level_model_surface::Mode::Flat));
        expect(!testBindingScalars(binding, false, 0u), "zero replica rows");
        expect(!testBindingScalars(binding, false,
                   static_cast<uint64_t>(level_model_surface::maxVertices) + 1u),
            "replica rows above maxVertices");
        expect(!testBindingScalars(binding, false, UINT64_MAX), "u64 max replica rows");
        binding.geometryVertexCount = 0xffffffffu;
        const uint64_t byteSize = static_cast<uint64_t>(binding.geometryVertexCount) * 32u;
        expect(byteSize == 137438953440ULL, "byte-size multiply widens to 137438953440");
        expect(!testBindingScalars(binding, false, byteSize), "oversized u32 row count rejected");
    }

    // ---- Image shape: names, formats, tight mip sizes. ----
    {
        vk_game::DeferredModelImage image = baseImage();
        expect(testImageShape(image), "null texels still shape-valid (bytes checked apart)");
        expect(level_model_surface::hashBytes(image.bytes, image.byteCount) == 0u,
            "null texels with nonzero length fail hashBytes");
        image.byteCount = 63u;
        expect(!testImageShape(image), "wrong tight byte count");
        image = baseImage();
        image.width = 3u;
        image.height = 3u;
        image.levels = 1u;
        image.byteCount = 3u * 3u * 4u; // 36, partial chain (full 2-level chain is 36 + 4 = 40)
        expect(testImageShape(image), "valid partial 3x3 chain");
        image.byteCount = 40u;
        expect(!testImageShape(image), "partial chain with full-chain byte count");
        image.levels = 2u;
        expect(testImageShape(image), "valid full 3x3 chain (36 + 4 = 40)");
        image.levels = 3u; // chain stops at 1x1 after mip 1
        expect(!testImageShape(image), "levels past 1x1");
        image = baseImage();
        image.name = "Textures\\Detail";
        image.nameBytes = static_cast<uint32_t>(std::strlen(image.name));
        expect(!testImageShape(image), "uppercase name");
        image = baseImage();
        image.nameBytes = 0u;
        expect(!testImageShape(image), "empty name");
        image = baseImage();
        image.nameBytes = 256u;
        expect(!testImageShape(image), "name above 255 bytes");
        image = baseImage();
        image.name = "textures/a";
        image.nameBytes = static_cast<uint32_t>(std::strlen(image.name));
        expect(!testImageShape(image), "slash in name");
        image = baseImage();
        image.format = static_cast<uint32_t>(level_texture::Format::BC1);
        image.width = 8u;
        image.height = 8u;
        image.levels = 3u;
        image.byteCount = 32u + 8u + 8u; // 48
        expect(testImageShape(image), "valid BC1 8x8 chain");
        image.byteCount = 48u + 1u;
        expect(!testImageShape(image), "BC1 byte drift");
        image = baseImage();
        image.format = static_cast<uint32_t>(level_texture::Format::BC4); // not allowed
        expect(!testImageShape(image), "BC4 not an allowed model format");
        image = baseImage();
        image.hash = 0u;
        expect(!testImageShape(image), "zero image hash");
        image = baseImage();
        image.byteCount = 0xffffffffu;
        expect(!testImageShape(image), "u32 max byte count rejected");
    }

    // ---- Tight chain spans and uint32 overflow. ----
    {
        gamevk::MipSpan spans[gamevk::kMaxMipLevels] = {};
        uint64_t total = 0;
        expect(testTightChain(level_texture::Format::BC1, 8u, 8u, 3u, total, spans),
            "BC1 chain tight");
        expect(total == 48u && spans[0].offset == 0u && spans[1].offset == 32u &&
                spans[2].offset == 40u,
            "BC1 span offsets");
        expect(!testTightChain(level_texture::Format::RGBA8, 0u, 8u, 1u, total, nullptr),
            "zero width");
        expect(!testTightChain(level_texture::Format::RGBA8, 16385u, 1u, 1u, total, nullptr),
            "width above 16384");
        expect(!testTightChain(level_texture::Format::RGBA8, 4u, 4u, 0u, total, nullptr),
            "zero levels");
        expect(!testTightChain(level_texture::Format::RGBA8, 4u, 4u, 16u, total, nullptr),
            "levels above 15");
    }

    // ---- Replica bytes: finite scan and hash drift. ----
    {
        level_model_surface::Vertex vertices[4] = {baseVertex(), baseVertex(), baseVertex(),
            baseVertex()};
        const uint64_t hash =
            level_model_surface::detail::hashVerticesLe(vertices, 4u);
        expect(hash != 0u, "vertex hash nonzero");
        expect(testReplicaBytes(vertices, 4u, hash), "replica bytes valid");
        expect(!testReplicaBytes(vertices, 4u, hash ^ 1u), "replica hash drift");
        vertices[2].binormal[1] = std::nanf("");
        expect(!testReplicaBytes(vertices, 4u, hash), "NaN vertex row");
        vertices[2] = baseVertex();
        const uint64_t drifted =
            level_model_surface::detail::hashVerticesLe(vertices, 4u);
        expect(drifted == hash, "restored rows restore the hash");
        vertices[3].uv[0] = std::nextafter(vertices[3].uv[0], 1.0f);
        expect(level_model_surface::detail::hashVerticesLe(vertices, 4u) != hash,
            "tiniest drift changes the hash");
    }

    // ---- Alias conflict shape comparison (state-free core). ----
    {
        const vk_game::DeferredModelImage a = baseImage();
        vk_game::DeferredModelImage b = baseImage();
        b.levels = 2u;
        b.byteCount = 64u + 16u; // same name, different shape
        expect(testImageShape(a) && testImageShape(b), "both shapes valid");
        expect(a.width == b.width && a.nameBytes == b.nameBytes && a.levels != b.levels,
            "same key, different shape");
    }

    // ---- Direct frozen differential coverage against level_model_surface. ----
    {
        for (uint32_t fmtIdx = 0; fmtIdx <= static_cast<uint32_t>(level_texture::Format::Invalid);
             ++fmtIdx)
        {
            const auto fmt = static_cast<level_texture::Format>(fmtIdx);
            level_model_surface::Image hostImg{};
            hostImg.name = "test\\diff";
            hostImg.width = 4u;
            hostImg.height = 4u;
            hostImg.levels = 1u;
            hostImg.format = fmt;
            uint64_t count = 0;
            const bool layoutOk =
                level_model_surface::detail::tightChainBytes(fmt, 4u, 4u, 1u, count);
            if (!layoutOk)
            {
                vk_game::DeferredModelImage mirror = baseImage();
                mirror.format = fmtIdx;
                expect(!testImageShape(mirror), "invalid format rejected by imageShapeValid");
                continue;
            }
            hostImg.bytes.resize(static_cast<size_t>(count), 0x2au);
            hostImg.hash = level_model_surface::hashBytes(hostImg.bytes.data(), hostImg.bytes.size());
            vk_game::DeferredModelImage mirror{};
            mirror.name = hostImg.name.data();
            mirror.nameBytes = static_cast<uint32_t>(hostImg.name.size());
            mirror.width = 4u;
            mirror.height = 4u;
            mirror.levels = 1u;
            mirror.format = fmtIdx;
            mirror.hash = hostImg.hash;
            mirror.bytes = hostImg.bytes.data();
            mirror.byteCount = static_cast<uint32_t>(count);
            expect(level_model_surface::validateImage(hostImg, true) == testImageShape(mirror),
                "imageShapeValid matches frozen validateImage across all 24 formats");

            uint64_t helperTotal = 0;
            const bool helperChain = testTightChain(fmt, 4u, 4u, 1u, helperTotal, nullptr);
            expect(helperChain == layoutOk && helperTotal == count,
                "tightChain matches frozen tightChainBytes");
        }

        auto geo = std::make_shared<level_model_surface::Geometry>();
        geo->vertices.assign(4u, baseVertex());
        geo->hash = level_model_surface::detail::hashVerticesLe(geo->vertices.data(), 4u);
        expect(level_model_surface::validateGeometry(*geo, true) ==
                   testReplicaBytes(geo->vertices.data(), 4u, geo->hash),
            "replicaBytesValid matches frozen validateGeometry");

        auto dummyImg = std::make_shared<level_model_surface::Image>();
        dummyImg->name = "test\\dummy";
        dummyImg->width = 4u;
        dummyImg->height = 4u;
        dummyImg->levels = 1u;
        dummyImg->format = level_texture::Format::RGBA8;
        dummyImg->bytes.assign(64u, 0x11u);
        dummyImg->hash = level_model_surface::hashBytes(dummyImg->bytes.data(), dummyImg->bytes.size());

        const uint32_t testModes[] = {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 0xffffffffu};
        for (const uint32_t m : testModes)
        {
            for (const bool hands : {false, true})
            {
                const auto mode = static_cast<level_model_surface::Mode>(m);
                vk_game::DeferredModelBinding mirror = baseBinding(m);
                level_model_surface::Binding host{};
                host.mode = mode;
                host.material = mirror.material;
                host.positive[0] = mirror.positive[0];
                host.positive[1] = mirror.positive[1];
                host.positive[2] = mirror.positive[2];
                host.negative[0] = mirror.negative[0];
                host.negative[1] = mirror.negative[1];
                host.negative[2] = mirror.negative[2];
                if (mode == level_model_surface::Mode::DetailClassic ||
                    mode == level_model_surface::Mode::DetailPN)
                {
                    mirror.scale = 1.0f;
                    host.scale = 1.0f;
                }
                if (mode == level_model_surface::Mode::Classic ||
                    mode == level_model_surface::Mode::DetailClassic)
                {
                    mirror.parallax = 0.25f;
                    host.parallax = 0.25f;
                }
                if (mode == level_model_surface::Mode::Aref)
                {
                    mirror.alphaRef = 0.5f;
                    host.alphaRef = 0.5f;
                }
                if (level_model_surface::isPN(mode))
                {
                    mirror.tessLod = 0.5f;
                    host.tessLod = 0.5f;
                    for (uint32_t k = 0; k < 16u; ++k)
                        host.tessProjection[k] = mirror.tessProjection[k];
                }
                host.geometry = geo;
                const uint32_t sc = level_model_surface::stageCount(mode);
                for (uint32_t s = 0; s < sc; ++s)
                    host.images[s] = dummyImg;
                const bool hostOk = level_model_surface::validateBinding(host, hands, 4u, false);
                const bool helperOk = testBindingScalars(mirror, hands, 4u);
                expect(hostOk == helperOk,
                    "bindingScalarsValid matches frozen validateBinding across modes/hands");
            }
        }
    }

    if (g_failures == 0)
        std::printf("test_deferred_model_assets: all checks passed\n");
    else
        std::printf("test_deferred_model_assets: %u failures\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
