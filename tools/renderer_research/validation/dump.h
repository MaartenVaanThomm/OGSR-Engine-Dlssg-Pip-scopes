#pragma once
#include "validation.h"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace renderer_validation {
// Writes accepted, top-down frames as tightly packed little-endian attachments.
inline void dump_frame(const FrameResult& frame, const std::string& directory) {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
                  "D32_FLOAT requires IEEE-754 binary32");
    if (!compare(frame).empty()) throw std::runtime_error("cannot dump invalid frame");
    const std::filesystem::path dir(directory);
    if (directory.empty() || !std::filesystem::is_directory(dir))
        throw std::runtime_error("dump directory does not exist: " + directory);
    for (const auto& pass : frame.passes) {
        const char* name = pass.pass == Pass::shadow ? "shadow" :
                           pass.pass == Pass::main ? "main" : "pip";
        const auto prefix = "f" + std::to_string(frame.frame) + "-" + name + ".";
        const auto write = [&](const char* attachment, int kind) {
            const auto path = dir / (prefix + attachment);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            if (!out) throw std::runtime_error("cannot open dump file: " + path.string());
            for (const auto& pixel : pass.image.pixels) {
                unsigned char bytes[4];
                if (kind == 0) {
                    for (unsigned i = 0; i < 4; ++i) bytes[i] = pixel.color[i];
                } else {
                    std::uint32_t value;
                    if (kind == 1) value = pixel.id;
                    else std::memcpy(&value, &pixel.depth, sizeof(value));
                    for (unsigned i = 0; i < 4; ++i)
                        bytes[i] = static_cast<unsigned char>((value >> (8 * i)) & 0xffu);
                }
                out.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
            }
            out.close();
            if (!out) throw std::runtime_error("cannot write dump file: " + path.string());
        };
        if (pass.pass != Pass::shadow) { write("color", 0); write("id", 1); }
        write("depth", 2);
    }
}
}
