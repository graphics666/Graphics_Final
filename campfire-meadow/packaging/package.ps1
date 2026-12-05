param(
    [string]$OutDir = "$PSScriptRoot\dist",
    [string]$BinDir = "$PSScriptRoot\..\build\bin"
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$bin = (Resolve-Path -LiteralPath $BinDir).Path
$exe = Join-Path $bin 'CampfireMeadow.exe'
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {
    throw "Missing $exe. Build the x64 Release target first."
}

$dumpbin = (Get-Command dumpbin.exe -ErrorAction SilentlyContinue).Source
if (-not $dumpbin) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere -PathType Leaf) {
        $dumpbin = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
            -find 'VC\Tools\MSVC\**\bin\Hostx64\x64\dumpbin.exe' | Select-Object -First 1
    }
}
if (-not $dumpbin) {
    throw 'Could not find dumpbin.exe to check the portable executable.'
}

$inspection = & $dumpbin /nologo /headers /dependents $exe
if ($LASTEXITCODE -ne 0 -or -not ($inspection -match '^\s*8664\s')) {
    throw 'Expected a Windows x64 executable.'
}
$dependencies = @($inspection | ForEach-Object {
    if ($_ -match '^\s*([\w.-]+\.dll)\s*$') { $Matches[1] }
})
$windowsDlls = @(
    'kernel32.dll', 'user32.dll', 'gdi32.dll', 'shell32.dll', 'opengl32.dll',
    'cabinet.dll', 'advapi32.dll', 'ole32.dll', 'oleaut32.dll', 'imm32.dll',
    'dwmapi.dll', 'shlwapi.dll', 'winmm.dll', 'version.dll'
)
$unexpected = @($dependencies | Where-Object { $_ -notin $windowsDlls })
if (-not $dependencies.Count -or $unexpected.Count) {
    throw "Expected Windows system imports only. Unexpected imports: $($unexpected -join ', ')"
}
Write-Host "Windows imports: $($dependencies -join ', ')"

$entries = [ordered]@{
    'CampfireMeadow.exe' = $exe
    'RUN.txt' = Join-Path $PSScriptRoot 'RUN.txt'
}
foreach ($directory in 'assets', 'shaders') {
    $source = (Resolve-Path -LiteralPath (Join-Path $bin $directory)).Path
    $files = @(Get-ChildItem -LiteralPath $source -File -Recurse)
    if (-not $files.Count) { throw "No files in $source" }
    foreach ($file in $files) {
        $relative = $file.FullName.Substring($source.Length + 1).Replace('\', '/')
        $entries["$directory/$relative"] = $file.FullName
    }
}
$preview = Join-Path $root 'previews\twilight-lighting-comparison.jpg'
if (Test-Path -LiteralPath $preview -PathType Leaf) {
    $entries['preview-twilight.jpg'] = $preview
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$output = (Resolve-Path -LiteralPath $OutDir).Path
$zip = Join-Path $output 'CampfireMeadow-win64.zip'
$pending = Join-Path $output ("CampfireMeadow-" + [guid]::NewGuid().ToString('N') + ".tmp")
try {
    $archive = [IO.Compression.ZipFile]::Open($pending, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($entry in $entries.GetEnumerator()) {
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $archive, $entry.Value, "CampfireMeadow/$($entry.Key)", [IO.Compression.CompressionLevel]::Optimal
            )
        }
    } finally {
        $archive.Dispose()
    }
    if ([IO.File]::Exists($zip)) {
        [IO.File]::Replace($pending, $zip, [NullString]::Value)
    } else {
        [IO.File]::Move($pending, $zip)
    }
} finally {
    if (Test-Path -LiteralPath $pending -PathType Leaf) {
        Remove-Item -LiteralPath $pending
    }
}

$size = [math]::Round((Get-Item -LiteralPath $zip).Length / 1MB, 1)
Write-Host "Packed $zip ($size MiB)"
