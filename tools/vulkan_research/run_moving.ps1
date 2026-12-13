#requires -Version 7.0
param([Parameter(Mandatory)][string]$Output)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$r='D:/Build/OGSR-vulkan-research'
$dest=(New-Item -ItemType Directory -Path $Output).FullName
$jobs='xrEngine','frozen11','frozen12','nativevk_opaque','nativevk_fixture','nativevk_linked','reference11_replay','PresentMon','RenderDocCmd'
$failed=@()
$shaders="$r/terrain"
if ((Get-FileHash "$shaders/vs.spv").Hash -ne '266fc2954f671c75469cb6dae847573a2f0f32205b9a2581b274908d5e8bcb3c' -or
    (Get-FileHash "$shaders/ps.spv").Hash -ne 'ff04964259e5ddb2220980a4dd3a2807703b973fb27c83acfeda274861e334ec') {throw 'Module drift'}
foreach($cache in 'cold','warm'){
    $root="$r/move-$cache-a"
    $pin=Get-Content "$PSScriptRoot/moving_$cache.json" -Raw | ConvertFrom-Json
    if($pin.provenance.vs -ne '61ae79ebc12822a472f57385bb8cf453bad254284fbb5d1cb9973ec3d451ce77' -or
       $pin.provenance.ps -ne 'c7a64aa39ee00a8eb6a84623e61416c2371388fa234d4f1ac9c7bca2f26e2f27'){throw 'Shader mismatch'}
    foreach($suffix in '0.pip','0.main','1.pip','1.main'){
        $shaders=if($suffix.EndsWith('pip')){"$r/terrain-pip"}else{"$r/terrain"}
        if($suffix.EndsWith('pip') -and ((Get-FileHash "$shaders/vs.spv").Hash -ne (Get-FileHash "$r/terrain/vs.spv").Hash -or
           (Get-FileHash "$shaders/ps.spv").Hash -ne 'fdfba2285a1ba2db1bca5157dc6b1e9821e5c97b9bc001837fceb24e5e64d254')){throw 'PiP module drift'}
        $archive="$root/draw.bin.$suffix"
        if((Get-FileHash $archive).Hash -ne $pin.archives."draw.bin.$suffix"){throw 'Archive drift'}
        foreach($api in 'vk','d3d'){
            $name="$cache-$suffix-$api"
            $dir=(New-Item -ItemType Directory -Path "$dest/$name").FullName
            $files=@($archive)
            $params=@($archive)
            if($api -eq 'vk'){
                $exe="$r/motion-build/nativevk_opaque.exe"
                $params+=@($shaders,'normal',$dir)
                $files+=@("$shaders/vs.spv","$shaders/ps.spv")
            }else{$exe="$r/standalone/frozen/Release/frozen11.exe"}
            Get-FileHash ($files+$exe) | ConvertTo-Json | Set-Content "$dir/inputs.json"
            $code=& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / moving $name" -WaitSeconds 600 -Run {
                if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Graphics process running'}
                & $exe @params 2>&1 | Set-Content "$dir/log"
                $status=$LASTEXITCODE
                if($status -notin 0,1 -or (Get-Process -Name $jobs -ErrorAction SilentlyContinue)){throw 'Unexpected exit'}
                $status
            }
            $lines=Get-Content "$dir/log"
            "$name exit=$code"
            $lines
            $expected=if($suffix.EndsWith('pip')){3}else{5}
            if($lines -match 'validation:|debug error' -or @($lines -match 'mismatched bytes ').Count -ne $expected){throw 'Invalid replay'}
            if($api -eq 'vk' -and !($lines -match '^adapter: NVIDIA GeForce RTX 3090 driver: 2588573696; validation \+ synchronization validation enabled$')){throw 'Wrong adapter'}
            if($code -or $lines -match 'mismatched bytes [1-9]'){$failed+=$name}
        }
    }
}
if($failed){throw "Mismatch in $failed"}
