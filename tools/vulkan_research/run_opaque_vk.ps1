#requires -Version 7.0
param(
    [switch]$FusedTransform,
    [switch]$FusedMotion,
    [switch]$Terrain,
    [ValidateRange(1,100000)][int]$Stress,
    [ValidateSet('cold','warm','historical')][string]$Capture='cold',
    [ValidateSet('normal','skip')][string]$Mode='normal',
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$root='D:/Build/OGSR-vulkan-research'
$exe="$root/standalone/nativevk/Release/nativevk_opaque.exe"
$archive="$root/$Capture-a/draw.bin"
$shaders="$root/translation"
$vs='65e04cd740413e759f75482a0ecf7339772dd49925abb6b40eb13a22e566f6c4'
$psHash='ab42b27f24c801a9810d3987f66010c7917b6e571d0d67b4dc52c5f999d4ab13'
if($FusedTransform -or $FusedMotion){
    $shaders="$root/translation-fma"
    $vs='fb91d03bd88aebeed6c0cd32084314d157bbe065de6018cf2e3461af4b55c2cf'
}
if($FusedMotion){
    $shaders="$root/motion/rcp-fma"
    $psHash='530b721ba9fe1e70ddbee9afc57bb234f3d07695b9260eb43e31ddb21d53634a'
}
if($Terrain){
    if($FusedMotion -or $FusedTransform){throw 'Select one shader variant'}
    $shaders="$root/terrain"
    $vs='266fc2954f671c75469cb6dae847573a2f0f32205b9a2581b274908d5e8bcb3c'
    $psHash='ff04964259e5ddb2220980a4dd3a2807703b973fb27c83acfeda274861e334ec'
}
$pin=Get-Content "$PSScriptRoot/opaque_proof.json" -Raw | ConvertFrom-Json
if($Capture -eq 'historical'){
    if(!$Terrain){throw 'Historical holdout is for the pinned terrain pair only'}
    $archive="$root/handoff-cd3c4f40f/draw.bin"
    $archiveHash='c35bc355f3c548613e815c4dfb9514f890f860d23665aa0061f7b5b7b2d31932'
}else{$archiveHash=$pin.$Capture.issue.archive_sha256}
$inputs=@{
    $archive=$archiveHash
    "$shaders/vs.spv"=$vs
    "$shaders/ps.spv"=$psHash
}
foreach($file in $inputs.Keys){
    if((Get-FileHash $file).Hash -ne $inputs[$file]){throw "Unknown input $file"}
}
& "$root/standalone/nativevk/Release/opaque_state_test.exe" $archive
if($LASTEXITCODE){throw 'Fixed state preflight failed'}
$dir=(New-Item -ItemType Directory -Path $Output).FullName
Get-FileHash -Path (@($inputs.Keys)+$exe) | ConvertTo-Json | Set-Content "$dir/inputs.json"
$jobs='xrEngine','opaque_vs11','frozen11','frozen12','nativevk_opaque','nativevk_fixture','reference11_replay','PresentMon','RenderDocCmd','vulkan_depth'
$params=@($archive,$shaders,$Mode,$dir)
if($Stress){
    if(!$Terrain -or $Mode -ne 'normal'){throw 'Stress requires the pinned terrain path'}
    $params=@($archive,$shaders,$Mode,'-','--stress',$Stress)
}
$result = & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / opaque $Capture $Mode" -WaitSeconds 600 -Run {
    if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Existing graphics process'}
    & $exe @params *> "$dir/log"
    $status=$LASTEXITCODE
    if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Check remaining processes'}
    if($status -notin 0,1){throw "Unexpected exit $status"}
    $status
}
$lines=Get-Content "$dir/log"
$lines
if(($lines -match 'validation: ') -or @($lines -match '^output [0-4] ').Count -ne (5 * [Math]::Max(1,$Stress))){throw 'Validation or execution failure'}
if($Terrain -and !($lines -match '^adapter: NVIDIA GeForce RTX 3090 driver: 2588573696; validation \+ synchronization validation enabled$')){
    throw 'Terrain experiment requires the measured device, driver and validation settings'
}
if($Mode -eq 'skip'){
    if($result -ne 1 -or @($lines -match ' changed 0 ').Count -ne 5 -or @($lines -match 'mismatched bytes [1-9]').Count -ne 4){throw 'Skip control failed'}
} elseif($result -ne 0 -or !($lines -match '^PASS: exact opaque replay$')){throw 'Opaque parity failed'}
if($Stress -and (!($lines -match "^PASS: stress $Stress exact replays$") -or @($lines -match '^stress_csv,\d+,').Count -ne $Stress -or ($lines -match 'mismatched bytes [1-9]'))){throw 'Incomplete stress series'}
