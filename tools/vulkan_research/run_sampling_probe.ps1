#requires -Version 7.0
param(
    [ValidateSet('cold','warm')][string]$Capture='cold',
    [ValidateSet('linear','motion','sampling','derivatives','sampler','mips','grid','normal','bias','encoding','basis')][string]$Suite='linear',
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
    if($lines -match 'validation: |D3D11 error:' -or ($status -and !$Label.EndsWith('-vk'))){throw "Probe failed $Label"}
    if($Label.EndsWith('-vk')){
        if(!($lines -match 'synchronization validation enabled')){throw 'Missing validation'}
        foreach($i in 0..4){
            if(@($lines -match "^output $i ").Count -ne 1){throw "Missing or duplicate output $i"}
        }
        if($status -eq 1 -and !($lines -match '^FAIL: pixel comparison failed$')){throw 'Unexpected failure'}
        $expectedPass=if($Options[2] -eq 'probe-bias'){'PASS: bias control'}else{'PASS: exact opaque replay'}
        if($status -eq 0 -and $expectedPass -notin $lines){throw 'Missing pass'}
    }
}
if($Suite -in 'encoding','basis'){
    $names=if($Suite -eq 'basis'){'basis','mask','basis-mask'}else{'normal','ordered','oct','norm-only','blend-only'}
    foreach($name in $names){
        $shaders="$root/$name"
        $out=(New-Item -ItemType Directory -Path "$dir/$name").FullName
        Get-FileHash $archive,$vk,"$shaders/vs.spv","$shaders/ps.spv" | ConvertTo-Json | Set-Content "$out/inputs.json"
        Invoke-Probe "$name-vk" $vk @($archive,$shaders,'probe-bias',$out)
        if('Diagnostic only: s1 bias -0.75' -notin (Get-Content "$dir/$name-vk.log")){throw 'Missing bias control'}
    }
    return
}
if($Suite -eq 'bias'){
    $names=if($Capture -eq 'cold'){'grid','original'}else{'original'}
    foreach($name in $names){
        $shaders="$root/motion/rcp-fma"
        $draw=$archive
        if($name -eq 'grid'){
            $shaders="$root/sampling/grid"
            $draw="$root/grid-cold-2/grid/probe.bin"
            if((Get-FileHash $draw).Hash -ne 'df5fba7a43397ef438a732f3c0e244ecb6f8243924cdec3e0e0286e949eec4e7'){throw 'Unknown grid'}
        }
        $out=(New-Item -ItemType Directory -Path "$dir/$name").FullName
        Get-FileHash $draw,$vk,"$shaders/vs.spv","$shaders/ps.spv" | ConvertTo-Json | Set-Content "$out/inputs.json"
        Invoke-Probe "$name-vk" $vk @($draw,$shaders,'probe-bias',$out)
        if('Diagnostic only: s1 bias -0.75' -notin (Get-Content "$dir/$name-vk.log")){throw 'Missing bias control'}
    }
    return
}
if($Suite -eq 'normal'){
    $shaders="$root/normal"
    $linear="$root/sampling-$Capture/linear.bin"
    $hash=if($Capture -eq 'cold'){'ebc337410daa9059506fe090472529bf67ab320d472ee521b9d54fbd930867dc'}else{'514ff7659b56c3db2c6f586d9ee772ef7f2be27ca6660eb8792b61a3e409eccf'}
    if((Get-FileHash $linear).Hash -ne $hash -or
       (Get-FileHash "$shaders/vs.spv").Hash -ne 'fb91d03bd88aebeed6c0cd32084314d157bbe065de6018cf2e3461af4b55c2cf' -or
       (Get-FileHash "$shaders/ps.spv").Hash -ne 'e273bff3816e6ff9237c68a384afb1df186ad9c2ac6d07600ec1e705119a938e'){throw 'Unknown normal probe input'}
    Get-FileHash $archive,$linear,$vk,"$shaders/vs.spv","$shaders/ps.spv" | ConvertTo-Json | Set-Content "$dir/inputs.json"
    foreach($name in 'linear','original'){
        $out=(New-Item -ItemType Directory -Path "$dir/$name").FullName
        $draw=if($name -eq 'linear'){$linear}else{$archive}
        Invoke-Probe "$name-vk" $vk @($draw,$shaders,'normal',$out)
    }
    return
}
if($Suite -ne 'linear'){
    $names=switch($Suite){
        'grid' {'grid'}
        'mips' {'implicit','coarse','level'}
        'motion' {'div-nocontract','rcp-mul','rcp-nocontract','rcp-fma'}
        'sampler' {'zero-bias','1','2','4','8'}
        'derivatives' {'coarse-x','coarse-y','coarse','fine'}
        'sampling' {'uv','dx','dy','implicit','level','gradient'}
    }
    $shaderGroup=if($Suite -in 'derivatives','mips','grid'){'sampling'}else{$Suite}
    foreach($name in $names){
        $shaders="$root/$shaderGroup/$name"
        if($Suite -eq 'sampler'){$shaders="$root/motion/rcp-fma"}
        if((Get-FileHash "$shaders/vs.spv").Hash -ne 'fb91d03bd88aebeed6c0cd32084314d157bbe065de6018cf2e3461af4b55c2cf'){throw 'Unknown VS'}
        $out=(New-Item -ItemType Directory -Path "$dir/$name").FullName
        $inputDraw=$archive
        $files=@($archive,$vk,"$shaders/vs.spv","$shaders/ps.spv")
        if($Suite -eq 'sampler'){
            $inputDraw="$out/probe.bin"
            Invoke-Probe "$name-derive" $dx @($archive,'--diagnostic-sampler',$inputDraw,$name)
            $expected=if($name -eq 'zero-bias'){'s1 filter 85 max 16 bias 0'}else{"s1 filter 85 max $name bias -0.5"}
            if($expected -notin (Get-Content "$dir/$name-derive.log")){throw 'Sampler mismatch'}
            Invoke-Probe "$name-repeat" $dx @($inputDraw)
            $files+=@($dx,$inputDraw)
        }elseif($shaderGroup -eq 'sampling'){
            $inputDraw="$out/probe.bin"
            $flag=if($Suite -in 'mips','grid'){'--diagnostic-mips'}else{'--diagnostic-ps'}
            Invoke-Probe "$name-derive" $dx @($archive,$flag,$inputDraw,"$shaders/ps.dxbc")
            if($Suite -in 'mips','grid' -and 't2 BC1 mip tags 12' -notin (Get-Content "$dir/$name-derive.log")){throw 'Missing mip tags'}
            Invoke-Probe "$name-repeat" $dx @($inputDraw)
            $files+=@($dx,$inputDraw,"$shaders/ps.dxbc")
        }
        Get-FileHash -Path $files | ConvertTo-Json | Set-Content "$out/inputs.json"
        Invoke-Probe "$name-vk" $vk @($inputDraw,$shaders,'normal',$out)
    }
    return
}
Invoke-Probe stream $so @($archive,"$dir/stream.bin")
Invoke-Probe original $dx @($archive)
Invoke-Probe derive $dx @($archive,'--diagnostic-linear',"$dir/linear.bin")
Invoke-Probe linear-dx $dx @("$dir/linear.bin")
Invoke-Probe linear-vk $vk @("$dir/linear.bin","$root/translation-fma",'normal',$dir)
Get-FileHash $archive,$dx,$vk,$so,"$dir/stream.bin","$dir/linear.bin","$root/translation-fma/*.spv" | ConvertTo-Json | Set-Content "$dir/inputs.json"
Write-Host 'Diagnostic only. See linear-vk.log for mismatches.'
