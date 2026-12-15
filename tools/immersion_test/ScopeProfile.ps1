# Preserve legacy config bytes outside the seven ASCII settings.
function Get-ScopeProfile([string]$Path, [string]$Mode) {
    $names = 'combine_direct','details_cull','lens_bounds','light_faces','mrt_trim','skip_dead','sun_frustum'
    $text = [Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes($Path))
    $pattern = '(?im)^[ \t]*r_3dss_pip_opt_(\w+)\b[^\r\n]*(?:\r?\n|$)'
    foreach ($match in [regex]::Matches($text, $pattern)) {
        if ($match.Groups[1].Value -notin $names) { throw "Unknown optimization in $Path : $match" }
    }
    $base = ($text -replace $pattern, '').TrimEnd() + "`r`n"
    $value = [int]($Mode -eq 'On')
    $lines = foreach ($name in $names) { "r_3dss_pip_opt_$name $value" }
    return $base + ($lines -join "`r`n") + "`r`n"
}
