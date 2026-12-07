param(
    [ValidatePattern('^\d+\.\d+\.\d+(?:-[A-Za-z0-9.-]+)?$')]
    [string]$Version = '1.4.1',
    [string]$BinaryPath = '',
    [string]$OutputDirectory = ''
)
$ErrorActionPreference = 'Stop'
if (!$BinaryPath) { $BinaryPath = Join-Path $PSScriptRoot 'artifacts\MouseClicker.exe' }
if (!(Test-Path -LiteralPath $BinaryPath -PathType Leaf)) { throw '请先运行 build.ps1 -NoDeploy，或通过 -BinaryPath 指定编译结果。' }
if (!$OutputDirectory) { $OutputDirectory = Join-Path $PSScriptRoot 'artifacts\release' }
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
$archive = Join-Path $OutputDirectory "MouseClicker-v$Version-windows-x64.zip"
if (Test-Path -LiteralPath $archive) { throw "输出已存在，请通过 -OutputDirectory 指定新的目录：$archive" }
[IO.Directory]::CreateDirectory($OutputDirectory) | Out-Null
$staging = Join-Path $PSScriptRoot "artifacts\package\MouseClicker-v$Version-windows-x64"
[IO.Directory]::CreateDirectory($staging) | Out-Null
$executable = Join-Path $OutputDirectory 'MouseClicker.exe'
Copy-Item -LiteralPath $BinaryPath -Destination $executable -Force
Copy-Item -LiteralPath $executable -Destination (Join-Path $staging 'MouseClicker.exe') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'examples\MouseClicker.ini.example') -Destination (Join-Path $staging 'MouseClicker.ini') -Force
foreach ($name in @('README.md','README.en.md','LICENSE','CHANGELOG.md','CONTRIBUTING.md','THIRD_PARTY.md','prepare-driver.ps1','prepare-driver.cmd','install-driver.ps1','install-driver.cmd')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination (Join-Path $staging $name) -Force
}
[IO.Directory]::CreateDirectory((Join-Path $staging 'docs')) | Out-Null
foreach ($name in @('USAGE.md','BUILDING.md','KNOWN_ISSUES.md','DRIVER.md')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot "docs\$name") -Destination (Join-Path $staging "docs\$name") -Force
}
$names = @('MouseClicker.exe','MouseClicker.ini','README.md','README.en.md','LICENSE','CHANGELOG.md','CONTRIBUTING.md','THIRD_PARTY.md','prepare-driver.ps1','prepare-driver.cmd','install-driver.ps1','install-driver.cmd','docs/USAGE.md','docs/BUILDING.md','docs/KNOWN_ISSUES.md','docs/DRIVER.md')
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::Open($archive,[IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($name in $names) { [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Join-Path $staging $name),$name,[IO.Compression.CompressionLevel]::Optimal) | Out-Null }
} finally { $zip.Dispose() }
$checksums = @($archive,$executable) | ForEach-Object {
    $hash = Get-FileHash -LiteralPath $_ -Algorithm SHA256
    $hash.Hash.ToLowerInvariant() + '  ' + [IO.Path]::GetFileName($_)
}
[IO.File]::WriteAllLines((Join-Path $OutputDirectory 'SHA256SUMS.txt'),$checksums,[Text.Encoding]::ASCII)
Get-Item -LiteralPath $archive,$executable,(Join-Path $OutputDirectory 'SHA256SUMS.txt') | Select-Object Name,Length
