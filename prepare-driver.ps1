param([string]$Destination = '')
$ErrorActionPreference = 'Stop'
if (![Environment]::Is64BitOperatingSystem) { throw 'Only Windows x64 is supported.' }
if (!$Destination) { $Destination = Join-Path $PSScriptRoot 'drivers' }
$Destination = [IO.Path]::GetFullPath($Destination)
$version = '1.0.1'
$archiveHash = 'AD038963D6413055765128B0B931F6E765147C9916DBA79E65D872B261F9AF10'
$dllHash = 'AB88164C11B1B48488772D4C3BFAA4509D5B0AE9DBC5A691DC4F96F0260443C8'
$installerHash = 'E137863A79DA797F08E7A137280FF2A123809044A888FD75CE9C973198915ABE'
$url = 'https://github.com/oblitum/Interception/releases/download/v1.0.1/Interception.zip'
[IO.Directory]::CreateDirectory($Destination) | Out-Null
$archive = Join-Path $Destination "Interception-v$version.zip"
if (!(Test-Path -LiteralPath $archive)) {
    Write-Host 'Downloading the unmodified Interception archive from its upstream GitHub release...'
    Invoke-WebRequest -Uri $url -OutFile $archive -UseBasicParsing
}
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $archiveHash) { throw 'Upstream archive hash mismatch. Existing file was preserved; no driver will be installed.' }
$unpacked = Join-Path $Destination "upstream-v$version"
if (!(Test-Path -LiteralPath $unpacked)) { Expand-Archive -LiteralPath $archive -DestinationPath $unpacked }
$upstream = Join-Path $unpacked 'Interception'
$dll = Join-Path $upstream 'library\x64\interception.dll'
$installer = Join-Path $upstream 'command line installer\install-interception.exe'
if ((Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash -ne $dllHash) { throw 'x64 library hash mismatch. No installation was attempted.' }
if ((Get-FileHash -LiteralPath $installer -Algorithm SHA256).Hash -ne $installerHash) { throw 'Installer hash mismatch. No installation was attempted.' }
$runtime = Join-Path $Destination 'interception.dll'
if (Test-Path -LiteralPath $runtime) {
    if ((Get-FileHash -LiteralPath $runtime -Algorithm SHA256).Hash -ne $dllHash) { throw 'A different interception.dll already exists. It was preserved; use a fresh destination folder.' }
} else { Copy-Item -LiteralPath $dll -Destination $runtime }
Write-Host "Prepared x64 library: $runtime"
Write-Host "Upstream licenses: $(Join-Path $upstream 'licenses')"
Write-Host 'Preparation does not install a driver. Read docs/DRIVER.md and the upstream licenses, then run install-driver.cmd if you accept the optional system driver.'
Write-Host 'The installer and DLL are not Authenticode-signed executables. The embedded x64 driver signatures were valid on the development host; the target OS may still reject loading them.'
