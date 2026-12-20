# Native x64 clang-tidy with the GCC include paths from MSYS2 UCRT64.
# Usage: tidy.ps1 [-Paths src\win,src\start] [-Summary] [-Fix]
#   -Summary  only the number of findings per check and per folder
#   -Fix      lets clang-tidy apply the fixes it offers (review them: git diff)
param([string[]]$Paths = @('src\win', 'src\start', 'src\runtime', 'src\app\c17', 'tests'), [switch]$Summary, [switch]$Fix, [string]$Checks = '',
      [string]$Root = '')
if (!$Root) { $Root = Split-Path $PSScriptRoot -Parent }
$tidy = 'C:\msys64\ucrt64\bin\clang-tidy.exe'
$build = Join-Path $Root 'tests\build\Debug'
if (-not (Test-Path (Join-Path $build 'compile_commands.json'))) { throw 'Run build.cmd -Test first to create the Debug compilation database.' }
# the include folders of the UCRT64 g++ (written once to build\gcc-includes.txt)
$includes = Join-Path $build 'gcc-includes.txt'
if (-not (Test-Path $includes) -or -not (Select-String -Path $includes -Pattern "ucrt64" -Quiet)) {
    $env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
    $verbose = @(cmd /c 'echo. | g++ -E -x c++ - -v 2>&1')
    $inside = $false
    $verbose | ForEach-Object { if ($_ -match 'End of search') { $inside = $false }; if ($inside) { $_.Trim() }; if ($_ -match 'search starts here') { $inside = $true } } |
        Set-Content $includes -Encoding ascii
}
$arguments = @('--extra-arg=-nostdinc++', '--extra-arg=-Wno-unknown-warning-option',
               '--extra-arg=-Wno-everything')
foreach ($folder in Get-Content $includes) {   # (gcc's own intrinsics headers do not parse in clang: clang uses its own)
    if ($folder -match 'lib/gcc/[^/]+/[\d.]+/include(-fixed)?$') { continue }
    if ($folder.Trim() -and -not $folder.StartsWith('#')) { $arguments += "--extra-arg=-isystem$($folder.Trim())" } }
if ($Fix) { $arguments += '--fix' }
if ($Checks) { $arguments += "--checks=-*,$Checks" }
# Most .c files are GNU C++. Follow the compiler mode recorded by CMake.
# The C++ wrapper for stdatomic.h hides C17 memory orders in pure C units.
$cSources = @{}
foreach ($entry in (Get-Content -Raw (Join-Path $build 'compile_commands.json') | ConvertFrom-Json)) {
    if ($entry.command -match ' -std=c17 ') {
        $cSources[[IO.Path]::GetFullPath($entry.file)] = $true
    }
}
$cArguments = @($arguments | Where-Object { $_ -notmatch 'include/c\+\+|nostdinc\+\+' })
# Ignore CMake compiler probes and all generated test output.
$files = foreach ($path in $Paths) {
    Get-ChildItem (Join-Path $Root $path) -Recurse -Include *.c, *.cpp |
        Where-Object { $_.FullName -notlike '*\tests\build\*' }
}
$findings = [System.Collections.ArrayList]@()
foreach ($file in $files) {
    $options = if ($cSources.ContainsKey($file.FullName)) { $cArguments } else { $arguments }
    $output = & $tidy -p $build @options --quiet $file.FullName 2>$null
    foreach ($line in $output) {
        if ($line -match '^(.+?):(\d+):(\d+): (warning|error): (.+) \[([\w\-.,]+)\]$') {
            [void]$findings.Add([pscustomobject]@{ File = $Matches[1]; Line = [int]$Matches[2]; Check = $Matches[6]; Text = $Matches[5] })
        }
    }
    if (-not $Summary) { $output | Where-Object { $_ -match ': (warning|error): ' } }
}
$own = @($findings | Where-Object { $_.File -like "$Root*" -and $_.File -notmatch '\\include\\(functions|globals|creator_types)\.h$' } |
    Sort-Object File, Line, Check -Unique)
"tidy: $($own.Count) findings in $($files.Count) files"
$own | Group-Object Check | Sort-Object Count -Descending | ForEach-Object { '{0,6}  {1}' -f $_.Count, $_.Name }
'per folder:'
$own | Group-Object { (Split-Path (Resolve-Path -Relative $_.File) -Parent) } | Sort-Object Count -Descending |
    ForEach-Object { '{0,6}  {1}' -f $_.Count, $_.Name }
