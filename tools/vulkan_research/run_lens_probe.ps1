#requires -Version 7.0
param([Parameter(Mandatory)][string]$Output,
      [ValidateSet('cold','warm')][string]$Capture='cold',
      [ValidatePattern('^[a-zA-Z0-9_-]+$')][string]$Probe='original')
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$r='D:/Build/OGSR-vulkan-research'
$archive="$r/link-$Capture-a/draw.bin"
$shaders="$r/translation-linked"
$pin=(Get-Content "$PSScriptRoot/linked_proof.json" -Raw | ConvertFrom-Json).$Capture.issue
$bindings=Get-Content "$PSScriptRoot/linked_bindings.json" -Raw | ConvertFrom-Json
$inputs=@{$archive=$pin.archive_sha256; "$archive.source"=$pin.source_sha256}
foreach ($stage in 'vs','gs','ps') { $inputs["$shaders/lens/$stage.spv"]=$bindings.lens.$stage.sha256 }
foreach ($file in $inputs.Keys) { if ((Get-FileHash $file).Hash -ne $inputs[$file]) { throw "Input drift $file" } }
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$jobs='xrEngine','frozen11','frozen12','nativevk_opaque','nativevk_fixture','nativevk_linked','reference11_replay','PresentMon','RenderDocCmd'
foreach ($api in 'd3d','vk') {
    $files=@($inputs.Keys)
    $shader='original'
    if ($Probe -ne 'original') {
        $type=if ($api -eq 'd3d') {'dxbc'} else {'spv'}
        $shader="$r/lens-probes/$Probe/ps.$type"
        $entry=(Get-Content "$r/lens-probes/manifest.json" -Raw | ConvertFrom-Json).probes.$Probe
        if ($entry.issues.Count -or (Get-FileHash $shader).Hash -ne $entry."ps_$type") { throw 'Probe drift' }
        $files+=$shader
    }
    if ($api -eq 'd3d') {
        $exe="$r/standalone/frozen/Release/frozen11.exe"
        $params=@($archive,'--lens-probe',$shader,"$dir/lens.d3d")
    } else {
        $exe="$r/standalone/nativevk/Release/nativevk_linked.exe"
        $params=@($archive,$shaders,'probe',$dir,$shader)
    }
    Get-FileHash ($files+$exe) | ConvertTo-Json | Set-Content "$dir/$api.json"
    & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / lens probe $api $Probe" -WaitSeconds 600 -Run {
        if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Graphics process running' }
        & $exe @params 2>&1 | Set-Content "$dir/$api.log"
        if ($LASTEXITCODE -or (Get-Process -Name $jobs -ErrorAction SilentlyContinue)) { throw "Probe failed, inspect $dir/$api.log" }
    }
    $lines=@(Get-Content "$dir/$api.log")
    $lines
    if ($lines -match 'validation:|debug error|D3D11 error' -or !($lines -match 'diagnostic only') -or
        (Get-Item "$dir/lens.$api").Length -ne 29491200) { throw 'Probe diagnostic' }
    if ($api -eq 'vk' -and !($lines -match '^adapter: NVIDIA GeForce RTX 3090 driver: 2588573696; validation \+ synchronization validation enabled$')) { throw 'Wrong adapter' }
}
