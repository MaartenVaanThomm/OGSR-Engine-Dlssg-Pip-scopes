#requires -Version 7.0
param([Parameter(Mandatory)][string]$Output,
      [ValidateSet('d3d','vk','fused')][string]$Backend='d3d')
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$r='D:/Build/OGSR-vulkan-research'
$pin=Get-Content "$PSScriptRoot/sun_proof.json" -Raw | ConvertFrom-Json
$vk=$Backend -ne 'd3d'
$exe=if($vk){"$r/standalone/nativevk/Release/nativevk_opaque.exe"}else{"$r/standalone/frozen/Release/frozen11.exe"}
$shaders="$r/translation-sun/sun"
if ($Backend -eq 'fused') {
    $shaders="$r/sun-fused"
    $pin.modules.vs.sha256='1a29754cd85c3392bc3f4f77c0ffe626bbf2c76eebc846cce873afa8acc7736c'
}
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$jobs='xrEngine','frozen11','frozen12','nativevk_opaque','nativevk_fixture','nativevk_linked','reference11_replay','PresentMon','RenderDocCmd'
$failed=@()
foreach ($cache in 'cold','warm') {
    foreach ($view in 'pip','main') {
        $archive="$r/sun-$cache-a/draw.bin.sun-$view"
        $record=$pin.$cache.$view
        foreach ($mode in 'normal','skip') {
            $name="$cache-$view-$mode"
            $out=(New-Item -ItemType Directory -Path "$dir/$name").FullName
            if ((Get-FileHash $archive).Hash -ne $record.archive) { throw 'Archive drift' }
            $params=@($archive)
            $files=@($exe,$archive)
            if ($vk) {
                foreach ($stage in 'vs','ps') {
                    $module="$shaders/$stage.spv"
                    if ((Get-FileHash $module).Hash -ne $pin.modules.$stage.sha256) { throw 'Shader drift' }
                    $files+=$module
                }
                $params+=@($shaders,$mode,$out)
            } elseif ($mode -eq 'skip') { $params+='--skip-draw' }
            Get-FileHash $files | ConvertTo-Json | Set-Content "$out/inputs.json"
            $exitCode=& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / sun $Backend $name" -WaitSeconds 600 -Run {
                if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Graphics process running' }
                & $exe @params 2>&1 | Set-Content "$out/log"
                $code=$LASTEXITCODE
                if ($code -notin 0,1 -or (Get-Process -Name $jobs -ErrorAction SilentlyContinue)) { throw "Renderer exit $code" }
                $code
            }
            $lines=@(Get-Content "$out/log")
            Write-Host "$name exit=$exitCode $lines"
            if ($lines -match 'validation:|debug error|D3D11 error') { throw 'Renderer diagnostic' }
            if ($vk) {
                if (!($lines -match '^adapter: NVIDIA GeForce RTX 3090 driver: 2588573696; validation \+ synchronization validation enabled$')) { throw 'Wrong adapter' }
                foreach ($i in 0,1) {
                    $file=@('4.initial','4.ref')[$i]
                    if ((Get-FileHash "$out/$file").Hash -ne $record.hashes[6+$i].Split(' ')[-1]) { throw 'Reference drift' }
                }
                $draw=@($lines -match '^output 4 changed ')
                $skipError='FAIL: pixel comparison failed'
            } else {
                $draw=@($lines -match '^depth: changed pixels ')
                $skipError='replay failed: no output pixels changed'
            }
            if ($draw.Count -ne 1) { throw 'Missing depth readback' }
            if ($mode -eq 'skip') {
                if ($exitCode -ne 1 -or $skipError -notin $lines -or $draw[0] -notmatch 'changed (pixels )?0\D.*mismatched bytes [1-9]') { throw 'Skip control escaped' }
            } elseif ($exitCode -ne 0 -or $draw[0] -notmatch 'changed (pixels )?[1-9].*mismatched bytes 0\b') {
                $failed+=$name
            }
        }
    }
}
if ($failed) { throw "Depth mismatch in $failed" }
