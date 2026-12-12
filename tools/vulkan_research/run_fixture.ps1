# PowerShell 7, from the repository root. Builds and file comparisons stay outside the lock.
param([string]$Build='D:/Build/OGSR-vulkan-research/standalone',
      [string]$Output="D:/Build/OGSR-vulkan-research/pair-$(Get-Date -Format yyyyMMdd-HHmmss)")
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$fixture='tools/renderer_research/fixture/example.fixture'
$warp="$Build/reference11/Release/reference11_replay.exe"
$vk="$Build/nativevk/Release/nativevk_fixture.exe"
if ((Get-FileHash $fixture).Hash -ne '43a0f359a2e229d0f1ed44c75d86ce233c3ae3c595019657c1aa1e044e445185') { throw 'Fixture identity changed' }
New-Item -ItemType Directory $Output | Out-Null
New-Item -ItemType Directory "$Output/warp","$Output/vk" | Out-Null
Write-Host $Output
Get-FileHash $fixture,$warp,$vk,"$Build/nativevk/fixture.vert.spv","$Build/nativevk/fixture.frag.spv" | ConvertTo-Json | Set-Content "$Output/hashes.json"
$controls=[ordered]@{
  skip='pass 1: pixel (8,16) mismatch'
  alias='main color lost after PiP'
  viewport='pass 0: pixel (8,16) mismatch'
  color='pass 1: pixel (8,16) mismatch'
  id='pass 1: pixel (8,16) mismatch'
  depth='pass 1: pixel (8,16) mismatch'
  binding='pass 2: pixel (8,16) mismatch'
  permutation='unknown shader permutation'
  missing='missing mesh resource'
  order='pass 0: order mismatch'
  'main-history'='main history mismatch'
  'pip-history'='pip history mismatch'
  descriptor='descriptor reuse before retirement'
  upload='upload reuse before retirement'
}
function Invoke-FixtureTest([string]$Label, [scriptblock]$TestBody) {
  & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / $Label" -WaitSeconds 600 -Run {
    $jobs='frozen11','frozen12','xrEngine','vulkan_depth','nativevk_fixture','reference11_replay','reference11_faults','PresentMon','RenderDocCmd','replay11','replay12','native12_replay','vulkaninfo'
    if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Existing graphics process' }
    try { & $TestBody }
    finally {
      if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Check remaining processes' }
    }
  }
}
foreach($case in 'warp_replay','fault_skipped-draw','fault_alias-main','fault_debug-unavailable','fault_debug-error') {
  Invoke-FixtureTest $case {
    ctest --test-dir $Build -C Release -R "^reference11_${case}$" -j 1 --output-on-failure --no-tests=error
    if ($LASTEXITCODE) { throw 'Reference control failed' }
  }
}
Invoke-FixtureTest 'WARP dump' {
  & $warp --fixture $fixture --warp --repeat 2 --dump "$Output/warp" *> "$Output/warp.log"
  if ($LASTEXITCODE) { throw "WARP failed, see $Output/warp.log" }
}
Invoke-FixtureTest 'Vulkan stress' {
  & $vk --fixture $fixture --repeat 128 --dump "$Output/vk" *> "$Output/vk.log"
  if ($LASTEXITCODE) { throw "Vulkan failed, see $Output/vk.log" }
}
Invoke-FixtureTest 'orientation' {
  & $vk --fixture $fixture --repeat 2 --shift *> "$Output/shift.log"
  if ($LASTEXITCODE) { throw "Orientation failed, see $Output/shift.log" }
}
foreach($name in $controls.Keys) {
  Invoke-FixtureTest $name {
    & $vk --fixture $fixture --repeat 2 --fault $name *> "$Output/$name.log"
    if ($LASTEXITCODE -ne 1) { throw "Unexpected exit $LASTEXITCODE for $name, see $Output/$name.log" }
  }
}
Invoke-FixtureTest 'validation-error' {
  & $vk --fixture $fixture --fault validation-error *> "$Output/validation-error.log"
  if ($LASTEXITCODE -ne 1) { throw 'Expected validation rejection' }
}
foreach($positive in 'vk','shift') {
  $log=Get-Content "$Output/$positive.log" -Raw
  if (!$log.Contains('PASS:') -or $log.Contains('validation: ')) { throw "Unexpected $positive result $log" }
}
$log=Get-Content "$Output/validation-error.log" -Raw
if (!$log.Contains('injected fixture error') -or !$log.Contains('FAIL: Vulkan validation errors')) { throw "Unexpected validation result $log" }
Write-Host 'Detected validation-error'
foreach($name in $controls.Keys) {
  $log=Get-Content "$Output/$name.log" -Raw
  if (!$log.Contains($controls[$name]) -or $log.Contains('validation: ') -or
      ($name -eq 'binding' -and !$log.Contains('retained main binding through PiP ticket 3')) -or
      ($name -eq 'skip' -and !$log.Contains('pass 1: fallback mismatch'))) { throw "Unexpected $name result $log" }
  Write-Host "Detected $name"
}
python -B "$PSScriptRoot/compare_fixture.py" "$Output/warp" "$Output/vk"
if ($LASTEXITCODE) { throw 'Attachment comparison failed' }
