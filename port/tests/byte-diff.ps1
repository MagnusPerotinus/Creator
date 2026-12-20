# Lists the differing bytes of two files (offset: first second), at most -Max lines.
param([Parameter(Mandatory)][string]$First, [Parameter(Mandatory)][string]$Second, [int]$Max = 40)
$a = [IO.File]::ReadAllBytes($First); $b = [IO.File]::ReadAllBytes($Second)
"sizes $($a.Length) / $($b.Length)"
$shown = 0
for ($i = 0; $i -lt [Math]::Min($a.Length, $b.Length) -and $shown -lt $Max; $i++) {
    if ($a[$i] -ne $b[$i]) { '0x{0:X5}: {1:X2} {2:X2}' -f $i, $a[$i], $b[$i]; $shown++ }
}
