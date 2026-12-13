#requires -Version 7.0
param([Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$r='D:/Build/OGSR-vulkan-research/standalone/nativevk'
$exe="$r/Release/nativevk_fixture.exe"
$fixture='tools/renderer_research/fixture/example.fixture'
if((Get-FileHash $fixture).Hash -ne '43a0f359a2e229d0f1ed44c75d86ce233c3ae3c595019657c1aa1e044e445185'){throw 'Fixture drift'}
$dir=(New-Item -ItemType Directory -Path $Output).FullName
Get-FileHash $fixture,$exe,"$r/fixture.*.spv" | ConvertTo-Json | Set-Content "$dir/hashes.json"
$jobs='xrEngine','frozen11','frozen12','visibility_vk','visibility11','visibility12','nativevk_opaque','nativevk_fixture','nativevk_linked','reference11_replay','PresentMon','RenderDocCmd'
$cases=[ordered]@{baseline='';indexed='';material='pass 2: pixel';caster='pass 0: pixel';id='pass 1: pixel';'main-history'='main history mismatch';'pip-history'='pip history mismatch'}
foreach($name in $cases.Keys){
    $params=@('--fixture',$fixture)
    if($name -ne 'baseline'){$params+='--indexed-materials'}
    if($cases[$name]){$params+=@('--fault',$name)}
    else{
        $null=New-Item -ItemType Directory -Path "$dir/$name"
        $params+=@('--repeat','128','--dump',"$dir/$name")
    }
    $code=& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / material $name" -WaitSeconds 600 -Run {
        if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Graphics process running'}
        & $exe @params 2>&1 | Set-Content "$dir/$name.log"
        $status=$LASTEXITCODE
        if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Graphics process survived'}
        $status
    }
    $log=Get-Content "$dir/$name.log" -Raw
    $log
    if($log.Contains('validation:') -or !$log.Contains('validation + synchronization validation enabled')){throw 'Validation failure'}
    if($cases[$name]){
        if($code -ne 1 -or !$log.Contains($cases[$name])){throw "Wrong failure for $name"}
    }elseif($code -or !$log.Contains('PASS: 128 repetitions, 2 frames')){throw "Bad replay $name"}
}
python -B "$PSScriptRoot/compare_fixture.py" "$dir/baseline" "$dir/indexed"
if($LASTEXITCODE){throw 'Different attachments'}
