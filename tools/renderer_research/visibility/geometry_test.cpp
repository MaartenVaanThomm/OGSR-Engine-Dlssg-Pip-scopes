// CPU-only regression test for visibility::read. Standalone main, no GPU.
#include "geometry.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void append_u32(std::vector<char>& blob, std::uint32_t value) {
    blob.push_back(static_cast<char>(value & 0xFF));
    blob.push_back(static_cast<char>((value >> 8) & 0xFF));
    blob.push_back(static_cast<char>((value >> 16) & 0xFF));
    blob.push_back(static_cast<char>((value >> 24) & 0xFF));
}

void append_f32(std::vector<char>& blob, float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    append_u32(blob, bits);
}

void append_matrix(std::vector<char>& blob, float diagonal) {
    for (int i = 0; i < 16; ++i)
        append_f32(blob, i % 5 == 0 ? diagonal : 0.0f);
}

void append_row(std::vector<char>& blob, std::uint32_t id, const float bounds[6]) {
    append_u32(blob, id);
    for (int i = 0; i < 6; ++i)
        append_f32(blob, bounds[i]);
}

std::vector<char> make_valid(std::uint32_t frame = 42) {
    std::vector<char> blob;
    blob.insert(blob.end(), {'R', '5', 'V', 'S'});
    append_u32(blob, 1);     // version
    append_u32(blob, frame); // frame
    append_u32(blob, 3);     // leaf count
    append_matrix(blob, 1.0f); // PiP view
    append_matrix(blob, 2.0f); // PiP projection
    append_matrix(blob, 3.0f); // main view
    append_matrix(blob, 4.0f); // main projection
    const float a[6] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
    const float b[6] = {-2.0f, -1.0f, 0.0f, 0.5f, 1.5f, 2.5f};
    const float c[6] = {10.0f, 10.0f, 10.0f, 11.0f, 12.0f, 13.0f};
    append_row(blob, 1, a);
    append_row(blob, 2, b);
    append_row(blob, 5, c);
    return blob;
}

// Unique temp path per test process/run; removed on destruction.
class TempFile {
public:
    TempFile() {
        static std::atomic<unsigned> counter{0};
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0;; ++attempt) {
            path_ = std::filesystem::temp_directory_path() /
                    ("visibility_geometry_test_" + std::to_string(now) + "_" +
                     std::to_string(counter.fetch_add(1)) + "_" +
                     std::to_string(attempt) + ".bin");
            if (!std::filesystem::exists(path_))
                return;
        }
    }
    ~TempFile() {
        try {
            std::error_code ec;
            std::filesystem::remove(path_, ec);
        } catch (...) {
        }
    }
    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

void write_blob(const std::filesystem::path& path, const std::vector<char>& blob) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        throw std::runtime_error("cannot write temp file");
    out.write(blob.data(), static_cast<std::streamsize>(blob.size()));
    out.close();
    if (!out)
        throw std::runtime_error("cannot flush temp file");
}

void require(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(std::string("check failed: ") + message);
}

