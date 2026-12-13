#requires -Version 7.0
param([Parameter(Mandatory)][string]$Output,[ValidateSet('d3d','vk')][string]$Backend='d3d')
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$r='D:/Build/OGSR-vulkan-research'
$pin=Get-Content "$PSScriptRoot/light_proof.json" -Raw | ConvertFrom-Json
$vk=$Backend -eq 'vk'
$exe=if($vk){"$r/motion-build/nativevk_linked.exe"}else{"$r/standalone/frozen/Release/frozen11.exe"}
$shaders="$r/translation-light"
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$jobs='xrEngine','frozen11','frozen12','nativevk_opaque','nativevk_fixture','nativevk_linked','reference11_replay','PresentMon','RenderDocCmd'
$failed=@()
foreach ($cache in 'cold','warm') {
    $archive="$r/light-$cache-a/draw.bin"
    $record=$pin.$cache
    foreach ($mode in 'light','light-skip') {
        $name="$cache-$mode"
        $out=(New-Item -ItemType Directory -Path "$dir/$name").FullName
        if ((Get-FileHash $archive).Hash -ne $record.issue.archive_sha256) { throw 'Archive drift' }
        $params=@($archive)
        $files=@($exe,$archive)
        if ($vk) {
            foreach ($stage in 'vs','ps') {
                $module="$shaders/light/$stage.spv"
                if ((Get-FileHash $module).Hash -ne $pin.modules.$stage.sha256) { throw 'Shader drift' }
                $files+=$module
            }
            $params+=@($shaders,$mode,$out)
        } elseif ($mode -eq 'light-skip') { $params+='--skip-draw' }
        Get-FileHash $files | ConvertTo-Json | Set-Content "$out/inputs.json"
        $exitCode=& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / $Backend $name" -WaitSeconds 600 -Run {
            if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Graphics process running' }
            & $exe @params 2>&1 | Set-Content "$out/log"
            $code=$LASTEXITCODE
            if ($code -notin 0,1 -or (Get-Process -Name $jobs -ErrorAction SilentlyContinue)) { throw "Renderer exit $code" }
            $code
        }
        $lines=@(Get-Content "$out/log")
        Write-Host "$name exit=$exitCode $lines"
        if ($lines -match 'validation:|debug error|D3D11 error' -or 'depth: changed pixels 0, mismatched bytes 0' -notin $lines) { throw 'Renderer diagnostic or depth drift' }
        if ($vk) {
            if (!($lines -match '^adapter: NVIDIA GeForce RTX 3090 driver: 2588573696; validation \+ synchronization validation enabled$')) { throw 'Wrong adapter' }
            $target=@($lines -match '^light changed ')
        } else {
            $target=@($lines -match '^target 0: changed pixels ')
        }
        if ($target.Count -ne 1) { throw 'No target readback' }
        if ($mode -eq 'light-skip') {
            if ($exitCode -ne 1 -or $target[0] -notmatch 'changed (pixels )?0\D.*mismatched bytes [1-9]') { throw 'Skip control escaped' }
        } elseif ($exitCode -ne 0 -or $target[0] -notmatch 'changed (pixels )?[1-9].*mismatched bytes 0\b') {
            $failed+=$name
        }
    }
}
if ($failed) { throw "Lighting mismatch in $failed" }
