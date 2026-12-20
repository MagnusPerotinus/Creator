# Runs creator.exe hidden with an input script after startup and
# prints the script's log lines (peek, notes, alerts, crashes). Used for the mouse/editor checks.
# Usage: run-script.ps1 -Script "peek 49F88`nbutton 1 160 55`nwait 300`nbutton 0 160 55`npeek 49F88" [-Fsel TAKE.SON]
param([Parameter(Mandatory)][string]$Script, [string]$Fsel = '', [string]$Root = '',
      [string]$Data = '', [switch]$NoStart, [switch]$All, [switch]$RequireSuccess,
      [ValidateRange(1,3600)][int]$WatchdogSeconds = 40)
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
$env:CREATOR_HIDDEN = '1'; $env:CREATOR_DATA = $Data; $env:CREATOR_EVENT_LIMIT = '0'
$env:CREATOR_WATCHDOG = [string]$WatchdogSeconds
if ($Fsel -ne '') { $env:CREATOR_FSEL = $Fsel } else { Remove-Item Env:CREATOR_FSEL -ErrorAction SilentlyContinue }
$base = 'startup'
if ($NoStart) { $base = 'wait 100' }
$file = Join-Path $build 'run-script.txt'
Set-Content $file ("$base`n$Script`nquit" -replace '\\n', "`n") -Encoding ascii
$env:CREATOR_INPUT_SCRIPT = $file
Push-Location $build
& $program | Out-Null
$code = $LASTEXITCODE
Pop-Location
Remove-Item Env:CREATOR_INPUT_SCRIPT
$log = Get-Content (Join-Path $build 'creator-stubs.log')
# An input script can save its output successfully and still crash at shutdown.
if ($RequireSuccess -and ($code -ne 0 -or ($log | Select-String 'CRASH|HANG|STACK SMASH' -Quiet))) {
    $reason = $log | Select-String 'script: .*failed at |script: invalid ' | Select-Object -Last 1
    throw "Creator failed (exit $code). $reason See $build\creator-stubs.log"
}
if (-not $NoStart -and $code -eq 0 -and -not ($log -match 'script: ready startup main')) {
    throw "Startup did not finish. Check the build and $build\creator-stubs.log"
}
if ($All) { $log } else { $log | Select-String 'peek|form_alert|CRASH|HANG|STACK SMASH|script|first call' | ForEach-Object { $_.Line } }
"exit $code"
