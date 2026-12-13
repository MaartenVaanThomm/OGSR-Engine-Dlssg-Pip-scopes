#include "indirect12.h"

#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
int failures = 0;
void check(bool ok, const char* name)
{
    std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
    if (!ok) ++failures;
}
void expect_throw(const std::string& text, const char* name)
{
    bool threw = false;
    try { frozen::parse_indirect(text); }
    catch (const std::runtime_error&) { threw = true; }
    check(threw, name);
}
std::string valid_file()
{
    return "R5SLOTS 1 893 2\n"
        "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
        "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
        "5 11 1 2 3 4 5 6\n"
        "6 12 -1 -2 -3 1 2 3\n";
}
}

int main()
{
    try
    {
        auto file = frozen::parse_indirect(valid_file());
        check(file.frame == 893 && file.rows.size() == 2, "parse valid manifest");
        check(file.rows[0].ordinal == 5 && file.rows[0].leaf == 11, "parse first row ids");
        check(file.rows[0].boxMin[0] == 1 && file.rows[0].boxMax[2] == 6, "parse first row bounds");
        check(file.rows[1].ordinal == 6 && file.rows[1].boxMin[0] == -1, "parse second row");
        check(file.view[0] == 1 && file.proj[15] == 1, "parse matrices");
        std::string crlf;
        for (char c : valid_file()) { if (c == '\n') crlf += "\r\n"; else crlf += c; }
        check(frozen::parse_indirect(crlf).rows.size() == 2, "parse CRLF manifest");
        auto rows = frozen::match_indirect(file, 893, {5u, 6u});
        check(rows.size() == 2 && rows[0] == 0 && rows[1] == 1, "match ordinals");
        bool frameThrow = false;
        try { frozen::match_indirect(file, 1007, {5u, 6u}); }
        catch (const std::runtime_error&) { frameThrow = true; }
        check(frameThrow, "match rejects frame mismatch");
        bool missingThrow = false;
        try { frozen::match_indirect(file, 893, {5u}); }
        catch (const std::runtime_error&) { missingThrow = true; }
        check(missingThrow, "match rejects missing ordinal");

        expect_throw("R5SLOTS 2 893 2\n", "reject bad version");
        expect_throw("R5SLOT 1 893 2\n", "reject bad magic");
        expect_throw("R5SLOTS 1 893\n", "reject short header");
        expect_throw("R5SLOTS 1 893 0\n", "reject zero count");
        expect_throw("R5SLOTS 1 893 9\n", "reject large count");
        expect_throw("R5SLOTS 1 893 2\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5 11 1 2 3 4 5 6\n",
            "reject count mismatch");
        expect_throw(valid_file() + "junk\n", "reject trailing junk");
        expect_throw("R5SLOTS 1 893 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5 11 1 2 3 4 5 6",
            "reject missing trailing newline");
        expect_throw("R5SLOTS 1 893 2\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5 11 1 2 3 4 5 6\n"
            "6 12 -1 -2 -3 1 2 3\n",
            "reject blank line");
        expect_throw("R5SLOTS 1 893 2\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5 11 1 2 3 4 5 6\n"
            "7 12 -1 -2 -3 1 2 3\n",
            "reject non-contiguous ordinals");
        expect_throw("R5SLOTS 1 893 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5 0 1 2 3 4 5 6\n",
            "reject zero leaf");
        expect_throw("R5SLOTS 1 893 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5 11 4 2 3 1 5 6\n",
            "reject unordered bounds");
        expect_throw("R5SLOTS 1 893 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5 11 nan 2 3 4 5 6\n",
            "reject nan bound");
        expect_throw("R5SLOTS 1 893 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5 11 1e999 2 3 4 5 6\n",
            "reject infinite bound");
        expect_throw("R5SLOTS 1 893 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "0x1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5 11 1 2 3 4 5 6\n",
            "reject hex view value");
        expect_throw("R5SLOTS 1 893 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5  11 1 2 3 4 5 6\n",
            "reject empty field");
        expect_throw("R5SLOTS 1 893 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 1 1\n"
            "1 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1\n"
            "5\t11 1 2 3 4 5 6\n",
            "reject tab separator");

        frozen::IndirectExpect e0, e1;
        e0.ordinal = 5; e0.leaf = 11; e0.indexCount = 120; e0.instanceCount = 1;
        e0.startIndex = 36; e0.baseVertex = 4; e0.startInstance = 0;
        e1.ordinal = 6; e1.leaf = 12; e1.indexCount = 60; e1.instanceCount = 1;
        e1.startIndex = 12; e1.baseVertex = -8; e1.startInstance = 0;
        std::vector<frozen::IndirectExpect> expect{e0, e1};
        auto pack = [&](std::uint32_t visible, std::uint32_t id0, std::uint32_t count0) {
            unsigned char bytes[2 * frozen::kIndirectOutStride] = {};
            std::uint32_t a0[] = {count0, 1, 36, 4, 0};
            std::memcpy(bytes, a0, sizeof(a0));
            std::memcpy(bytes + 20, &visible, 4);
            std::memcpy(bytes + 24, &id0, 4);
            std::uint32_t a1[] = {60, 1, 12, std::uint32_t(-8), 0};
            std::memcpy(bytes + 28, a1, sizeof(a1));
            std::uint32_t one = 1, id1 = 12;
            std::memcpy(bytes + 48, &one, 4);
            std::memcpy(bytes + 52, &id1, 4);
            return std::string(reinterpret_cast<char*>(bytes), sizeof(bytes));
        };
        bool ok = true;
        try { frozen::check_indirect_rows(expect,
            reinterpret_cast<const unsigned char*>(pack(1, 11, 120).data()),
            2 * frozen::kIndirectOutStride); }
        catch (const std::runtime_error&) { ok = false; }
        check(ok, "validate matching rows");
        auto expect_fail = [&](const std::string& blob, std::size_t size, const char* name) {
            bool threw = false;
            try { frozen::check_indirect_rows(expect,
                reinterpret_cast<const unsigned char*>(blob.data()), size); }
            catch (const std::runtime_error&) { threw = true; }
            check(threw, name);
        };
        expect_fail(pack(1, 0xFFFFFFFFu, 120), 2 * frozen::kIndirectOutStride, "reject surviving sentinel");
        expect_fail(pack(0, 11, 120), 2 * frozen::kIndirectOutStride, "reject culled row");
        expect_fail(pack(1, 11, 119), 2 * frozen::kIndirectOutStride, "reject wrong index count");
        expect_fail(pack(1, 11, 120), frozen::kIndirectOutStride, "reject short read-back");

        auto blob = frozen::compile_indirect_cull();
        check(blob && blob->GetBufferSize() != 0, "compile cull kernel");
    }
    catch (const std::exception& e)
    {
        std::cout << "FAIL probe threw: " << e.what() << '\n';
        return 1;
    }
    std::cout << (failures ? "PROBE FAILED" : "PROBE PASSED") << '\n';
    return failures ? 1 : 0;
}
