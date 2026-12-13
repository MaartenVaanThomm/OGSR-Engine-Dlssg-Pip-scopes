/* Read-only capability census for OGSR issue #7. Windows x64, Vulkan 1.2+ devices.
   Compare the LUIDs within a single run. No surfaces, game DLLs or draw calls. */
#include <windows.h>
#include <dxgi1_6.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;

static void id(const void* ptr)
{
    const auto* bytes = static_cast<const unsigned char*>(ptr);
    for (size_t i = 0; i < sizeof(LUID); ++i)
        printf("%02x", bytes[i]);
}

static void directx()
{
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
    {
        puts("DXGI unavailable");
        return;
    }
    for (UINT i = 0;; ++i)
    {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, &adapter)))
            break;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
            continue;
        printf("DX12 %ls ", desc.Description);
        id(&desc.AdapterLuid);
        ComPtr<ID3D12Device> d;
        if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d))))
        {
            puts(" unavailable");
            continue;
        }
        D3D12_FEATURE_DATA_D3D12_OPTIONS base{};
        D3D12_FEATURE_DATA_D3D12_OPTIONS3 views{};
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 rt{};
        D3D12_FEATURE_DATA_D3D12_OPTIONS6 rates{};
        D3D12_FEATURE_DATA_D3D12_OPTIONS7 mesh{};
        D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_6};
        if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm))))
            printf(" SM(capped)=0x%x", sm.HighestShaderModel);
        if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &base, sizeof(base))))
            printf(" binding=%d", base.ResourceBindingTier);
        if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS3, &views, sizeof(views))))
            printf(" views=%d", views.ViewInstancingTier);
        if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &rt, sizeof(rt))))
            printf(" DXR=%d", rt.RaytracingTier);
        if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &rates, sizeof(rates))))
            printf(" VRS=%d tile=%u", rates.VariableShadingRateTier, rates.ShadingRateImageTileSize);
        if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &mesh, sizeof(mesh))))
            printf(" mesh=%d feedback=%d", mesh.MeshShaderTier, mesh.SamplerFeedbackTier);
        puts("");
    }
}

static void vulkan(VkPhysicalDevice gpu)
{
    VkPhysicalDeviceIDProperties ids{};
    ids.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
    VkPhysicalDeviceProperties2 p{};
    p.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    p.pNext = &ids;
    vkGetPhysicalDeviceProperties2(gpu, &p);
    printf("VK %s ", p.properties.deviceName);
    if (ids.deviceLUIDValid)
        id(ids.deviceLUID);
    const auto v = p.properties.apiVersion;
    printf(" %u.%u.%u driver=0x%x", VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v),
           VK_API_VERSION_PATCH(v), p.properties.driverVersion);
    if (v < VK_API_VERSION_1_2)
    {
        puts(" skipped");
        return;
    }
    uint32_t n = 0;
    if (vkEnumerateDeviceExtensionProperties(gpu, nullptr, &n, nullptr) != VK_SUCCESS)
    {
        puts(" extension query failed");
        return;
    }
    std::vector<VkExtensionProperties> exts(n);
    if (vkEnumerateDeviceExtensionProperties(gpu, nullptr, &n, exts.data()) != VK_SUCCESS)
    {
        puts(" extension enumeration failed");
        return;
    }
    VkPhysicalDeviceFeatures2 f{};
    f.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    VkPhysicalDeviceVulkan11Features a{};
    VkPhysicalDeviceVulkan12Features b{};
    VkPhysicalDeviceDescriptorHeapFeaturesEXT heap{};
    VkPhysicalDeviceMeshShaderFeaturesEXT mesh{};
    VkPhysicalDeviceRayQueryFeaturesKHR ray{};
    VkPhysicalDeviceFragmentShadingRateFeaturesKHR rate{};
    VkPhysicalDeviceDeviceGeneratedCommandsFeaturesEXT dgc{};
    auto add = [&](auto& item, VkStructureType type, const char* ext = nullptr) {
        bool advertised = !ext;
        for (auto& e : exts)
            if (ext && strcmp(ext, e.extensionName) == 0)
                advertised = true;
        if (advertised)
        {
            item.sType = type;
            item.pNext = f.pNext;
            f.pNext = &item;
        }
    };
    add(a, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES);
    add(b, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES);
    add(heap, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_FEATURES_EXT, VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME);
    add(mesh, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT, VK_EXT_MESH_SHADER_EXTENSION_NAME);
    add(ray, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, VK_KHR_RAY_QUERY_EXTENSION_NAME);
    add(rate, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR, VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME);
    add(dgc, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEVICE_GENERATED_COMMANDS_FEATURES_EXT, VK_EXT_DEVICE_GENERATED_COMMANDS_EXTENSION_NAME);
    vkGetPhysicalDeviceFeatures2(gpu, &f);
    printf(" multi=%u count=%u max=%u firstInstance=%u drawParams=%u runtimeArray=%u sampledNonUniform=%u"
           " sampledUpdateAfterBind=%u views=%u GSviews=%u tessViews=%u mesh=%u rayQuery=%u attachmentRate=%u EXTdgc=%u EXTheap=%u\n",
           f.features.multiDrawIndirect, b.drawIndirectCount, p.properties.limits.maxDrawIndirectCount,
           f.features.drawIndirectFirstInstance, a.shaderDrawParameters, b.runtimeDescriptorArray,
           b.shaderSampledImageArrayNonUniformIndexing, b.descriptorBindingSampledImageUpdateAfterBind,
           a.multiview, a.multiviewGeometryShader, a.multiviewTessellationShader, mesh.meshShader,
           ray.rayQuery, rate.attachmentFragmentShadingRate, dgc.deviceGeneratedCommands, heap.descriptorHeap);
}

int main()
{
    directx();
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;
    VkInstance instance{};
    if (vkCreateInstance(&ci, nullptr, &instance) != VK_SUCCESS)
        return 1;
    uint32_t n = 0;
    bool ok = vkEnumeratePhysicalDevices(instance, &n, nullptr) == VK_SUCCESS && n;
    std::vector<VkPhysicalDevice> devices(n);
    if (ok)
        ok = vkEnumeratePhysicalDevices(instance, &n, devices.data()) == VK_SUCCESS;
    if (ok)
        for (uint32_t i = 0; i < n; ++i)
            vulkan(devices[i]);
    vkDestroyInstance(instance, nullptr);
    return ok ? 0 : 1;
}
