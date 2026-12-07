@echo off
setlocal
rem Applies only to this PowerShell process; no persistent execution policy change.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0prepare-driver.ps1" %*
set "CLICKER_PREPARE_RESULT=%errorlevel%"
echo.
if not "%CLICKER_PREPARE_RESULT%"=="0" echo Preparation did not complete. Read the error above; no driver was installed by this preparation step.
if "%CLICKER_PREPARE_RESULT%"=="0" echo Dependencies are ready. Run install-driver.cmd only if the optional driver is not already installed.
pause
exit /b %CLICKER_PREPARE_RESULT%
