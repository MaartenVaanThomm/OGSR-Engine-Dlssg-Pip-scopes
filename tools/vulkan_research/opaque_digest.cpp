#include "../renderer_research/frozen/format.h"
#include <wincrypt.h>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
void digest(const std::string& label, const frozen::Bytes& data)
{
    BYTE hash[32];
    DWORD size = sizeof(hash);
    if (data.empty() || data.size() > MAXDWORD ||
        !CryptHashCertificate2(L"SHA256", 0, nullptr, data.data(), static_cast<DWORD>(data.size()), hash, &size) ||
        size != sizeof(hash))
        throw std::runtime_error("Cannot hash " + label);
    std::cout << label << ' ' << std::dec << data.size() << ' ' << std::hex << std::setfill('0');
    for (BYTE byte : hash)
        std::cout << std::setw(2) << unsigned(byte);
    std::cout << '\n';
}

void texture(const std::string& label, const frozen::Texture& t)
{
    if (t.data.size() != 1 || t.desc.MipLevels != 1 || t.desc.ArraySize != 1 || t.desc.SampleDesc.Count != 1)
        throw std::runtime_error("Expected a single attachment subresource");
    digest(label + "/" + std::to_string(t.desc.Format) + "/" + std::to_string(t.desc.Width) + "x" +
               std::to_string(t.desc.Height), t.data.front());
}
}

int wmain(int argc, wchar_t** argv)
{
    const bool linked = argc == 3 && std::wstring(argv[2]) == L"--linked";
    const bool shadow = argc == 3 && std::wstring(argv[2]) == L"--shadow";
    if (!linked && !shadow && argc != 2)
        return 2;
    try
    {
        const auto draw = frozen::read(argv[1]);
        digest("vs", draw.vs.code);
        if (linked && !draw.gs.code.empty()) digest("gs", draw.gs.code);
        digest("ps", draw.ps.code);
        if (linked ? draw.targets.size() != 1 : (!draw.gs.code.empty() || draw.targets.size() != (shadow ? 0u : 4u)))
            throw std::runtime_error("Unexpected draw profile");
        if (shadow) {
            std::cout << std::dec << "sun " << draw.frame << " " << draw.view << " " << draw.ordinal << " " << draw.base << " "
                      << draw.start << " " << draw.count << "\nstride " << draw.stride << " raster " << draw.raster.CullMode
                      << " clip " << draw.raster.DepthClipEnable << " bias " << draw.raster.DepthBias << " "
                      << draw.raster.SlopeScaledDepthBias << " depth " << draw.depth.DepthFunc << " mask " << draw.mask << "\n";
            for (const auto& e : draw.elements)
                std::cout << e.name << " " << e.format << " " << e.offset << "\n";
            for (const auto& c : draw.vs.constants) digest("b" + std::to_string(c.slot), c.data);
        }
        for (size_t i = 0; i < draw.targets.size(); ++i)
        {
            const auto name = "rt" + std::to_string(i);
            texture(name + "-before", draw.targets[i].before);
            texture(name + "-after", draw.targets[i].after);
        }
        if (!linked || !draw.depthBefore.data.empty() || !draw.depthAfter.data.empty())
        {
            texture("depth-before", draw.depthBefore);
            texture("depth-after", draw.depthAfter);
        }
        return std::cout ? 0 : 1;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
