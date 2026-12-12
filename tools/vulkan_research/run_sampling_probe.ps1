#requires -Version 7.0
param(
    [ValidateSet('cold','warm')][string]$Capture='cold',
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$root='D:/Build/OGSR-vulkan-research'
$archive="$root/$Capture-a/draw.bin"
$pin=Get-Content "$PSScriptRoot/opaque_proof.json" -Raw | ConvertFrom-Json
if((Get-FileHash $archive).Hash -ne $pin.$Capture.issue.archive_sha256){throw 'Unknown archive'}
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$dx="$root/standalone/frozen/Release/frozen11.exe"
$vk="$root/standalone/nativevk/Release/nativevk_opaque.exe"
$so="$root/standalone/nativevk/Release/opaque_vs11.exe"
$jobs='xrEngine','frozen11','frozen12','opaque_vs11','nativevk_opaque','nativevk_fixture','reference11_replay','PresentMon','RenderDocCmd','vulkan_depth'
function Invoke-Probe([string]$Label,[string]$Exe,[string[]]$Options) {
    $log="$dir/$Label.log"
    $status = & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / $Capture $Label" -WaitSeconds 600 -Run {
        if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Existing graphics process'}
        & $Exe @Options *> $log
        $code=$LASTEXITCODE
        if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Check remaining processes'}
        if($code -notin 0,1){throw "Unexpected exit $code"}
        $code
    }
    $lines=Get-Content $log
    $lines
    if($lines -match 'validation: |D3D11 error:' -or ($status -and $Label -ne 'linear-vk')){throw "Probe failed $Label"}
    if($Label -eq 'linear-vk' -and @($lines -match '^output [0-4] ').Count -ne 5){throw 'Missing outputs'}
}
Invoke-Probe stream $so @($archive,"$dir/stream.bin")
Invoke-Probe original $dx @($archive)
Invoke-Probe derive $dx @($archive,'--diagnostic-linear',"$dir/linear.bin")
Invoke-Probe linear-dx $dx @("$dir/linear.bin")
Invoke-Probe linear-vk $vk @("$dir/linear.bin","$root/translation-fma",'normal',$dir)
Get-FileHash $archive,$dx,$vk,$so,"$dir/stream.bin","$dir/linear.bin","$root/translation-fma/*.spv" | ConvertTo-Json | Set-Content "$dir/inputs.json"
Write-Host 'Diagnostic only. See linear-vk.log for mismatches.'
