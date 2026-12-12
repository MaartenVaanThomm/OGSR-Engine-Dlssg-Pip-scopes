#pragma once

// R4 freeze metadata, authored by OpenAI gpt-6.1-terra.
// Enabled only by the exact -r4_freeze argument. Data is owned by the D3D11
// object and remains available until it is released; getters return copies.
#include <d3d11.h>
#include <shellapi.h>
#include <cstring>
#include <cwchar>
#include <limits>
#include <vector>

namespace frozen
{
struct Element
{
    char name[64];
    UINT semanticIndex, format, slot, offset, classification, step;
};

inline constexpr GUID shader_key = {0x90487563, 0x9871, 0x48a8, {0x98, 0x9a, 0xb9, 0x1e, 0x2d, 0xa2, 0x9d, 0x11}};
// Only for the lens age probe. The live shader owns its unused peer.
inline constexpr GUID peer_key = {0x90487563, 0x9871, 0x48a8, {0x98, 0x9a, 0xb9, 0x1e, 0x2d, 0xa2, 0x9d, 0x12}};
inline constexpr GUID layout_key = {0xb7c215a2, 0x3a47, 0x457e, {0xa8, 0x57, 0xc3, 0x83, 0x94, 0xd5, 0x86, 0xf2}};

inline bool enabled()
{
    static const bool value = [] {
        int argc = 0;
        auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        bool found = false;
        if (argv)
        {
            for (int i = 1; i < argc; ++i)
                if (std::wcscmp(argv[i], L"-r4_freeze") == 0)
                    found = true;
            LocalFree(argv);
        }
        return found;
    }();
    return value;
}

inline bool save_shader(ID3D11DeviceChild* object, const void* bytes, UINT size)
{
    return object && bytes && size && SUCCEEDED(object->SetPrivateData(shader_key, size, bytes));
}

inline bool save_layout(ID3D11InputLayout* object, const D3D11_INPUT_ELEMENT_DESC* desc, UINT count)
{
    if (!object || !desc || !count || count > (std::numeric_limits<UINT>::max)() / sizeof(Element))
        return false;
    std::vector<Element> elements(count);
    for (UINT i = 0; i < count; ++i)
    {
        if (!desc[i].SemanticName)
            return false;
        const size_t length = std::strlen(desc[i].SemanticName);
        if (length >= sizeof(elements[i].name))
            return false;
        std::memcpy(elements[i].name, desc[i].SemanticName, length + 1);
        elements[i].semanticIndex = desc[i].SemanticIndex;
        elements[i].format = static_cast<UINT>(desc[i].Format);
        elements[i].slot = desc[i].InputSlot;
        elements[i].offset = desc[i].AlignedByteOffset;
        elements[i].classification = static_cast<UINT>(desc[i].InputSlotClass);
        elements[i].step = desc[i].InstanceDataStepRate;
    }
    return SUCCEEDED(object->SetPrivateData(layout_key, static_cast<UINT>(elements.size() * sizeof(Element)), elements.data()));
}

inline bool shader(ID3D11DeviceChild* object, std::vector<unsigned char>& out)
{
    out.clear();
    UINT size = 0;
    if (!object || FAILED(object->GetPrivateData(shader_key, &size, nullptr)) || !size)
        return false;
    out.resize(size);
    if (FAILED(object->GetPrivateData(shader_key, &size, out.data())) || size != out.size())
    {
        out.clear();
        return false;
    }
    return true;
}

inline bool layout(ID3D11InputLayout* object, std::vector<Element>& out)
{
    out.clear();
    UINT size = 0;
    if (!object || FAILED(object->GetPrivateData(layout_key, &size, nullptr)) || !size || size % sizeof(Element))
        return false;
    out.resize(size / sizeof(Element));
    if (FAILED(object->GetPrivateData(layout_key, &size, out.data())) || size != out.size() * sizeof(Element))
    {
        out.clear();
        return false;
    }
    for (const auto& element : out)
        if (!std::memchr(element.name, '\0', sizeof(element.name)))
        {
            out.clear();
            return false;
        }
    return true;
}
}
