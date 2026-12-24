#requires -Version 7.0
# GPT-6.3 Astra (Codex)
# Interactive launch from the private Vulkan install. Press Escape to exit.
$ErrorActionPreference='Stop'
$bin='D:/Gry/OGSR-GA-vulkan-research/bin_x64'
$exe="$bin/xrEngine-vulkan-yard.exe"
$dll="$bin/renderer_r5_vk.dll"
$src="D:/Build/OGSR-vulkan-research/engine/bin_x64/xrEngine.exe"
$lib="D:/Build/OGSR-vulkan-research/standalone/nativevk/yard/Release/renderer_r5_vk.dll"
if([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($lib)).Contains('r5vkPlanted')){throw "Refusing the test build with planted faults: $lib"}
foreach($file in $src,$lib){if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing $file"}}
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner 'OGSR Vulkan / interactive yard' -WaitSeconds 600 -Run {
    if(Get-Process xrEngine*,visibility_vk,vkwsi_test,nativevk_*,frozen11,frozen12,PresentMon,RenderDocCmd -ErrorAction SilentlyContinue){throw 'Game or graphics tool already running'}
    $proc=$null; $staged=@()
    try {
        [IO.File]::Copy($src,$exe,$false)
        $staged+=$exe
        [IO.File]::Copy($lib,$dll,$false)
        $staged+=$dll
        $proc=Start-Process -FilePath $exe -ArgumentList '-nodlssg -renderer_r5_vk -r5_yard' -WorkingDirectory $bin -Wait -PassThru
        if($proc.ExitCode){throw "Yard exit $($proc.ExitCode)"}
    } finally {
        if($proc -and !$proc.HasExited){$proc.WaitForExit()}
        foreach($file in $staged){Remove-Item -LiteralPath $file}
    }
}
