# Click sweep (bug sweep of every button): hidden runs of creator.exe that click a grid of points on the page
# after the start-up, one run per grid row. After each click Return is pressed (it closes most dialogs and
# alerts), so the next click meets the page again. Writes tests\build\scripts\sweep\<name>.csv: row, exit code, crashes and
# hangs, the alerts seen and the stub calls that the start-up alone does not make.
# Usage: click-sweep.ps1 [-Button 1|2] [-StepX 16] [-StepY 12] [-Top 22] [-Bottom 396] [-Setup "script lines"] [-Name left]
#   -Button 2   the right mouse button
#   -Setup      script lines run before the clicks of each row (for example a menu entry that opens an editor)
param([int]$Button = 1, [int]$StepX = 16, [int]$StepY = 12, [int]$Top = 22, [int]$Bottom = 396, [string]$Setup = '',
      [string]$Name = 'left', [string]$Fsel = '', [string]$Root = '',
      [string]$Data = '')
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
$sweep = Join-Path $build 'sweep'
New-Item -ItemType Directory -Force $sweep | Out-Null
$env:CREATOR_HIDDEN = '1'; $env:CREATOR_DATA = $Data; $env:CREATOR_EVENT_LIMIT = '0'
$env:CREATOR_WATCHDOG = '40'
if ($Fsel -ne '') { $env:CREATOR_FSEL = $Fsel } else { Remove-Item Env:CREATOR_FSEL -ErrorAction SilentlyContinue }
function Start-Run($script) {
    $file = Join-Path $sweep 'script.txt'
    Set-Content $file ($script -replace '\\n', "`n") -Encoding ascii
    $env:CREATOR_INPUT_SCRIPT = $file
    Push-Location $build
    & $program | Out-Null
    $code = $LASTEXITCODE
    Pop-Location
    return $code
}
$base = "startup"
if ($Setup -ne '') { $base += "`n$Setup" }
if ((Start-Run "$base`nquit") -ne 0 -or
    -not (Select-String -LiteralPath (Join-Path $build 'creator-stubs.log') -Pattern 'script: ready startup main' -Quiet)) {
    throw 'Creator did not reach the main page. Check the build and creator-stubs.log.'
}
$known = Get-Content (Join-Path $build 'creator-stubs.log') | Select-String 'first call:' | ForEach-Object { ($_.Line -split 'first call: ')[1] }
$report = @()
for ($y = $Top; $y -le $Bottom; $y += $StepY) {
    $lines = @($base)
    for ($x = 8; $x -lt 640; $x += $StepX) {
        $lines += "move $x $y", 'wait 60', "button $Button $x $y", 'wait 120', "button 0 $x $y", 'wait 250', 'key 1C0D', 'wait 200'
    }
    $lines += "shot sweep\$Name-$y.bmp", 'quit'
    $code = Start-Run ($lines -join "`n")
    $log = Get-Content (Join-Path $build 'creator-stubs.log')
    $alerts = ($log | Select-String 'form_alert' | ForEach-Object { ($_.Line.Trim() -replace '^form_alert ', '') } | Sort-Object -Unique) -join ' / '
    $problems = ($log | Select-String 'CRASH|HANG|STACK SMASH|script: .*failed at |script: invalid ' -CaseSensitive | ForEach-Object { $_.Line.Trim().Substring(0, [Math]::Min(110, $_.Line.Trim().Length)) }) -join ' / '
    $stubs = ($log | Select-String 'first call:' | ForEach-Object { ($_.Line -split 'first call: ')[1] } | Where-Object { $known -notcontains $_ }) -join ', '
    $report += [pscustomobject]@{ row = $y; exit = $code; problems = $problems; alerts = $alerts; stubs = $stubs }
    Write-Output ("row {0} exit {1} {2}" -f $y, $code, $problems)
}
$report | Export-Csv (Join-Path $sweep "$Name.csv") -NoTypeInformation -Delimiter ';'
Remove-Item Env:CREATOR_INPUT_SCRIPT
