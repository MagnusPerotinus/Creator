# Builds the Creator port with the native Windows x64 MSYS2 UCRT64 toolchain.
# Usage: .\build.ps1 [-Clean] [-Test] [-Release]   (-Release: optimised build in build-release, see tools\make-release.ps1)
param([switch]$Clean, [switch]$Test, [switch]$Release)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$output = Join-Path $root $(if ($Release) { 'build-release' } else { 'build' })
$type = if ($Release) { 'Release' } else { 'Debug' }
# Keep compiler state out of the runnable folders. Normal builds do not need tests/.
$build = Join-Path $root $(if ($Test) { "tests\build\$type" } else { ".cmake\$type" })
$testing = if ($Test) { 'ON' } else { 'OFF' }
$toolchain = 'C:\msys64\ucrt64\bin'
$env:PATH = "$toolchain;$env:PATH"
$compiler = Join-Path $toolchain 'gcc.exe'
if ((& $compiler -dumpmachine) -ne 'x86_64-w64-mingw32') { throw 'Expected MSYS2 UCRT64 GCC' }
$configure = @('-S', $root, '-B', $build, '-G', 'Ninja', "-DCMAKE_BUILD_TYPE=$type", "-DBUILD_TESTING=$testing",
               "-DCMAKE_C_COMPILER:FILEPATH=$compiler", "-DCMAKE_CXX_COMPILER:FILEPATH=$toolchain\g++.exe")
# Discard incompatible generator state without removing songs, captures or logs.
$cache = Join-Path $build 'CMakeCache.txt'
if ($Clean -or ((Test-Path -LiteralPath $cache) -and
    -not (Select-String -LiteralPath $cache -Pattern '^CMAKE_C_COMPILER:[^=]+=.+[/\\]ucrt64[/\\]bin[/\\]gcc\.exe$' -Quiet))) {
    $configure += '--fresh'
}
cmake @configure
if ($LASTEXITCODE) { exit $LASTEXITCODE }
if ($Clean) {
    cmake --build $build --target clean
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
cmake --build $build
if ($LASTEXITCODE) { exit $LASTEXITCODE }
if ($Test) {
    ctest --test-dir $build --output-on-failure
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
# Publish only the program after a successful build and any requested tests.
[IO.Directory]::CreateDirectory($output) | Out-Null
Copy-Item -LiteralPath (Join-Path $build 'creator.exe') -Destination (Join-Path $output 'creator.exe') -Force
