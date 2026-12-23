$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
python -I (Join-Path $root 'generate.py')
if ($LASTEXITCODE) { throw 'Fixture generation failed.' }
python -I (Join-Path (Split-Path $root) 'analyze.py') (Join-Path $root 'A') (Join-Path $root 'B') --out (Join-Path $root 'output')
if ($LASTEXITCODE) { throw 'Analysis failed.' }
foreach ($file in 'side_by_side.mp4','side_by_side_slow.mp4','strip_flick.png','report.html') { if (-not (Test-Path (Join-Path $root "output/$file"))) { throw "Missing $file" } }
$dimensions = & ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of csv=p=0 (Join-Path $root 'output/strip_flick.png')
if ($LASTEXITCODE -ne 0 -or $dimensions -ne '2240,360') { throw "Expected a 7 by 2 strip (2240,360), got $dimensions" }
Write-Host 'Self-test passed.' 
