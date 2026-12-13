#requires -Version 7.0
param([Parameter(Mandatory)][string]$Output)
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
foreach ($fault in 'none','swap-views') {
    $params=@('--dataset',"$data/tree",'--fault',$fault,'--json',"$dir/$fault.json")
    $code=& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / visibility $fault" -WaitSeconds 600 -Run {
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
    if($result.cases.Count -ne 5 -or $result.adapter -notmatch 'RTX 3090' -or $result.fault -ne $fault){throw 'Unexpected run'}
    if($fault -eq 'none'){
        if($code -ne 0 -or !$result.pass){throw 'Parity failed'}
    }elseif($code -ne 1 -or $result.pass -or !($lines -match 'FAIL .*counted')){throw 'Wrong-camera control failed'}
}
foreach($fault in 'none','swap-views'){
    $result=Get-Content "$dir/$fault.json" -Raw | ConvertFrom-Json
    if(($result.cases.name -join ',') -ne 'synthetic,swapped,L064,L0192,L0319'){throw 'Case selection drift'}
    foreach($case in $result.cases){
        $bad=@($case.checks | Where-Object {-not $_.pass} | ForEach-Object Name)
        $expected=@()
        if($fault -eq 'swap-views'){
            foreach($view in 'pip','main'){
                $expected+=@("direct_commands_$view","counted_count_$view","counted_ids_ordered_$view")
                if($case.name -in 'synthetic','swapped'){
                    $expected+=@("pixels_direct_equals_fixed_$view","pixels_direct_equals_counted_$view","pixels_counted_equals_full_$view")
                }
            }
        }
        if(($bad | Sort-Object) -join ',' -ne (($expected | Sort-Object) -join ',')){throw "Unexpected checks for $($case.name)"}
    }
}
