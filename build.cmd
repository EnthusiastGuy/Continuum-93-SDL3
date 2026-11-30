@echo off
rem Builds Continuum 93 with the Visual Studio toolchain (MSVC + the CMake and Ninja bundled with VS).
rem   build            Release -> build\release\continuum.exe
rem   build debug      Debug   -> build\debug\continuum.exe (console attached)
rem   build linux      Docker  -> build\linux-x64, build\linux-arm64 (glibc 2.36+: Raspberry Pi OS bookworm too)
rem   build web        Docker  -> build\web (serve with COOP/COEP headers, docs\WEB.md)
rem   build all        release + linux + web + r36s
rem   build boot [x64^|x86^|rpi]  Docker -> bootable images (PCs, Raspberry Pi), dist\continuum93-boot-*.zip (docs\BOOT.md)
rem   build r36s       Docker  -> build\r36s: the R36S clone (HiChip MIPS) libretro core and SD card tree (D-47)
setlocal EnableDelayedExpansion
set "ROOT=%~dp0"
set "ROOT=%ROOT:~0,-1%"
if /i "%~1"=="linux" (call :linux & exit /b !errorlevel!)
if /i "%~1"=="boot" (call :boot %2 & exit /b !errorlevel!)
if /i "%~1"=="web" (call :web & exit /b !errorlevel!)
if /i "%~1"=="r36s" (call :r36s & exit /b !errorlevel!)
set CONFIG=Release
if /i "%~1"=="debug" set CONFIG=Debug
call :native || exit /b 1
if /i "%~1"=="all" (
    call :linux || exit /b 1
    call :web || exit /b 1
    call :r36s || exit /b 1
)
exit /b 0

:native
rem Delayed expansion: the "(x86)" in the path would otherwise close the for loop early.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo build: no Visual Studio with the C++ tools found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "DIR=%ROOT%\build\%CONFIG%"
cmake -S "%ROOT%" -B "%DIR%" -G Ninja -DCMAKE_BUILD_TYPE=%CONFIG% >nul || exit /b 1
cmake --build "%DIR%" || exit /b 1
echo build: %DIR%\continuum.exe
exit /b 0

rem :docker  starts Docker Desktop if its engine is not up (it waits until the engine answers)
:docker
docker info >nul 2>&1 && exit /b 0
echo build: starting Docker Desktop
docker desktop start --timeout 300 >nul 2>&1
docker info >nul 2>&1 || (echo build: Docker is not running; start Docker Desktop and try again & exit /b 1)
exit /b 0

rem :noemu <platform>  after a failed arm64 step: "exec format error" there means Docker lost its QEMU handler
:noemu
if /i not "%~1"=="arm64" exit /b 0
echo build: if the log above says "exec format error", arm64 emulation is off. Register it (lasts until Docker restarts):
echo build:   docker run --rm --privileged tonistiigi/binfmt --install arm64
exit /b 0

:linux
call :docker || exit /b 1
rem arm64 runs emulated (QEMU, built into Docker Desktop): slow the first time, no cross toolchain to keep.
for %%p in (amd64 arm64) do (
    set "N=%%p"
    if "%%p"=="amd64" set "N=x64"
    docker build -q --platform linux/%%p -t continuum93-linux:%%p -f "%ROOT%\docker\linux.Dockerfile" "%ROOT%\docker" >nul || (call :noemu %%p & exit /b 1)
    call :docked continuum93-linux:%%p build/linux-!N! "cmake -S . -B build/linux-!N! -G Ninja -DCMAKE_BUILD_TYPE=Release" "--platform linux/%%p" || (call :noemu %%p & exit /b 1)
)
exit /b 0

:web
call :docker || exit /b 1
rem The named volume keeps Emscripten's compiled system libraries between runs.
call :docked emscripten/emsdk:6.0.13 build/web "emcmake cmake -S . -B build/web -DCMAKE_BUILD_TYPE=Release" "-v continuum93-emcache:/emsdk/upstream/emscripten/cache"
exit /b %errorlevel%

:r36s
call :docker || exit /b 1
rem The R36S clone's toolchain is built into the image once (about an hour); later runs only compile.
docker build -q -t continuum93-r36s "%ROOT%\r36s" >nul || exit /b 1
docker run --rm -v "%ROOT%:/src" -w /src continuum93-r36s sh r36s/build.sh || exit /b 1
exit /b 0

:boot
call :docker || exit /b 1
rem Each arch builds in its own container (x86 runs natively as linux/386); the volume keeps the kernel trees.
rem The Pi: its userland in an emulated arm64 container, then its kernel and image cross-built on amd64.
for %%a in (amd64:x64:all 386:x86:all arm64:rpi:userland amd64:rpi:image) do for /f "tokens=1-3 delims=:" %%p in ("%%a") do (
    if "%~1"=="" (set "GO=1") else (set "GO=" & if /i "%~1"=="%%q" set "GO=1")
    if defined GO (
        docker build -q --platform linux/%%p -t continuum93-boot:%%p "%ROOT%\boot" >nul || (call :noemu %%p & exit /b 1)
        docker run --rm --platform linux/%%p -v "%ROOT%:/src" -v continuum93-boot:/cache continuum93-boot:%%p sh /src/boot/build.sh %%q %%r || (call :noemu %%p & exit /b 1)
    )
)
exit /b 0

rem :docked <image> <build dir> <configure command> <docker args>
:docked
docker run --rm %~4 -v "%ROOT%:/src" -w /src %1 sh -c "%~3 >/dev/null && cmake --build %2 --parallel" || exit /b 1
echo build: %ROOT%\%2
exit /b 0
