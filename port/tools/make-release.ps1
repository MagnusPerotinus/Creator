# Build, test and package the standalone Windows x64 app and its documentation.
# Usage: make-release.ps1 [-Version 1.0.0]
param([ValidatePattern('^[0-9]+\.[0-9]+\.[0-9]+(?:-[A-Za-z0-9][A-Za-z0-9.-]*)?$')]
      [string]$Version = '1.0.0', [string]$Root = '')
$ErrorActionPreference = 'Stop'
if (!$Root) { $Root = Split-Path $PSScriptRoot -Parent }
$Root = (Resolve-Path -LiteralPath $Root).Path
$repo = Split-Path $Root -Parent
$name = "CreatorPort-$Version-win-x64"
$out = Join-Path $repo "release\$name"
$zip = "$out.zip"
if ((Test-Path -LiteralPath $out) -or (Test-Path -LiteralPath $zip)) {
    throw "Release $name already exists. Choose a new version."
}
$build = Join-Path $Root 'build-release'
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Root 'build.ps1') -Release -Test
if ($LASTEXITCODE) { throw 'Release build or tests failed' }
$exe = Join-Path $build 'creator.exe'
New-Item -ItemType Directory -Path $out | Out-Null
$gui = Join-Path $out 'creator.exe'
Copy-Item -LiteralPath $exe -Destination $gui

Copy-Item (Join-Path $repo 'docs\Creator-Tutorial.html') $out
Copy-Item -LiteralPath (Join-Path $repo 'docs\Creator-Technical Manual.pdf') -Destination $out

# Keep local file times out of the ZIP. The same version, files
# and .NET compression implementation should reproduce the same bytes.
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$files = [string[]](Get-ChildItem -LiteralPath $out -File).Name
[Array]::Sort($files, [StringComparer]::Ordinal)
$stamp = [DateTimeOffset]::new(1980, 1, 1, 0, 0, 0, [TimeSpan]::Zero)
$archive = [IO.Compression.ZipFile]::Open($zip, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($file in $files) {
        $entry = $archive.CreateEntry("$name/$file", [IO.Compression.CompressionLevel]::Optimal)
        $entry.LastWriteTime = $stamp
        $inputFile = [IO.File]::OpenRead((Join-Path $out $file))
        try {
            $stream = $entry.Open()
            try { $inputFile.CopyTo($stream) } finally { $stream.Dispose() }
        } finally {
            $inputFile.Dispose()
        }
    }
} finally {
    $archive.Dispose()
}
# Verify the exact distribution, including embedded help and a song round trip.
& (Join-Path $Root 'tests\check-package.ps1') -Archive $zip
Get-ChildItem $out | ForEach-Object { '{0,10:N0}  {1}' -f $_.Length, $_.Name }
'{0,10:N0}  {1}' -f (Get-Item $zip).Length, $zip
'SHA-256 of creator.exe: ' + (Get-FileHash (Join-Path $out 'creator.exe')).Hash
'SHA-256 of archive: ' + (Get-FileHash -LiteralPath $zip).Hash
