@echo off
rem Adds our lines to the vendor menu's files on this SD card (install.ps1). Double-click it.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1"
pause
