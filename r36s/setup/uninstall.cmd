@echo off
rem Takes our lines out of the vendor menu's files again (install.ps1). Double-click it.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" -Remove
pause