void rejects(const std::vector<char>& blob, const char* label) {
    TempFile temp;
    write_blob(temp.path(), blob);
    try {
        visibility::read(temp.path());
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error(std::string("accepted ") + label);
}

void test_valid_round_trip() {
    TempFile temp;
    write_blob(temp.path(), make_valid(42));
    const visibility::Geometry geometry = visibility::read(temp.path());
    require(geometry.frame == 42, "frame");
    require(geometry.leaves.size() == 3, "leaf count");
    for (int m = 0; m < 4; ++m)
        for (int i = 0; i < 16; ++i) {
            const float want = i % 5 == 0 ? static_cast<float>(m + 1) : 0.0f;
            require(geometry.matrices[m][i] == want, "matrix value");
        }
    const std::uint32_t ids[3] = {1, 2, 5};
    for (int n = 0; n < 3; ++n)
        require(geometry.leaves[static_cast<std::size_t>(n)].id == ids[n], "leaf order");
    require(geometry.leaves[1].bounds[0] == -2.0f && geometry.leaves[1].bounds[3] == 0.5f,
            "leaf bounds");
}

void test_rejections() {
    rejects({}, "empty file");
    rejects(std::vector<char>{'R', '5'}, "short header");
    { // Bad magic.
        auto blob = make_valid();
        blob[0] = 'X';
        rejects(blob, "magic");
    }
    { // Bad version.
        auto blob = make_valid();
        blob[4] = 2;
        rejects(blob, "version");
    }
    for (std::uint32_t count : {0u, 65536u, 100000u}) { // Count range.
        auto blob = make_valid();
        std::vector<char> header(blob.begin(), blob.begin() + 16);
        header[12] = static_cast<char>(count & 0xFF);
        header[13] = static_cast<char>((count >> 8) & 0xFF);
        header[14] = static_cast<char>((count >> 16) & 0xFF);
        header[15] = static_cast<char>((count >> 24) & 0xFF);
        rejects(header, "leaf count");
    }
    { // Single leaf is the minimum valid population.
        auto blob = make_valid();
        std::vector<char> single(blob.begin(), blob.begin() + 272 + 28);
        single[12] = 1;
        single[13] = single[14] = single[15] = 0;
        TempFile temp;
        write_blob(temp.path(), single);
        const visibility::Geometry geometry = visibility::read(temp.path());
        require(geometry.leaves.size() == 1 && geometry.leaves[0].id == 1, "single leaf");
    }
    { // Truncated, missing row, extra byte.
        const auto blob = make_valid();
        rejects(std::vector<char>(blob.begin(), blob.end() - 1), "truncation");
        rejects(std::vector<char>(blob.begin(), blob.end() - 28), "missing row");
        auto extra = blob;
        extra.push_back(0);
        rejects(extra, "extra data");
    }
    { // Reject zero and duplicate IDs, preserve first-seen order.
        auto blob = make_valid();
        blob[272] = 0; // First row ID 1 -> 0.
        rejects(blob, "zero ID");
    }
    {
        auto blob = make_valid();
        std::memcpy(&blob[272 + 28], &blob[272], 4); // Second row ID 2 -> 1.
        rejects(blob, "duplicate ID");
    }
    {
        auto blob = make_valid();
        blob[272] = 7;
        TempFile temp;
        write_blob(temp.path(), blob);
        const auto geometry = visibility::read(temp.path());
        require(geometry.leaves[0].id == 7 && geometry.leaves[1].id == 2, "first-seen order");
        blob[272 + 56] = 7;
        rejects(blob, "nonadjacent duplicate");
    }
    { // Nonfinite bound.
        auto blob = make_valid();
        const float nan = std::numeric_limits<float>::quiet_NaN();
        std::uint32_t bits = 0;
        std::memcpy(&bits, &nan, sizeof bits);
        blob[272 + 4] = static_cast<char>(bits & 0xFF);
        blob[272 + 5] = static_cast<char>((bits >> 8) & 0xFF);
        blob[272 + 6] = static_cast<char>((bits >> 16) & 0xFF);
        blob[272 + 7] = static_cast<char>((bits >> 24) & 0xFF);
        rejects(blob, "nonfinite bound");
    }
    {
        auto blob = make_valid();
        const float inf = std::numeric_limits<float>::infinity();
        std::uint32_t bits = 0;
        std::memcpy(&bits, &inf, sizeof bits);
        blob[16] = static_cast<char>(bits & 0xFF); // First matrix value.
        blob[17] = static_cast<char>((bits >> 8) & 0xFF);
        blob[18] = static_cast<char>((bits >> 16) & 0xFF);
        blob[19] = static_cast<char>((bits >> 24) & 0xFF);
        rejects(blob, "nonfinite matrix");
    }
    {
        auto blob = make_valid(); // min X 0 -> 2 exceeds max X 1.
        blob[272 + 4] = 0x00;
        blob[272 + 5] = 0x00;
        blob[272 + 6] = 0x00;
        blob[272 + 7] = 0x40;
        rejects(blob, "unordered bounds");
    }
    { // Missing file.
        TempFile temp; // Never written.
        try {
            visibility::read(temp.path());
        } catch (const std::runtime_error&) {
            return;
        }
        throw std::runtime_error("accepted missing file");
    }
}

} // namespace

int main() {
    try {
        test_valid_round_trip();
        test_rejections();
    } catch (const std::exception& e) {
        std::cerr << "visibility geometry test failed: " << e.what() << '\n';
        return 1;
    }
    std::cout << "visibility geometry tests passed\n";
    return 0;
}
