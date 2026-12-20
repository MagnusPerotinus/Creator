# Check only the three deliverables, then test the standalone program without adjacent files.
param([Parameter(Mandatory)][string]$Archive)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$repo = Split-Path $root -Parent
$zip = (Resolve-Path -LiteralPath $Archive).Path
$name = [IO.Path]::GetFileNameWithoutExtension($zip)
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
$program = Join-Path $root 'build-release\creator.exe'
$guide = Join-Path $repo 'docs\Creator-Tutorial.html'
$manual = Join-Path $repo 'docs\Creator-Technical Manual.pdf'
$files = @{
    'creator.exe' = $program
    'Creator-Tutorial.html' = $guide
    'Creator-Technical Manual.pdf' = $manual
}

# Require a 64-bit GUI build. No patching of the release executable is needed.
$bytes = [IO.File]::ReadAllBytes($program)
$pe = [BitConverter]::ToInt32($bytes, 0x3C)
if ($pe -lt 64 -or $pe + 94 -gt $bytes.Length -or
    [BitConverter]::ToUInt16($bytes, 0) -ne 0x5A4D -or
    [BitConverter]::ToUInt32($bytes, $pe) -ne 0x4550 -or
    [BitConverter]::ToUInt16($bytes, $pe + 4) -ne 0x8664 -or
    [BitConverter]::ToUInt16($bytes, $pe + 24) -ne 0x20B -or
    [BitConverter]::ToUInt16($bytes, $pe + 24 + 68) -ne 2) {
    throw 'Expected a Windows AMD64 GUI program.'
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$package = [IO.Compression.ZipFile]::OpenRead($zip)
try {
    if ($package.Entries.Count -ne $files.Count) { throw 'Unexpected release contents.' }
    foreach ($file in $files.Keys) {
        $entry = $package.GetEntry("$name/$file")
        if (!$entry -or !$entry.Length) { throw "Missing $file" }
        $stream = $entry.Open()
        try {
            $actual = (Get-FileHash -InputStream $stream).Hash
        } finally { $stream.Dispose() }
        $source = $files[$file]
        if ($actual -ne (Get-FileHash -LiteralPath $source).Hash) {
            throw "ZIP mismatch for $file"
        }
    }
} finally { $package.Dispose() }

# The verified build and the binary in the ZIP have identical hashes.
$work = Join-Path $PSScriptRoot 'build\package'
[IO.Directory]::CreateDirectory($work) | Out-Null
Push-Location -LiteralPath $work
try {
    foreach ($check in 'standalone','html_guide') {
        & cmake "-DPROGRAM=$program" "-DGUIDE=$guide" -P (Join-Path $PSScriptRoot "$check.cmake")
        if ($LASTEXITCODE) { throw "$check failed for $zip" }
    }
} finally { Pop-Location }
'Windows x64 GUI, ZIP contents and standalone checks passed.'
