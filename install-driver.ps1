param([string]$DriverDirectory = '')
$ErrorActionPreference = 'Stop'
if (!$DriverDirectory) { $DriverDirectory = Join-Path $PSScriptRoot 'drivers' }
$DriverDirectory = [IO.Path]::GetFullPath($DriverDirectory)
if (![Environment]::Is64BitOperatingSystem) { throw 'Only Windows x64 is supported.' }
$systemDirectory = Join-Path $env:WINDIR 'System32'
if ([IntPtr]::Size -eq 4) { $systemDirectory = Join-Path $env:WINDIR 'Sysnative' }
$keyboardDriver = Join-Path $systemDirectory 'drivers\keyboard.sys'
$mouseDriver = Join-Path $systemDirectory 'drivers\mouse.sys'
$keyboardFilter = Get-ItemProperty -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e96b-e325-11ce-bfc1-08002be10318}' -ErrorAction SilentlyContinue
$mouseFilter = Get-ItemProperty -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e96f-e325-11ce-bfc1-08002be10318}' -ErrorAction SilentlyContinue
$existingFiles = (Test-Path -LiteralPath $keyboardDriver) -and (Test-Path -LiteralPath $mouseDriver)
$sameDrivers = $false
if ($existingFiles) {
    $sameDrivers = (Get-FileHash -LiteralPath $keyboardDriver -Algorithm SHA256).Hash -eq '2CB5EC142CFAC879BCE4A2F9549258DB972AEBBD24F4551B6B748B464EB7DBA9' -and
        (Get-FileHash -LiteralPath $mouseDriver -Algorithm SHA256).Hash -eq '0F12D47D01864CA5E1EB663A52B3D2C060521E57B68FF99D70E7F01506E400F9'
}
if ($sameDrivers -and @($keyboardFilter.UpperFilters) -contains 'keyboard' -and @($mouseFilter.UpperFilters) -contains 'mouse') {
    Write-Host 'The expected Interception drivers and filter configuration are already installed. No installation or UAC request was repeated.'
    $pendingRestart = $null
    $existingResult = Join-Path $DriverDirectory 'install-result.json'
    if (Test-Path -LiteralPath $existingResult) {
        try {
            $record = Get-Content -LiteralPath $existingResult -Raw | ConvertFrom-Json
            if ($record.installerExitCode -eq 0 -and $record.completedAtUtc) {
                $installedAt = [DateTimeOffset]::Parse($record.completedAtUtc).UtcDateTime
                $os = Get-CimInstance Win32_OperatingSystem -ErrorAction Stop
                $pendingRestart = $os.LastBootUpTime.ToUniversalTime() -lt $installedAt
            }
        } catch { Write-Host 'The reboot status could not be determined from the previous result.' }
    }
    if ($pendingRestart -eq $true) { Write-Host 'A reboot is still required. Restart Windows manually, then use Detect in MouseClicker.' }
    elseif ($pendingRestart -eq $false) { Write-Host 'Windows has restarted after installation. Open MouseClicker, select Driver Interception, then click Detect; connection and game compatibility are separate checks.' }
    else { Write-Host 'If Windows has not restarted since installation, restart manually. Otherwise open MouseClicker and detect the driver connection.' }
    return
}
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
    } catch {
        $errorCode = $_.Exception.NativeErrorCode
        if (!$errorCode -and $_.Exception.InnerException) { $errorCode = $_.Exception.InnerException.NativeErrorCode }
        if ($errorCode -eq 1223) { throw 'Administrator approval was cancelled. The installer was not run.' }
        throw ('The elevated installer could not be launched: ' + $_.Exception.Message)
    }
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
