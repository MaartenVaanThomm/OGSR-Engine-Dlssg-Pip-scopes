#Requires -Version 7.0
# CPU-only reuse checks for the two private V6 launchers. Author: GPT-6.3 Astra (Codex)
param([Parameter(Mandatory)][string[]]$Launcher, [Parameter(Mandatory)][string]$Scratch)
$ErrorActionPreference = 'Stop'
$dir = Join-Path (Resolve-Path -LiteralPath $Scratch).Path ([guid]::NewGuid().ToString())
New-Item -ItemType Directory -Path $dir | Out-Null
try {
    Set-Content -LiteralPath "$dir\exit.txt" -Value '0'
    Set-Content -LiteralPath "$dir\hashes.json" -Value '[{"Path":'
    foreach ($file in $Launcher) {
        $errors = $null
        $ast = [System.Management.Automation.Language.Parser]::ParseFile(
            (Resolve-Path -LiteralPath $file).Path, [ref]$null, [ref]$errors)
        if ($errors) { throw $errors[0] }
        # Only load Test-Complete. Never execute the launcher.
        $functionAst = $ast.Find({
            param($node)
            $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Test-Complete'
        }, $false)
        $test = $functionAst.Body.GetScriptBlock()
        $exeHash = 'fixture'
        $result = & $test
        if ($result -isnot [bool] -or $result) { throw "$file accepted unreadable hashes.json" }
        "$file refused unreadable hashes.json"
    }
} finally {
    Remove-Item -LiteralPath "$dir\exit.txt", "$dir\hashes.json"
    Remove-Item -LiteralPath $dir
}
