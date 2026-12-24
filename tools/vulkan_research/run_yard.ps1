# PowerShell 7. One private-install launch, including cleanup under the shared lock.
param([Parameter(Mandatory)][ValidatePattern('^yard-[a-z0-9-]+$')][string]$Name,
      [switch]$Amd,[switch]$Fifo,[switch]$Benchmark,[switch]$MainOnly)
$ErrorActionPreference='Stop'
$r='D:/Build/OGSR-vulkan-research'
$game='D:/Gry/OGSR-GA-vulkan-research'
$bin="$game/bin_x64"
$out="$r/$Name"
$exe="$bin/xrEngine-vulkan-yard.exe"
$dll="$bin/renderer_r5_vk.dll"
$src="$r/engine/bin_x64/xrEngine.exe"
$lib="$r/standalone/nativevk/yard/Release/renderer_r5_vk.dll"
if([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($lib)).Contains('r5vkPlanted')){throw "Refusing the test build with planted faults: $lib"}
$flags='-nodlssg -renderer_r5_vk -r5_yard '+$(if($Benchmark){'-vk_bench'}else{'-vk_test'})
if($Fifo){$flags+=' -vk_fifo'}
if($Amd){$flags+=' -vk_amd'}
if($MainOnly){$flags+=' -vk_no_pip'}
$null=New-Item $out -ItemType Directory
$started=Get-Date
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / $Name" -WaitSeconds 600 -Run {
    if(Get-Process xrEngine*,visibility_vk,vkwsi_test,nativevk_*,frozen11,frozen12,PresentMon,RenderDocCmd -ErrorAction SilentlyContinue){throw 'Game already running'}
    $old=$env:OGSR_VK_OUTPUT
    $env:OGSR_VK_OUTPUT=$out
    $staged=@()
    try {
        [IO.File]::Copy($src,$exe,$false)
        $staged+=$exe
        [IO.File]::Copy($lib,$dll,$false)
        $staged+=$dll
        $proc=Start-Process -FilePath $exe -ArgumentList $flags -WorkingDirectory $bin -WindowStyle Hidden -PassThru
        if(!$proc.WaitForExit(120000)){$proc.Kill($true); $proc.WaitForExit(); throw 'yard watchdog'}
        if(Get-Process xrEngine* -ErrorAction SilentlyContinue){throw "Surviving game process"}
        if($proc.ExitCode){throw "yard exit $($proc.ExitCode)"}
    } finally {
        $env:OGSR_VK_OUTPUT=$old
        foreach($file in $staged){Remove-Item -LiteralPath $file}
        foreach($file in $staged){if(Test-Path -LiteralPath $file){throw "Cleanup failed $file"}}
    }
}
$log=Get-ChildItem "$game/_appdata_/logs/xray*.log" | Where-Object LastWriteTime -ge $started | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if(!$log -or !(Select-String -LiteralPath $log.FullName -SimpleMatch 'R5VK PASS')){throw 'Missing success marker'}
Copy-Item $log.FullName "$out/game.log"
[ordered]@{flags=$flags; engine=(Get-FileHash $src).Hash; dll=(Get-FileHash $lib).Hash; files=@(Get-ChildItem $out -File | ForEach-Object {"$($_.Name) $((Get-FileHash $_.FullName).Hash)"}); results=@(Select-String -Path "$out/game.log" -Pattern 'R5VK' | ForEach-Object Line)} | ConvertTo-Json | Set-Content "$out/$Name.json"
Get-Content "$out/$Name.json" -Tail 6
