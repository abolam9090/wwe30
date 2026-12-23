@echo off
setlocal
cd /d "%~dp0" || exit /b 1
where pwsh.exe >nul 2>nul
if errorlevel 1 (
 echo PowerShell 7 is required. See README.txt for the official installer.
 pause
 exit /b 1
)
echo.
echo   AimWalk 1.4   /   English Steam and GOG   /   3DD 1.60
echo.
echo   1   Check your 3DD folder
echo   2   Build locally from the author's pinned source on GitHub
echo   3   Install your local build
echo   4   Restore the stock renderer
echo   5   Exit
echo.
choice /c 12345 /n /m "Choose 1-5: "
if errorlevel 5 exit /b
if errorlevel 4 (set "task=Restore") else if errorlevel 3 (set "task=Install") else if errorlevel 2 (set "task=Build") else (set "task=Check")
pwsh.exe -NoLogo -NoProfile -File "%~dp0AimWalk.ps1" -Action %task%
if errorlevel 1 (
 echo Operation stopped. Read the message above and README.txt.
 pause
 exit /b 1
)
pause
exit /b 0
