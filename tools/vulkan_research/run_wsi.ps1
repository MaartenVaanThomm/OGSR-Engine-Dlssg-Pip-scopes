#requires -Version 7.0
param([Parameter(Mandatory)][string]$Output,[int]$Gpu=0,[ValidateSet('fifo','mailbox','immediate')][string]$Mode='fifo',[ValidateSet('none','bad-hwnd','window-lost','validation')][string]$Fault='none')
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$exe="D:/Build/OGSR-vulkan-research/build-wsi/Release/vkwsi_test.exe"
$dir=(New-Item -ItemType Directory -Path $Output).FullName
Get-FileHash $exe | ConvertTo-Json | Set-Content "$dir/input.json"
$params=@('--present-mode',$Mode,'--gpu',$Gpu,'--require-focus','--timeout-ms','60000','--log',"$dir/results.log")
if($Fault -ne 'none'){$params+=@('--fault',$Fault)}
$jobs='xrEngine','frozen11','frozen12','visibility_vk','visibility11','visibility12','nativevk_opaque','nativevk_fixture','nativevk_linked','reference11_replay','PresentMon','RenderDocCmd','vkwsi_test'
$code=& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / WSI $Gpu $Fault" -WaitSeconds 600 -Run {
    if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Graphics process running'}
    & $exe @params 2>&1 | Set-Content "$dir/console.log"
    $status=$LASTEXITCODE
    if(Get-Process -Name $jobs -ErrorAction SilentlyContinue){throw 'Graphics process survived'}
    $status
}
"exit=$code"
$log=Get-Content "$dir/results.log"
$log | Select-Object -Last 9
if($Fault -eq 'none'){
    if($code -ne 0 -or !($log -match 'RESULT PASS')){throw 'Lifecycle test failed'}
}elseif($code -ne 1 -or !($log -match 'RESULT FAIL')){throw 'Control escaped'}
if($Fault -eq 'validation' -and (!($log -match 'injected synthetic validation error') -or !($log -match 'VALIDATION errors=1 warnings=0'))){throw 'Wrong validation fault'}
if($Fault -in 'window-lost','bad-hwnd' -and !($log -match "FAULT $Fault detected:")){throw 'Wrong window fault'}
