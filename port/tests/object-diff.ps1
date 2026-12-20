# Compares the events of one object in two song memory dumps (port "dump" files or Hatari savebin files that
# start at the song header): prints the events that differ as "position status data1 data2".
# Usage: object-diff.ps1 -Before a.bin -After b.bin -Object 33 [-Show 40]
param([Parameter(Mandatory)][string]$Before, [Parameter(Mandatory)][string]$After, [Parameter(Mandatory)][int]$Object,
      [int]$Show = 40)

function Read-Long([byte[]]$Bytes, [int]$At) {
    ([int64]$Bytes[$At] -shl 24) -bor ([int64]$Bytes[$At + 1] -shl 16) -bor ([int64]$Bytes[$At + 2] -shl 8) -bor $Bytes[$At + 3]
}

function Get-Events([string]$File) {
    $song = [IO.File]::ReadAllBytes($File)
    $start = Read-Long $song (0x400 + 4 * $Object)
    $list = @()
    for ($at = $start + 0x2C; $at + 6 -le $song.Length; $at += 6) {
        $position = (Read-Long $song $at) -band 0xFFFFF
        if ($position -eq 0xFFFFF) { break }
        $list += '{0,6} {1:X2} {2:X2} {3:X2} {4:X2}' -f ($position - 0x1E00), ($song[$at + 1] -band 0xF0), $song[$at],
                 ($song[$at + 4] -shr 1), $song[$at + 5]
    }
    , $list
}

$a = Get-Events $Before; $b = Get-Events $After
"object ${Object}: $($a.Count) events before, $($b.Count) after"
$diff = @(Compare-Object $a $b -SyncWindow 1000)
"differing events: $($diff.Count)"
$diff | Select-Object -First $Show | ForEach-Object { "  $($_.SideIndicator) $($_.InputObject)" }
