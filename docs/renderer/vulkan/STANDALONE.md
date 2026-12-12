# First standalone Vulkan runs

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

Probe and fixture sources at 7abfda0f9. Windows 11, x64 Release, VS 2022 MSVC 19.44.35230, Vulkan SDK 1.4.363.0. No game launch. The [fixture hash and pixel rules](CONTRACT.md) are unchanged. The three shared CPU suites also passed with RESEARCH_VULKAN off.

## Reproduction

Build outside the lock from the repository root in PowerShell 7. Use the R4 output of the [offline sweep](SHADERS.md).

~~~powershell
$b = 'D:/Build/OGSR-vulkan-research/standalone'
cmake -S tools/renderer_research -B $b -G 'Visual Studio 17 2022' -A x64 -DRESEARCH_VULKAN=ON
cmake --build $b --config Release --target vulkan_depth reference11_replay reference11_faults nativevk_fixture
~~~

Both live blocks used the shared wrapper, checked for existing graphics processes and waited synchronously through cleanup. The first covered depth and reference11, the second the indexed fixture. Combined reproduction follows.

~~~powershell
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner 'OGSR Vulkan / standalone' -WaitSeconds 600 -Run {
    $jobs = 'xrEngine','vulkan_depth','nativevk_fixture','reference11_replay','reference11_faults','PresentMon','RenderDocCmd','replay11','replay12','native12_replay','vulkaninfo'
    if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Existing graphics process' }
    $previous = $env:VK_LAYER_VALIDATE_SYNC
    Push-Location 'D:/Build/OGSR-vulkan-research/shaders/run-20261212-b/r4/2018'
    try {
        $env:VK_LAYER_VALIDATE_SYNC = '1'
        & "$b/Release/vulkan_depth.exe"
        if ($LASTEXITCODE) { throw 'depth failed' }
    } finally { Pop-Location; $env:VK_LAYER_VALIDATE_SYNC = $previous }
    ctest --test-dir $b -C Release -R '^reference11_' -j 1 --output-on-failure
    if ($LASTEXITCODE) { throw 'reference failed' }
    & "$b/nativevk/Release/nativevk_fixture.exe" --fixture tools/renderer_research/fixture/example.fixture --repeat 8
    if ($LASTEXITCODE) { throw 'indexed fixture failed' }
    if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Check remaining processes' }
}
~~~

## Results

The [unchanged probe](../../../tools/vulkan_research/depth.cpp) requires Vulkan 1.3, geometry shaders and dynamic rendering. Reflected set 0 bindings for VS, GS and PS were 0, 772 and 1028. The GS and PS PiP parameters were at offsets 144 and 0. With Khronos validation and sync requested, the RTX 3090 (617.42) and integrated Radeon (2.0.353) each wrote 1024, 1024, 0, 0, 984 and 0 pixels across the six cases. All 12,288 depth/stencil pairs matched, with zero validation errors. The three queried external D3D texture/resource formats required dedicated imports on both devices. Both reported importable D3D12 timeline fences. No interoperability transfer was attempted.

Debug WARP passed 5/5, including eight reference repetitions and all four [fault assertions](../../../tools/renderer_research/reference11/assert_fault.cmake). The [indexed Vulkan fixture](../../../tools/renderer_research/nativevk/) explicitly enabled synchronization validation. On the RTX 3090 it completed eight repetitions of two frames, 48 indexed passes and 48 unsupported-material skips on one graphics queue. The shared CPU oracle accepted all readbacks and main color survived PiP. No validation diagnostics appeared. This covers the positive path only. Direct cross-backend readback comparison, deliberate Vulkan faults and in-flight descriptor/upload retirement remain open. No performance inference.

| Binary | SHA-256 |
| --- | --- |
| vulkan_depth | cdb4c09b86615e27053ab48c20d8e88d8754bebc54e84b289f8310e5d1079b26 |
| reference11_replay | f84251858b5baf61a1942b2beec0ede551c54dad3a761f2e73de488624534186 |
| reference11_faults | b1e2fcd9c623d23b59792fe6b06b44273526c369f47ddedeed81954c84c55362 |
| nativevk_fixture | dcb5ef3b8f203aaf4989dd14a83f2e2b848c78189a56d97a2695f101b3cbb055 |
