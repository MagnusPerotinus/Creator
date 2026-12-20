# Contact sheets of screenshots: 3 x 3 per sheet at full ST size, each with its file name above it.
# Usage: contact-sheet.ps1 -Folder tests\build\scripts\tour -Pattern '*-a.bmp' -Out tests\build\scripts\tour\sheet
param([string]$Folder, [string]$Pattern = '*.bmp', [string]$Out)
Add-Type -AssemblyName System.Drawing
$files = Get-ChildItem (Join-Path $Folder $Pattern) | Sort-Object Name
$per = 9; $cols = 3; $w = 640; $h = 400; $label = 18
for ($sheet = 0; $sheet * $per -lt $files.Count; $sheet++) {
    $bitmap = New-Object Drawing.Bitmap ($cols * $w), (3 * ($h + $label))
    $g = [Drawing.Graphics]::FromImage($bitmap)
    $g.Clear([Drawing.Color]::DimGray)
    $font = New-Object Drawing.Font 'Consolas', 11
    for ($i = 0; $i -lt $per -and ($sheet * $per + $i) -lt $files.Count; $i++) {
        $file = $files[$sheet * $per + $i]
        $x = ($i % $cols) * $w; $y = [Math]::Floor($i / $cols) * ($h + $label)
        $image = [Drawing.Image]::FromFile($file.FullName)
        $g.DrawImage($image, $x, $y + $label, $w, $h)
        $image.Dispose()
        $g.DrawString($file.BaseName, $font, [Drawing.Brushes]::White, $x + 2, $y)
    }
    $g.Dispose()
    $name = '{0}-{1:D2}.png' -f $Out, ($sheet + 1)
    $bitmap.Save($name, [Drawing.Imaging.ImageFormat]::Png)
    $bitmap.Dispose()
    Write-Output $name
}
