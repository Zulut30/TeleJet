@echo off
setlocal EnableDelayedExpansion

REM TeleJet local Windows x64 build script
REM Usage:
REM   tools\build_win64.cmd [Release|Debug] [--reconfigure]

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"
set "RECONFIGURE=0"
if /I "%~2"=="--reconfigure" set "RECONFIGURE=1"

set "PATH=C:\Program Files (x86)\Microsoft Visual Studio\Installer;%PATH%"

set "VCVARS="
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" (
    set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
) else if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" (
    set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
) else if exist "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" (
    set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
)

if "%VCVARS%"=="" (
    echo [ERROR] Could not locate Visual Studio vcvars64.bat.
    exit /b 1
)

call "%VCVARS%" -vcvars_ver=14.44
if errorlevel 1 exit /b 1

set "REPO_DIR=%~dp0.."
for %%I in ("%REPO_DIR%") do set "REPO_DIR=%%~fI"
for %%I in ("%REPO_DIR%\..") do set "BUILD_ROOT=%%~fI"

if exist "%BUILD_ROOT%\ThirdParty\python\Scripts" set "PATH=%BUILD_ROOT%\ThirdParty\python\Scripts;%PATH%"
if exist "%BUILD_ROOT%\ThirdParty\msys64\ucrt64\bin" set "PATH=%BUILD_ROOT%\ThirdParty\msys64\ucrt64\bin;%PATH%"

if not exist "%REPO_DIR%\out\build.ninja" set "RECONFIGURE=1"

if "%RECONFIGURE%"=="1" (
    echo [TeleJet] Configuring CMake ^(Ninja Multi-Config, %CONFIG%^)...
    pushd "%REPO_DIR%\Telegram"
    if defined TDESKTOP_API_ID (
        set "API_ARGS=-D TDESKTOP_API_ID=%TDESKTOP_API_ID% -D TDESKTOP_API_HASH=%TDESKTOP_API_HASH%"
    ) else (
        set "API_ARGS=-D TDESKTOP_API_TEST=ON"
    )
    call "%REPO_DIR%\Telegram\configure.bat" ^
        -G "Ninja Multi-Config" ^
        !API_ARGS! ^
        -D DESKTOP_APP_DISABLE_AUTOUPDATE=ON ^
        -D DESKTOP_APP_DISABLE_CRASH_REPORTS=ON ^
        -D DESKTOP_APP_ENABLE_LTO=OFF
    set "CFG_ERR=!errorlevel!"
    popd
    if not "!CFG_ERR!"=="0" exit /b !CFG_ERR!
)

echo [TeleJet] Building TeleJet ^(%CONFIG%^)...
cmake --build "%REPO_DIR%\out" --config %CONFIG% --target Telegram --parallel
if errorlevel 1 exit /b 1

echo [TeleJet] Done! Binary: %REPO_DIR%\out\%CONFIG%\TeleJet.exe
exit /b 0
