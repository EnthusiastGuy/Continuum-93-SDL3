@echo off
rem XSound against jsfxr (D-43): sfxr.js renders the vectors (node), the C++ synth replays them;
rem the Continuum extras are checked against tests\jsfxr\golden.txt ("xsound --bless" rewrites it).
setlocal
set "B=%~dp0..\build"
node "%~dp0jsfxr\vectors.js" "%B%\xsound.bin" || exit /b 1
if /i "%~1"=="--bless" ("%B%\release\conformance.exe" --xsound "%B%\xsound.bin" "%~dp0jsfxr\golden.txt" --bless || exit /b 1)
"%B%\release\conformance.exe" --xsound "%B%\xsound.bin" "%~dp0jsfxr\golden.txt" || exit /b 1
"%B%\release\conformance.exe" --xsound-bench
