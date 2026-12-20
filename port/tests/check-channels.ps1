# Optional end-to-end recording and channel routing probe. No physical devices.
param([string]$Program = '')
if (!$Program) { $Program = Join-Path $PSScriptRoot '..\build-release\creator.exe' }
$ErrorActionPreference = 'Stop'
$programPath = (Resolve-Path -LiteralPath $Program).Path
$base = [IO.Directory]::CreateDirectory((Join-Path $PSScriptRoot 'build')).FullName
$work = Join-Path $base ('channels-' + [Guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($work) | Out-Null
$scriptFile = Join-Path $work 'commands.txt'
$log = Join-Path $work 'midi.log'
$song = Join-Path $work 'ROUTES.SON'

function Invoke-ChannelRun([string[]]$Commands) {
    $lines = @('startup') + $Commands + @('quit')
    Set-Content -LiteralPath $scriptFile -Value $lines -Encoding ascii
    if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log }
    $start = [Diagnostics.ProcessStartInfo]::new($programPath)
    $start.WorkingDirectory = $work
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $envMap = $start.EnvironmentVariables
    foreach ($key in @($envMap.Keys)) {
        if ($key -like 'CREATOR_*') { $envMap.Remove($key) }
    }
    $settings = @{
        APPDATA=$work; CREATOR_DATA=$work; CREATOR_HIDDEN='1'; CREATOR_FSEL='ROUTES.SON'
        CREATOR_INPUT_SCRIPT=$scriptFile; CREATOR_WATCHDOG='40'; CREATOR_EVENT_LIMIT='0'
        CREATOR_MIDI_IN='-'; CREATOR_MIDI_OUT='-'; CREATOR_SOUND='0'; CREATOR_MIDI_LOG=$log
    }
    foreach ($key in $settings.Keys) { $envMap[$key] = $settings[$key] }
    $process = [Diagnostics.Process]::Start($start)
    try {
        if (!$process.WaitForExit(50000)) { $process.Kill(); $process.WaitForExit(); throw 'Creator timeout' }
        if ($process.ExitCode) { throw "Creator failed with exit $($process.ExitCode)" }
    } finally { $process.Dispose() }
    foreach ($line in Get-Content -LiteralPath $log) {
        if ($line -match '^ERROR:') { throw $line }
        if ($line -match '^out ([A-F]) ([89][0-9A-F]) ([0-9A-F]{2}) ([0-9A-F]{2})$' -and $Matches[3] -ne '54') {
            if ($Matches[1] -ne 'A') { throw 'Unexpected output port' }
            "$($Matches[2]) $($Matches[3]) $($Matches[4])"
        }
    }
}

function Get-TestEvents([int]$Channel = 0, [bool]$Filtered = $false) {
    for ($i = 0; $i -lt 16; ++$i) {
        if ($Filtered -and ($i + 1) -ne $Channel) { continue }
        $dest = if ($Channel) { $Channel - 1 } else { $i }
        '{0:X2} {1:X2} 20' -f (0x90 + $dest), (48 + $i)
        '{0:X2} {1:X2} 40' -f (0x80 + $dest), (48 + $i)
    }
}

try {
    $events = @(Get-TestEvents)
    $commands = @('key 662A','wait 3000')
    foreach ($event in $events) { $commands += @("midiin 0 $event",'wait 100') }
    $commands += @('wait 200','key 720D','wait 1000','savesong new')
    $thru = @(Invoke-ChannelRun $commands)
    if (($thru -join ',') -ne ((Get-TestEvents 1) -join ',')) { throw 'MIDI Thru differs from A1' }
    $saved = [IO.File]::ReadAllBytes($song)
    $track = 0
    foreach ($i in 0x480..0x483) { $track = $track * 256 + $saved[$i] }
    if ($track -le 0 -or $track + 44 -ge $saved.Length -or $saved[$track+3] -ne 1) {
        throw 'Missing A1 track'
    }
    $recorded = for ($i = $track + 44; $i + 5 -lt $saved.Length; $i += 6) {
        if ($saved[$i] -ge 128) { continue }
        if (($saved[$i+1] -band 15) -eq 15 -and $saved[$i+2] -eq 255 -and $saved[$i+3] -eq 255) { break }
        $status = ($saved[$i+1] -band 240) -bor ($saved[$i+5] -band 15)
        '{0:X2} {1:X2} {2:X2}' -f $status, $saved[$i], ($saved[$i+4] -shr 1)
    }
    if (($recorded -join ',') -ne ($events -join ',')) { throw 'Saved MIDI events differ' }
    foreach ($channel in 1,0,15,7) {
        $filtered = $channel -eq 7
        $data = $saved.Clone()
        $data[$track+3] = $channel
        if ($filtered) { $data[$track] = $data[$track] -bor 2 }
        [IO.File]::WriteAllBytes($song, $data)
        $actual = @(Invoke-ChannelRun @('loadsong','wait 300','key 7030','wait 6200','key 720D','wait 600'))
        $expected = @(Get-TestEvents $channel $filtered)
        if (($actual -join ',') -ne ($expected -join ',')) { throw "Playback differs on channel $channel" }
        "Channel $channel, filter $filtered, $($actual.Count) ordered messages passed"
    }
} finally {
    $actualFolder = (Resolve-Path -LiteralPath $work).Path
    if ((Split-Path $actualFolder -Parent) -eq $base -and (Split-Path $actualFolder -Leaf) -match '^channels-[a-f0-9]{32}$') {
        Remove-Item -LiteralPath $actualFolder -Recurse -Force
    }
}
