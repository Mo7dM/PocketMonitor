@echo off
rem Double-click to remove ScreenToPhone from Premiere Pro.
if not exist "%~dp0installer.ps1" goto notextracted
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0installer.ps1" -Uninstall %*
if errorlevel 1 pause
exit /b %errorlevel%

:notextracted
echo.
echo  installer.ps1 is missing next to Uninstall.cmd.
echo  Extract the whole zip first ("Extract All..."), then run Uninstall.cmd.
echo.
pause
exit /b 1
