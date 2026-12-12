#pragma once
#include "velocity.h"
#include <algorithm>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace frozen {
// One bounded buffer per output; the file is finalized before numerical gates run.
class ColourDump {
    HANDLE file_ = INVALID_HANDLE_VALUE;
    std::array<unsigned char, 65536> buffer_{};
    size_t used_ = 0;
    inline static size_t next_ = 0;
    void flush() {
        if (!used_) return;
        DWORD written = 0;
        if (!WriteFile(file_, buffer_.data(), static_cast<DWORD>(used_), &written, nullptr) || written != used_)
            throw std::runtime_error("colour dump write failed");
        used_ = 0;
    }
public:
    explicit ColourDump(bool enabled) {
        if (!enabled) return;
        const DWORD length = GetEnvironmentVariableW(L"OGSR_COLOUR_DUMP_BASE", nullptr, 0);
        if (!length) {
            if (GetLastError() == ERROR_ENVVAR_NOT_FOUND) return;
            throw std::runtime_error("invalid OGSR_COLOUR_DUMP_BASE");
        }
        std::wstring base(length, L'\0');
        const DWORD copied = GetEnvironmentVariableW(L"OGSR_COLOUR_DUMP_BASE", base.data(), length);
        if (!copied || copied >= length) throw std::runtime_error("invalid OGSR_COLOUR_DUMP_BASE");
        base.resize(copied);
        if (!std::filesystem::path(base).is_absolute()) throw std::runtime_error("OGSR_COLOUR_DUMP_BASE must be absolute");
        const auto path = base + L"." + std::to_wstring(next_++) + L".bin";
        file_ = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) throw std::runtime_error("cannot create colour dump (file may already exist)");
    }
    ColourDump(const ColourDump&) = delete;
    ColourDump& operator=(const ColourDump&) = delete;
    ~ColourDump() { if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_); }
    void add(const unsigned char* actual, const unsigned char* expected) {
        if (file_ == INVALID_HANDLE_VALUE) return;
        std::memcpy(buffer_.data() + used_, actual, 8);
        std::memcpy(buffer_.data() + used_ + 8, expected, 8);
        used_ += 16;
        if (used_ == buffer_.size()) flush();
    }
    void finish() {
        if (file_ == INVALID_HANDLE_VALUE) return;
        flush();
        const BOOL ok = CloseHandle(file_);
        file_ = INVALID_HANDLE_VALUE;
        if (!ok) throw std::runtime_error("colour dump close failed");
    }
};
struct ColourChannel {
    size_t nonfinite{}, maxUlp{}, subresource{}, x{}, y{};
    double maxAbs{}, sumSquares{}, actual{}, expected{};
    bool hasWorst{};
};
struct ColourStats {
    size_t pixels{}, differing{}, unchangedMismatch{}, outsideScissorMismatch{};
    ColourChannel channel[4]{};
    void add(const unsigned char* actual, const unsigned char* expected, const unsigned char* before,
        size_t subresource, size_t x, size_t y, bool inside = true) {
        ++pixels;
        const bool different = std::memcmp(actual, expected, 8) != 0;
        differing += different;
        outsideScissorMismatch += different && !inside;
        unchangedMismatch += different && std::memcmp(before, expected, 8) == 0;
        for (size_t c = 0; c < 4; ++c) {
            auto& s = channel[c];
            const uint16_t a = halfBits(actual + c * 2), e = halfBits(expected + c * 2);
            const double av = halfValue(a), ev = halfValue(e);
            const bool finite = std::isfinite(av) && std::isfinite(ev);
            s.nonfinite += !finite;
            const double error = finite ? std::abs(av - ev) : std::numeric_limits<double>::infinity();
            s.sumSquares += error * error;
            if (!s.hasWorst || error > s.maxAbs) {
                s.hasWorst = true; s.maxAbs = error; s.subresource = subresource; s.x = x; s.y = y;
                s.actual = av; s.expected = ev;
            }
            if (finite) {
                const auto ordered = [](uint16_t bits) -> int {
                    return bits & 0x8000 ? 0x8000 - int(bits & 0x7fff) : 0x8000 + int(bits);
                };
                s.maxUlp = (std::max)(s.maxUlp, size_t(std::abs(ordered(a) - ordered(e))));
            }
        }
    }
    bool accepted() const {
        constexpr size_t sampleCount = 2560u * 1440u;
        if (pixels != sampleCount || outsideScissorMismatch) return false;
        for (const auto& s : channel) {
            if (s.nonfinite || !std::isfinite(s.maxAbs) || !std::isfinite(s.sumSquares) ||
                s.maxAbs > 1.0 / 512.0 || s.maxUlp > 8 ||
                s.sumSquares > double(sampleCount) / (65536.0 * 65536.0)) return false;
        }
        return true;
    }
    void print() const {
        std::cout << "  colour pixels=" << pixels << " differing=" << differing
            << " unchanged-pixel-mismatches=" << unchangedMismatch
            << " outside-scissor-mismatches=" << outsideScissorMismatch << '\n';
        const char* names[] = {"R", "G", "B", "A"};
        std::cout << std::scientific << std::setprecision(17);
        for (size_t c = 0; c < 4; ++c) {
            const auto& s = channel[c];
            std::cout << "  " << names[c] << " nonfinite=" << s.nonfinite << " max-abs=" << s.maxAbs
                << " RMS=" << (pixels ? std::sqrt(s.sumSquares / pixels) : 0.0)
                << " max-half-ULP=" << s.maxUlp;
            if (s.hasWorst) std::cout << " worst subresource=" << s.subresource << " (" << s.x << ", " << s.y
                << ") actual=" << s.actual << " expected=" << s.expected;
            std::cout << '\n';
        }
        std::cout << std::defaultfloat;
    }
};
}
