@echo off
rem Double-click to install ScreenToPhone into Premiere Pro.
if not exist "%~dp0installer.ps1" goto notextracted
if not exist "%~dp0ScreenToPhone.prm" if not exist "%~dp0..\build\Release\ScreenToPhone.prm" goto notextracted
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0installer.ps1" %*
if errorlevel 1 pause
exit /b %errorlevel%

:notextracted
echo.
echo  The installer files are missing next to Install.cmd.
echo  If you opened the zip directly: right-click the zip, choose "Extract All...",
echo  then run Install.cmd from the extracted folder.
echo.
pause
exit /b 1
