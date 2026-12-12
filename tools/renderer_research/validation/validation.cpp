#include "validation.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace renderer_validation {
namespace {
Image image(Pass pass, unsigned frame) {
    Image result;
    result.pixels.reserve(width * height);
    unsigned left = 8 + frame * 8;
    if (pass == Pass::pip) left = width - (left + 24);
    for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
        const bool covered = x >= left && x < left + 24 && y >= 16 && y < 48;
        Pixel p{{0, 0, 0, 255}, 0, 1.0f};
        if (covered) {
            p.depth = .25f;
            if (pass == Pass::main) { p.color = {255, 0, 0, 255}; p.id = 11; }
            if (pass == Pass::pip) { p.color = {0, 255, 0, 255}; p.id = 22; }
        }
        result.pixels.push_back(p);
    }
    return result;
}
bool base_compatible(const DrawState& a, const DrawState& b) {
    return a.mesh_pool == b.mesh_pool && a.pipeline == b.pipeline && a.depth_state == b.depth_state;
}
}
FrameResult expected_frame(unsigned frame) {
    if (frame > 1) throw std::invalid_argument("expected frame must be 0 or 1");
    const std::optional<unsigned> history = frame ? std::optional<unsigned>{0} : std::nullopt;
    // Draw 1 is the quad; draw 2 represents an unsupported material and is skipped.
    FrameResult result{frame, history, history, {}};
    for (Pass pass : {Pass::shadow, Pass::main, Pass::pip})
        result.passes.push_back({pass, {1, 2}, {2}, image(pass, frame)});
    return result;
}
std::vector<std::string> compare(const FrameResult& actual) {
    std::vector<std::string> errors;
    if (actual.frame > 1) return {"invalid frame " + std::to_string(actual.frame)};
    const auto expected = expected_frame(actual.frame);
    if (actual.main_history != expected.main_history) errors.push_back("main history mismatch");
    if (actual.pip_history != expected.pip_history) errors.push_back("pip history mismatch");
    if (actual.passes.size() != expected.passes.size()) errors.push_back("pass count mismatch");
    const auto count = std::min(actual.passes.size(), expected.passes.size());
    for (std::size_t i = 0; i < count; ++i) {
        const auto& a = actual.passes[i]; const auto& e = expected.passes[i];
        const std::string prefix = "pass " + std::to_string(i) + ": ";
        if (a.pass != e.pass) errors.push_back(prefix + "order mismatch");
        if (a.draws != e.draws) errors.push_back(prefix + "draw order mismatch");
        if (a.skipped != e.skipped) errors.push_back(prefix + "fallback mismatch");
        if (a.image.pixels.size() != e.image.pixels.size()) { errors.push_back(prefix + "image size mismatch"); continue; }
        for (std::size_t j = 0; j < e.image.pixels.size(); ++j) {
            const auto& p = a.image.pixels[j]; const auto& q = e.image.pixels[j];
            // Shadow has no color or ID attachment.
            if ((e.pass != Pass::shadow && (p.color != q.color || p.id != q.id)) ||
                !std::isfinite(p.depth) || std::abs(p.depth - q.depth) > 1e-6f) {
                errors.push_back(prefix + "pixel (" + std::to_string(j % width) + "," + std::to_string(j / width) + ") mismatch");
                break;
            }
        }
    }
    return errors;
}
Counts grouping(const std::vector<DrawState>& draws) {
    Counts c{static_cast<unsigned>(draws.size()), 0, 0};
    bool all_indexable = true, mixed_textures = false;
    unsigned first_texture = 0;
    for (std::size_t i = 0; i < draws.size(); ++i) {
        if (i == 0 || !base_compatible(draws[i-1], draws[i]) || draws[i-1].texture != draws[i].texture) ++c.batches;
        const bool different = i != 0 && draws[i].texture != first_texture;
        const bool new_run = i == 0 || !base_compatible(draws[i-1], draws[i]) ||
            ((mixed_textures || different) && !(all_indexable && draws[i].material_indexable));
        if (new_run) {
            ++c.material_runs;
            first_texture = draws[i].texture;
            all_indexable = draws[i].material_indexable;
            mixed_textures = false;
        } else {
            mixed_textures = mixed_textures || different;
            all_indexable = all_indexable && draws[i].material_indexable;
        }
    }
    return c;
}
std::vector<std::string> compare_grouping(const std::vector<DrawState>& actual, const std::vector<unsigned>& order, Counts expected) {
    std::vector<std::string> errors;
    if (actual.size() != order.size()) errors.push_back("draw sequence length mismatch");
    else for (std::size_t i = 0; i < order.size(); ++i) if (actual[i].draw_id != order[i]) { errors.push_back("draw order mismatch at " + std::to_string(i)); break; }
    auto c = grouping(actual);
    if (c.draws != expected.draws || c.batches != expected.batches || c.material_runs != expected.material_runs) errors.push_back("D/B/M mismatch: " + std::to_string(c.draws) + "/" + std::to_string(c.batches) + "/" + std::to_string(c.material_runs));
    return errors;
}
}

