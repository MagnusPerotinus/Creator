# Turns the PROFILE lines of tests\build\scripts\creator-stubs.log (CREATOR_PROFILE=ms) into function names with addr2line.
# Usage: profile-names.ps1 [-Log tests\build\scripts\creator-stubs.log] [-Exe build\creator.exe]
param([string]$Log = '', [string]$Exe = '')
if (!$Log) { $Log = Join-Path $PSScriptRoot 'build\scripts\creator-stubs.log' }
if (!$Exe) { $Exe = Join-Path $PSScriptRoot '..\build\creator.exe' }
$addr2line = 'C:\msys64\ucrt64\bin\addr2line.exe'
$header = & 'C:\msys64\ucrt64\bin\objdump.exe' -p $Exe | Select-String '^ImageBase\s+([0-9A-Fa-f]+)'
$loaded = Select-String -Path $Log -Pattern 'Creator x64 image base 0x([0-9A-Fa-f]+)' | Select-Object -Last 1
if (-not $header -or -not $loaded) { throw 'Missing x64 image base or executable' }
$preferred = [Convert]::ToInt64($header.Matches[0].Groups[1].Value,16)
$base = [Convert]::ToInt64($loaded.Matches[0].Groups[1].Value,16)
$names = @{}
foreach ($line in Get-Content $Log | Select-String 'PROFILE') {
    if ($line.Line -notmatch 'PROFILE\s+(\d+): (.*)') { $line.Line.Trim(); continue }
    $count = $Matches[1]
    $addresses = @($Matches[2] -split ' ' | Where-Object { $_ -match '^0x[0-9A-Fa-f]+$' } |
        ForEach-Object { [Convert]::ToInt64($_.Substring(2),16) - $base } |
        Where-Object { $_ -ge 0 -and $_ -lt 0x10000000 } |
        ForEach-Object { '0x{0:X}' -f ($preferred + $_) })
    $missing = @($addresses | Where-Object { -not $names.ContainsKey($_) })
    if ($missing) {
        $out = & $addr2line -f -C -e $Exe @missing
        for ($i = 0; $i -lt $missing.Count; $i++) { $names[@($missing)[$i]] = $out[2 * $i] }
    }
    # be<T> accessors and unnamed code say little: left out
    $chain = $addresses | ForEach-Object { $names[$_] } | Where-Object { $_ -notmatch '^(\?\?|ZNK?2be)' } |
             ForEach-Object { if ($_ -match '^Z(\d+)(.*)$') { $Matches[2].Substring(0, [int]$Matches[1]) } else { $_ } }
    '{0,6} {1}' -f $count, ($chain -join ' < ')
}
