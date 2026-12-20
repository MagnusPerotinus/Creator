# Run creator.exe hidden for each menu entry. Each run starts on the main page,
# opens the menu, verifies the highlight and clicks the entry. Screenshots before and after Return
# go to tests\build\scripts\tour\NNN-*.bmp. The report in tests\build\scripts\tour\report.csv includes the entry, exit code,
# alerts, failures and calls to stubs that the startup run does not make.
# Usage: menu-tour.ps1 [-First n] [-Last n]   (entry lines of port\tests\menu-items.csv)
param([int]$First = 0, [int]$Last = 9999, [string]$Only = '', [string]$ReportFile = 'report.csv', [string]$Root = '', [string]$Data = '')
if (!$Root) { $Root = Split-Path $PSScriptRoot -Parent }
$ErrorActionPreference = 'Stop'
$program = Join-Path $Root 'build\creator.exe'
$build = Join-Path $Root 'tests\build\scripts'
if (!$Data) { $Data = Join-Path $build 'data' }
[IO.Directory]::CreateDirectory($build) | Out-Null
if (!(Test-Path -LiteralPath $Data)) { [IO.Directory]::CreateDirectory($Data) | Out-Null }
if (!(Test-Path -LiteralPath $program)) { throw 'Build Creator in Debug mode first.' }
$env:APPDATA = [IO.Directory]::CreateDirectory((Join-Path $build 'profile')).FullName
$env:CREATOR_MIDI_IN = '-'
$env:CREATOR_MIDI_OUT = '-'
$env:CREATOR_SOUND = '0'
$tour = Join-Path $build 'tour'
New-Item -ItemType Directory -Force $tour | Out-Null
$items = Get-Content -LiteralPath (Join-Path $Root 'tests\menu-items.csv')
$env:CREATOR_HIDDEN = '1'; $env:CREATOR_DATA = $Data; $env:CREATOR_EVENT_LIMIT = '0'
$env:CREATOR_WATCHDOG = '25'
$skip = 'Desk Accessory|MIDI Ports|Quit|Format Disk|SOFT LINK|Learn SMPTE|SYNCHRONISATION|^-'
function Start-Run($script) {
    Set-Content (Join-Path $tour 'script.txt') $script -Encoding ascii
    $env:CREATOR_INPUT_SCRIPT = Join-Path $tour 'script.txt'
    Push-Location $build
    & $program | Out-Null
    $code = $LASTEXITCODE
    Pop-Location
    return $code
}
# the start-up run: its stub notes are the baseline
$base = "startup`npeek 13825A"
if ((Start-Run "$base`nquit") -ne 0 -or
    -not (Select-String -LiteralPath (Join-Path $build 'creator-stubs.log') -Pattern 'script: ready startup main' -Quiet)) {
    throw 'Creator did not reach the main page. Check the build and creator-stubs.log.'
}
$known = Get-Content (Join-Path $build 'creator-stubs.log') | Select-String 'first call:' | ForEach-Object { ($_.Line -split 'first call: ')[1] }
$report = @()
for ($n = $First; $n -le [Math]::Min($Last, $items.Count - 1); $n++) {
    $f = $items[$n] -split ';'
    if ($Only -ne '' -and (",$Only," -notmatch ",$n,")) { continue }
    if ($f[8] -match $skip -or ([Convert]::ToInt32($f[7], 16) -band 8)) { continue }
    $name = ('{0:D3}-{1}' -f $n, ($f[8] -replace '[^A-Za-z0-9]+', '_')).TrimEnd('_')
    # initial_layout disables object 158 until the event editor opens.
    $mode = if ($f[3] -eq '158') { ' disabled' } else { '' }
    $script = "$base`nmenuclick $($f[2]) $($f[4]) $($f[5]) $($f[3])$mode`nwait 2500`n" +
              "shot tour\$name-a.bmp`nkey 1C0D`nwait 4000`nshot tour\$name-b.bmp`nquit"
    $code = Start-Run $script
    $log = Get-Content (Join-Path $build 'creator-stubs.log')
    $alerts = ($log | Select-String 'form_alert' | ForEach-Object { ($_.Line.Trim() -replace '^form_alert ', '') }) -join ' / '
    $problems = ($log | Select-String 'CRASH|HANG|STACK SMASH|script: .*failed at |script: invalid ' -CaseSensitive | ForEach-Object { $_.Line.Trim().Substring(0, [Math]::Min(80, $_.Line.Trim().Length)) }) -join ' / '
    $stubs = ($log | Select-String 'first call:' | ForEach-Object { ($_.Line -split 'first call: ')[1] } | Where-Object { $known -notcontains $_ }) -join ', '
    $depth = ($log | Select-String 'peek 0x13825A = (\w+)' | Select-Object -First 1 | ForEach-Object { $_.Matches[0].Groups[1].Value })
    $report += [pscustomobject]@{ entry = "$($f[1]): $($f[8])"; file = $name; exit = $code; depth = $depth; alerts = $alerts; problems = $problems; stubs = $stubs }
    Write-Output ("{0} exit {1} {2} {3}" -f $name, $code, $problems, $alerts)
}
$csv = Join-Path $tour $ReportFile
if ($First -eq 0 -or -not (Test-Path $csv)) { $report | Export-Csv $csv -NoTypeInformation -Delimiter ';' }
else { $report | Export-Csv $csv -NoTypeInformation -Delimiter ';' -Append }
Remove-Item Env:CREATOR_INPUT_SCRIPT
