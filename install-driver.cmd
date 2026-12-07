@echo off
setlocal
rem Applies only to this PowerShell process; no persistent execution policy change.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0install-driver.ps1" %*
set "CLICKER_INSTALL_RESULT=%errorlevel%"
echo.
if not "%CLICKER_INSTALL_RESULT%"=="0" echo Setup did not complete. A policy error means the script never started; read the message above. See drivers\install-output.txt only if the installer actually ran.
if "%CLICKER_INSTALL_RESULT%"=="0" echo Setup finished or an existing installation was detected. Follow the status shown above; do not reinstall a running driver.
pause
exit /b %CLICKER_INSTALL_RESULT%
