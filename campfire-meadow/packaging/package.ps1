param(
    [string]$OutDir = "$PSScriptRoot\dist"
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$bin  = Join-Path $root 'build\bin'
$exe  = Join-Path $bin 'CampfireMeadow.exe'
if (-not (Test-Path $exe)) { throw "missing $exe, build first" }

$stamp = Join-Path $OutDir 'CampfireMeadow'
if (Test-Path $stamp) { Remove-Item $stamp -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stamp | Out-Null

Copy-Item $exe $stamp
foreach ($d in 'assets', 'shaders') {
    Copy-Item (Join-Path $bin $d) $stamp -Recurse
}
Get-ChildItem (Join-Path $bin '*.dll') -ErrorAction SilentlyContinue | Copy-Item -Destination $stamp

# VC++ 运行库，避免对方未安装 Redistributable
$crt = 'D:\Program Files (x86)\MSVC\VC\Redist\MSVC\14.51.36231\x64\Microsoft.VC145.CRT'
if (Test-Path $crt) {
    Copy-Item (Join-Path $crt '*.dll') $stamp
} else {
    Write-Warning "VC++ redist not found at $crt, receiver needs the x64 Redistributable installed"
}

Copy-Item (Join-Path $PSScriptRoot 'RUN.txt') $stamp
$previewNames = @{
    'twilight-lighting-comparison.jpg' = 'preview-twilight.jpg'
    'weather-matrix.jpg' = 'preview-weather-matrix.jpg'
    'teton-terrain-comparison.jpg' = 'preview-terrain.jpg'
    'rain-reflections.jpg' = 'preview-rain.jpg'
}
foreach ($name in $previewNames.Keys) {
    $preview = Join-Path $root "previews\$name"
    if (Test-Path -LiteralPath $preview -PathType Leaf) {
        Copy-Item -LiteralPath $preview -Destination (Join-Path $stamp $previewNames[$name])
    }
}

$zip = Join-Path $OutDir 'CampfireMeadow-win64.zip'
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path $stamp -DestinationPath $zip -CompressionLevel Optimal

$size = [math]::Round((Get-Item $zip).Length / 1MB, 1)
Write-Host "packed $zip ($size MB)"
