param([string]$DriverDirectory = '')
$ErrorActionPreference = 'Stop'
if (!$DriverDirectory) { $DriverDirectory = Join-Path $PSScriptRoot 'drivers' }
$DriverDirectory = [IO.Path]::GetFullPath($DriverDirectory)
$archive = Join-Path $DriverDirectory 'Interception-v1.0.1.zip'
$installer = Join-Path $DriverDirectory 'upstream-v1.0.1\Interception\command line installer\install-interception.exe'
if (!(Test-Path -LiteralPath $installer)) { throw 'Run prepare-driver.ps1 first. No system changes were made.' }
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne 'AD038963D6413055765128B0B931F6E765147C9916DBA79E65D872B261F9AF10') { throw 'Archive hash mismatch. Installation blocked.' }
if ((Get-FileHash -LiteralPath $installer -Algorithm SHA256).Hash -ne 'E137863A79DA797F08E7A137280FF2A123809044A888FD75CE9C973198915ABE') { throw 'Installer hash mismatch. Installation blocked.' }
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
$outputLog = Join-Path $DriverDirectory 'install-output.txt'
$resultPath = Join-Path $DriverDirectory 'install-result.json'
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host 'Administrator approval is required to install the upstream keyboard and mouse filter drivers.'
    try {
        $elevated = Start-Process -FilePath $installer -ArgumentList '/install' -WorkingDirectory (Split-Path $installer) -Verb RunAs -WindowStyle Hidden -PassThru -Wait
        $code = $elevated.ExitCode
        @('Elevated upstream installer was launched directly.','Console text is unavailable across the UAC boundary.',"Upstream exit code: $code") | Out-File -LiteralPath $outputLog -Encoding utf8
    } catch { throw ('Driver installation was not completed: ' + $_.Exception.Message) }
} else {
    $commandOutput = & $installer '/install' 2>&1
    $code = $LASTEXITCODE
    $commandOutput | Out-File -LiteralPath $outputLog -Encoding utf8
}
$result = [ordered]@{
    upstream = 'oblitum/Interception v1.0.1'
    installerExitCode = $code
    completedAtUtc = [DateTime]::UtcNow.ToString('o')
    rebootRequired = $true
    connectionVerified = $false
    outputLog = 'install-output.txt'
}
$result | ConvertTo-Json | Set-Content -LiteralPath $resultPath -Encoding utf8
if ($code -ne 0) { throw "Upstream installer returned $code. Read $outputLog. No automatic reboot was requested." }
Write-Host 'Upstream installer completed. Restart Windows manually, then select Driver Interception and click Detect in MouseClicker.'
