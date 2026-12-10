# Hook_WpnAttachMenu.ps1
# Bezkonfliktowo podpina 1 linijke startowa wpn_attach_menu.start() w docelowym buildzie moddingowym
# (bez nadpisywania cudzych skryptow!). Obsluguje zarowno _custom_ext.script, jak i bind_stalker.script.
#
# Uzycie reczne lub ze skryptu budujacego paczke:
#   powershell -NoProfile -ExecutionPolicy Bypass -File "Hook_WpnAttachMenu.ps1" -GameRoot "X:\Sciezka\Do\Gry"
# Jesli wrzuciles paczke bezposrednio do katalogu gry, wystarczy odpalic bez parametrow (albo przez .bat).

param(
    [string]$GameRoot = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($GameRoot)) {
    $GameRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
}
$GameRoot = $GameRoot.TrimEnd("\")

$scrDir = Join-Path $GameRoot "gamedata\scripts"
if (-not (Test-Path -LiteralPath $scrDir)) {
    throw "Nie znaleziono katalogu gamedata\scripts w: $GameRoot. Podaj poprawny -GameRoot lub wypakuj paczke do glownego katalogu gry."
}

$modFile = Join-Path $scrDir "wpn_attach_menu.script"
if (-not (Test-Path -LiteralPath $modFile)) {
    throw "Brak pliku $modFile. Najpierw skopiuj folder gamedata z tej paczki do katalogu gry."
}

$enc = [System.Text.Encoding]::GetEncoding(28591) # 1:1 bajtowa zgodnosc dla CP1250 / CP1251 / UTF-8

$extPath  = Join-Path $scrDir "_custom_ext.script"
$bindPath = Join-Path $scrDir "bind_stalker.script"

# Sprawdz czy hook juz gdzies istnieje
foreach ($cand in @($extPath, $bindPath)) {
    if (Test-Path -LiteralPath $cand) {
        $t = [System.IO.File]::ReadAllText($cand, $enc)
        if ($t.Contains("wpn_attach_menu.start()")) {
            Write-Host "[OK] Hook wpn_attach_menu.start() jest juz obecny w: $cand" -ForegroundColor Cyan
            exit 0
        }
    }
}

# Sciezka 1 (preferowana w ZRP/OGSR): _custom_ext.script -> on_add_actor(actor)
if (Test-Path -LiteralPath $extPath) {
    $text = [System.IO.File]::ReadAllText($extPath, $enc)
    $anchor = "function on_add_actor(actor)"
    $idx = $text.IndexOf($anchor, [System.StringComparison]::Ordinal)
    if ($idx -ge 0) {
        $eol = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
        $bak = $extPath + ".pre_wpn_attach.bak"
        if (-not (Test-Path -LiteralPath $bak)) { Copy-Item -LiteralPath $extPath -Destination $bak -Force }
        $ins = $idx + $anchor.Length
        $line = $eol + "`tif wpn_attach_menu then wpn_attach_menu.start() end -- menu dodatkow broni w locie (wpn_attach_menu.script)"
        $newText = $text.Substring(0, $ins) + $line + $text.Substring($ins)
        [System.IO.File]::WriteAllText($extPath, $newText, $enc)
        Write-Host "[OK] Podpieto hook w _custom_ext.script (backup: $(Split-Path -Leaf $bak))" -ForegroundColor Green
        exit 0
    }
}

# Sciezka 2 (fallback dla innych buildow OGSR/SoC bez _custom_ext.script): bind_stalker.script -> db.add_actor(self.object)
if (Test-Path -LiteralPath $bindPath) {
    $text = [System.IO.File]::ReadAllText($bindPath, $enc)
    $anchor = "db.add_actor(self.object)"
    $idx = $text.IndexOf($anchor, [System.StringComparison]::Ordinal)
    if ($idx -ge 0) {
        $eol = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
        $bak = $bindPath + ".pre_wpn_attach.bak"
        if (-not (Test-Path -LiteralPath $bak)) { Copy-Item -LiteralPath $bindPath -Destination $bak -Force }
        $ins = $idx + $anchor.Length
        $line = $eol + "`tif wpn_attach_menu then wpn_attach_menu.start() end -- menu dodatkow broni w locie (wpn_attach_menu.script)"
        $newText = $text.Substring(0, $ins) + $line + $text.Substring($ins)
        [System.IO.File]::WriteAllText($bindPath, $newText, $enc)
        Write-Host "[OK] Podpieto hook w bind_stalker.script (backup: $(Split-Path -Leaf $bak))" -ForegroundColor Green
        exit 0
    }
}

throw "Nie znaleziono kotwicy startowej (ani on_add_actor w _custom_ext.script, ani db.add_actor(self.object) w bind_stalker.script). Dopisz recznie: if wpn_attach_menu then wpn_attach_menu.start() end"
