#requires -Version 7.0
param([Parameter(Mandatory)][ValidateSet('cold','warm')][string]$Capture,
      [Parameter(Mandatory)][string]$Output,
      [ValidateSet('normal','skip','poison','unclip','bias','archived')][string]$Mode='normal',
      [switch]$FusedLens,
      [ValidateSet(101,217,273)][int]$PreciseOffset,
      [string]$Baseline,
      [string]$Root='D:/Build/OGSR-vulkan-research')
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$exe="$Root/standalone/nativevk/Release/nativevk_linked.exe"
$archive="$Root/link-$Capture-a/draw.bin"
$shaders="$Root/translation-linked"
$pin=(Get-Content "$PSScriptRoot/linked_proof.json" -Raw | ConvertFrom-Json).$Capture.issue
$bindings=Get-Content "$PSScriptRoot/linked_bindings.json" -Raw | ConvertFrom-Json
if($PreciseOffset){
    if($FusedLens){throw 'Do not mix precision and fused profiles'}
    $archive="$Root/precise-$PreciseOffset-$Capture/draw.bin"
    $shaders="$Root/translation-precise"
    $profile=Get-Content "$PSScriptRoot/precise-$PreciseOffset.json" -Raw | ConvertFrom-Json
    $pin=$profile.$Capture
    foreach($pass in 'producer','lens'){
        foreach($stage in $bindings.$pass.PSObject.Properties.Name){
            $bindings.$pass.$stage.sha256=$profile.modules.$pass.$stage
        }
    }
}
if($FusedLens){
    $shaders="$Root/linked-fma"
    $bindings.lens.vs.sha256='c9037749a0b19c5344add6b6a1998ce8e34223d62f31e41ad8f078659bb07054'
}
$inputs=@{$archive=$pin.archive_sha256; "$archive.source"=$pin.source_sha256}
foreach($pass in 'producer','lens'){
    foreach($stage in $bindings.$pass.PSObject.Properties.Name){
        $inputs["$shaders/$pass/$stage.spv"]=$bindings.$pass.$stage.sha256
    }
}
foreach($file in $inputs.Keys){
    if((Get-FileHash $file).Hash -ne $inputs[$file]){throw "Unknown input $file"}
}
if($Mode -in 'poison','skip','unclip'){
    if(!$Baseline){throw 'Supply the normal run directory with -Baseline'}
    $identity=Get-Content "$Baseline/inputs.json" -Raw | ConvertFrom-Json
    $expected=@($inputs.Values)+(Get-FileHash $exe).Hash
    if(Compare-Object ($identity.Hash | Sort-Object) ($expected | Sort-Object)){throw 'Baseline inputs differ'}
    $reference=Get-Content "$Baseline/log"
    if($reference -match 'validation: ' -or !($reference -match '^lens changed [1-9]') -or
       !($reference -match '^producer changed .*outside scissor 0$')){throw 'Invalid baseline'}
}
$dir=(New-Item -ItemType Directory -Path $Output).FullName
Get-FileHash -Path (@($inputs.Keys)+$exe) | ConvertTo-Json | Set-Content "$dir/inputs.json"
$jobs='xrEngine','frozen11','frozen12','nativevk_linked','nativevk_fixture','nativevk_opaque','PresentMon','RenderDocCmd','reference11_replay'
$result = & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / linked $Capture $Mode" -WaitSeconds 600 -Run {
    if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Existing graphics process'}
    & $exe $archive $shaders $Mode $dir *> "$dir/log"
    $status=$LASTEXITCODE
    if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Check remaining processes'}
    if($status -notin 0,1){throw "Unexpected exit $status"}
    $status
}
$lines=Get-Content "$dir/log"
$lines
if(($lines -match 'validation: ') -or !($lines -match '^adapter: NVIDIA GeForce RTX 3090 driver: 2588573696; validation \+ synchronization validation enabled$') -or
   !($lines -match '^producer changed [1-9]') -or !($lines -match '^lens changed ')){throw 'Validation or execution failure'}
if($Mode -in 'normal','bias','archived'){
    if($result -ne 0 -or !($lines -match '^PASS: exact linked replay$')){throw 'Linked parity failed'}
}else{
    if($result -ne 1 -or !($lines -match '^FAIL: linked comparison failed$')){throw 'Unexpected control result'}
    if($Mode -ne 'unclip' -and (Get-FileHash "$dir/producer.vk").Hash -ne (Get-FileHash "$Baseline/producer.vk").Hash){throw 'Producer drift'}
    if($Mode -eq 'poison' -and ((Get-FileHash "$dir/lens.vk").Hash -in @((Get-FileHash "$Baseline/lens.vk").Hash,(Get-FileHash "$dir/lens.initial").Hash))){throw 'Poison escaped'}
    if($Mode -eq 'unclip'){
        if(!($lines -match '^producer .*outside scissor [1-9]')){throw 'Scissor control escaped'}
    }elseif(!($lines -match '^lens .*mismatched bytes [1-9]') -or
             ($Mode -eq 'skip' -and !($lines -match '^lens changed 0 '))){throw 'Lens control escaped'}
}
