@echo off
setlocal
powershell.exe -NoProfile -File "%~dp0install-driver.ps1"
set "CLICKER_INSTALL_RESULT=%errorlevel%"
echo.
if not "%CLICKER_INSTALL_RESULT%"=="0" echo Driver installation did not complete. Check the displayed message or drivers\install-output.txt.
if "%CLICKER_INSTALL_RESULT%"=="0" echo Restart Windows manually before using the driver backend.
pause
exit /b %CLICKER_INSTALL_RESULT%
