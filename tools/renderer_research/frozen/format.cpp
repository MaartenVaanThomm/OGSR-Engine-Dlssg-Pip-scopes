#include "format.h"

#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <type_traits>

namespace frozen
{
namespace
{
constexpr size_t limit = size_t{1} << 30;
constexpr unsigned version = 1;
constexpr unsigned char magic[8] = {'F','R','O','Z','E','N','1','1'};

struct Buffer
{
    Bytes bytes;
    size_t pos = 0;
    bool reading = false;

    void raw(void* data, size_t size)
    {
        if (reading)
        {
            if (size > bytes.size() - pos) throw std::runtime_error("truncated frozen capture");
            if (size) std::memcpy(data, bytes.data() + pos, size);
            pos += size;
        }
        else
        {
            if (size > limit - bytes.size()) throw std::runtime_error("frozen capture exceeds limit");
            const auto* p = static_cast<const unsigned char*>(data);
            if (size) bytes.insert(bytes.end(), p, p + size);
        }
    }
    template<class T> void pod(T& value)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        raw(&value, sizeof(value));
    }
    void blob(Bytes& value)
    {
        unsigned long long size = reading ? 0 : value.size();
        pod(size);
        if (size > limit || (reading && size > bytes.size() - pos))
            throw std::runtime_error("invalid frozen blob length");
        if (reading) value.resize(static_cast<size_t>(size));
        raw(value.data(), static_cast<size_t>(size));
    }
    template<class T, class F> void list(std::vector<T>& values, F item)
    {
        unsigned long long count = reading ? 0 : values.size();
        pod(count);
        // Every serialized element occupies at least one byte. Also bound the
        // in-memory vector independently of its serialized size.
        if (count > limit / sizeof(T) || (reading && count > bytes.size() - pos))
            throw std::runtime_error("invalid frozen list length");
        if (reading) values.resize(static_cast<size_t>(count));
        for (auto& value : values) item(value);
    }
};

void texture(Buffer& b, Texture& t)
{
    b.pod(t.desc);
    b.list(t.data, [&](Bytes& v) { b.blob(v); });
}
void stage(Buffer& b, Stage& s)
{
    b.blob(s.code);
    b.list(s.constants, [&](Constant& c) { b.pod(c.slot); b.blob(c.data); });
    b.list(s.resources, [&](Resource& r) { b.pod(r.slot); b.pod(r.view); texture(b, r.texture); });
    b.list(s.samplers, [&](Sampler& s) { b.pod(s.slot); b.pod(s.desc); });
}
void draw(Buffer& b, Draw& d)
{
    b.pod(d.frame); b.pod(d.view); b.pod(d.ordinal); b.pod(d.count); b.pod(d.start); b.pod(d.base);
    b.pod(d.stride); b.pod(d.vbOffset); b.pod(d.ibOffset); b.pod(d.indexFormat); b.pod(d.topology);
    b.blob(d.vb); b.blob(d.ib);
    b.list(d.elements, [&](Element& e) { b.pod(e); });
    stage(b, d.vs); stage(b, d.ps); stage(b, d.gs);
    b.pod(d.raster); b.pod(d.blend); b.raw(d.factor, sizeof(d.factor)); b.pod(d.mask);
    b.pod(d.depth); b.pod(d.reference); b.pod(d.viewport); b.pod(d.scissor);
    b.list(d.targets, [&](Target& t) { b.pod(t.view); texture(b, t.before); texture(b, t.after); });
    b.pod(d.dsv); texture(b, d.depthBefore); texture(b, d.depthAfter);
}
unsigned checksum(const Bytes& data)
{
    unsigned value = 2166136261u;
    for (unsigned char c : data) { value ^= c; value *= 16777619u; }
    return value;
}
using File = std::unique_ptr<FILE, int(*)(FILE*)>;
File open(const wchar_t* path, const wchar_t* mode)
{
    FILE* file = nullptr;
    if (!path || _wfopen_s(&file, path, mode) || !file) throw std::runtime_error("cannot open frozen capture");
    return File(file, &std::fclose);
}
void read_exact(FILE* f, void* p, size_t n)
{
    if (n && std::fread(p, 1, n, f) != n) throw std::runtime_error("truncated frozen capture");
}
void write_exact(FILE* f, const void* p, size_t n)
{
    if (n && std::fwrite(p, 1, n, f) != n) throw std::runtime_error("cannot write frozen capture");
}
}
Draw read(const wchar_t* path)
{
    try
    {
        auto file = open(path, L"rb");
        unsigned char signature[sizeof(magic)]; unsigned fileVersion = 0, hash = 0;
        unsigned long long size = 0;
        read_exact(file.get(), signature, sizeof(signature));
        read_exact(file.get(), &fileVersion, sizeof(fileVersion));
        read_exact(file.get(), &size, sizeof(size));
        read_exact(file.get(), &hash, sizeof(hash));
        if (std::memcmp(signature, magic, sizeof(magic)) || fileVersion != version)
            throw std::runtime_error("unsupported frozen capture format");
        if (size > limit - (sizeof(magic) + sizeof(fileVersion) + sizeof(size) + sizeof(hash)))
            throw std::runtime_error("frozen capture exceeds limit");
        Buffer b; b.reading = true; b.bytes.resize(static_cast<size_t>(size));
        read_exact(file.get(), b.bytes.data(), b.bytes.size());
        if (std::fgetc(file.get()) != EOF || std::ferror(file.get())) throw std::runtime_error("trailing bytes or read error");
        if (checksum(b.bytes) != hash) throw std::runtime_error("frozen capture checksum mismatch");
        Draw result; draw(b, result);
        if (b.pos != b.bytes.size()) throw std::runtime_error("trailing frozen data");
        return result;
    }
    catch (const std::bad_alloc&) { throw std::runtime_error("frozen capture allocation failed"); }
    catch (const std::length_error&) { throw std::runtime_error("invalid frozen capture length"); }
}
void write(const wchar_t* path, const Draw& input)
{
    try
    {
        // The traversal is shared with the reader; it does not modify input on write.
        Buffer b; draw(b, const_cast<Draw&>(input));
        constexpr size_t header = sizeof(magic) + sizeof(unsigned) * 2 + sizeof(unsigned long long);
        if (b.bytes.size() > limit - header) throw std::runtime_error("frozen capture exceeds limit");
        auto file = open(path, L"wb");
        unsigned long long size = b.bytes.size(); unsigned hash = checksum(b.bytes);
        write_exact(file.get(), magic, sizeof(magic)); write_exact(file.get(), &version, sizeof(version));
        write_exact(file.get(), &size, sizeof(size)); write_exact(file.get(), &hash, sizeof(hash));
        write_exact(file.get(), b.bytes.data(), b.bytes.size());
        const int flushResult = std::fflush(file.get());
        const int closeResult = std::fclose(file.release());
        if (flushResult || closeResult) throw std::runtime_error("cannot close frozen capture");
    }
    catch (const std::bad_alloc&) { throw std::runtime_error("frozen capture allocation failed"); }
    catch (const std::length_error&) { throw std::runtime_error("invalid frozen capture length"); }
}
}
