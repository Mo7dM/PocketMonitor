@echo off
rem Double-click to remove ScreenToPhone from Premiere Pro.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0installer.ps1" -Uninstall %*
