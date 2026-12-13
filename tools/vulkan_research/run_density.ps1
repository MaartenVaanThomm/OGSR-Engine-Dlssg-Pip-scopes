#requires -Version 7.0
param([Parameter(Mandatory)][string]$Output,[switch]$Subdivide)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$r='D:/Build/OGSR-vulkan-research'
$bin="$r/standalone/nativevk/visibility"
$exe="$bin/Release/visibility_vk.exe"
$data="$r/visibility-inputs"
python -I -B "$PSScriptRoot/visibility_inputs.py" verify $data
if($LASTEXITCODE){throw 'Dataset drift'}
$dir=(New-Item -ItemType Directory -Path $Output).FullName
Get-FileHash @($exe,"$bin/*.spv","$data/MANIFEST.json") | ConvertTo-Json | Set-Content "$dir/inputs.json"
$jobs='xrEngine','frozen11','frozen12','visibility_vk','visibility11','visibility12','nativevk_opaque','nativevk_fixture','nativevk_linked','reference11_replay','PresentMon','RenderDocCmd'
foreach ($fault in 'validated','timed') {
    $params=@('--dataset',"$data/tree",'--cases','L064','--density',"$dir/$fault.csv",'--json',"$dir/$fault.json")
    if($Subdivide){$params+='--subdivide'}
    if($fault -eq 'timed'){$params+='--timing'}
    $code=& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / density $fault" -WaitSeconds 600 -Run {
        if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Graphics process running'}
        & $exe @params 2>&1 | Set-Content "$dir/$fault.log"
        $status=$LASTEXITCODE
        if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Graphics process survived'}
        $status
    }
    $lines=Get-Content "$dir/$fault.log"
    $lines | Where-Object Length -LT 250 | Select-Object -First 12
    if($lines -match 'validation:|VUID-|Validation Error|Validation Warning'){throw 'Validation diagnostic'}
    $result=Get-Content "$dir/$fault.json" -Raw | ConvertFrom-Json
    if($code -or !$result.pass -or $result.adapter -notmatch 'RTX 3090' -or $result.cases.Count -ne $(if($Subdivide){7}else{1})){throw 'Density replay failed'}
    if($fault -eq 'timed' -and @((Import-Csv "$dir/timed.csv")).Count -ne $(if($Subdivide){4480}else{5120})){throw 'Missing samples'}
}
