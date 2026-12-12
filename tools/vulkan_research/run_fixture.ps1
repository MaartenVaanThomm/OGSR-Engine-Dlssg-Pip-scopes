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
  order='pass 1: order mismatch'
  'main-history'='main history mismatch'
  'pip-history'='pip history mismatch'
  descriptor='descriptor reuse before retirement'
  upload='upload reuse before retirement'
}
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner 'OGSR Vulkan / paired fixture' -WaitSeconds 600 -Run {
  $jobs='xrEngine','vulkan_depth','nativevk_fixture','reference11_replay','reference11_faults','PresentMon','RenderDocCmd','replay11','replay12','native12_replay','vulkaninfo'
  if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Existing graphics process' }
  try {
    ctest --test-dir $Build -C Release -R '^reference11_' -j 1 --output-on-failure
    if ($LASTEXITCODE) { throw 'Reference controls failed' }
    & $warp --fixture $fixture --warp --repeat 2 --dump "$Output/warp" *> "$Output/warp.log"
    if ($LASTEXITCODE) { throw "WARP failed, see $Output/warp.log" }
    & $vk --fixture $fixture --repeat 128 --dump "$Output/vk" *> "$Output/vk.log"
    if ($LASTEXITCODE) { throw "Vulkan failed, see $Output/vk.log" }
    & $vk --fixture $fixture --repeat 2 --shift *> "$Output/shift.log"
    if ($LASTEXITCODE) { throw "Orientation failed, see $Output/shift.log" }
    foreach($name in $controls.Keys) {
      & $vk --fixture $fixture --repeat 2 --fault $name *> "$Output/$name.log"
      $code=$LASTEXITCODE
      $log=Get-Content "$Output/$name.log" -Raw
      if ($code -ne 1 -or !$log.Contains($controls[$name]) -or $log.Contains('validation: ') -or
          ($name -eq 'skip' -and !$log.Contains('pass 1: fallback mismatch'))) { throw "Unexpected $name result $code $log" }
      Write-Host "Detected $name"
    }
  } finally {
    if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Check remaining processes' }
  }
}
python -B "$PSScriptRoot/compare_fixture.py" "$Output/warp" "$Output/vk"
if ($LASTEXITCODE) { throw 'Attachment comparison failed' }
