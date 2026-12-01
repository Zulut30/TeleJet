@echo off
setlocal EnableDelayedExpansion

REM TeleJet local Windows x64 build script
REM Usage:
REM   tools\build_win64.cmd [Release|Debug] [--reconfigure] [--msvc-link] [--release-like]
REM
REM   --release-like  link with the shipped settings (identical code folding);
REM                   use it for binary size, memory and speed measurements.

set "CONFIG=Release"
set "RECONFIGURE=0"
set "USE_MSVC_LINK=0"
set "RELEASE_LIKE=0"

for %%A in (%*) do (
    if /I "%%~A"=="Release" set "CONFIG=Release"
    if /I "%%~A"=="Debug" set "CONFIG=Debug"
    if /I "%%~A"=="--reconfigure" set "RECONFIGURE=1"
    if /I "%%~A"=="--msvc-link" set "USE_MSVC_LINK=1"
    if /I "%%~A"=="--release-like" set "RELEASE_LIKE=1"
)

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

REM tools\dev_win64.ps1 passes in a cached MSVC environment: skip the 2.6 s setup.
if defined VCToolsVersion if "!VCToolsVersion:~0,5!"=="14.44" goto vcvars_ready
call "%VCVARS%" -vcvars_ver=14.44
if errorlevel 1 exit /b 1
:vcvars_ready

REM Ninja tracks header dependencies by matching the localized /showIncludes prefix of
REM cl.exe. cl prints it in the console output code page, while CMake decodes it with the
REM console input code page when it first detects the compiler. With a mismatch ninja
REM records no headers at all, objects go stale after header edits and class layouts
REM disagree between translation units. Configure and build under one code page (UTF-8).
set "TJ_OLD_CP="
for /f "tokens=2 delims=:." %%C in ('chcp') do set "TJ_OLD_CP=%%C"
if defined TJ_OLD_CP set "TJ_OLD_CP=!TJ_OLD_CP: =!"
chcp 65001 >nul

set "REPO_DIR=%~dp0.."
for %%I in ("%REPO_DIR%") do set "REPO_DIR=%%~fI"
for %%I in ("%REPO_DIR%\..") do set "BUILD_ROOT=%%~fI"

if exist "%BUILD_ROOT%\ThirdParty\python\Scripts" set "PATH=%BUILD_ROOT%\ThirdParty\python\Scripts;%PATH%"
if exist "%BUILD_ROOT%\ThirdParty\msys64\ucrt64\bin" set "PATH=%BUILD_ROOT%\ThirdParty\msys64\ucrt64\bin;%PATH%"

REM Auto-detect LLVM lld-link (2-5x faster multi-threaded COFF linker than link.exe)
set "LLD_DIR="
set "LLD_LINK="
if "%USE_MSVC_LINK%"=="0" (
    if exist "C:\Program Files\LLVM\bin\lld-link.exe" (
        set "LLD_DIR=C:\Program Files\LLVM\bin"
        set "LLD_LINK=C:/Program Files/LLVM/bin/lld-link.exe"
    ) else if exist "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\lld-link.exe" (
        set "LLD_DIR=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin"
        set "LLD_LINK=C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/Llvm/x64/bin/lld-link.exe"
    ) else if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin\lld-link.exe" (
        set "LLD_DIR=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin"
        set "LLD_LINK=C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/Llvm/x64/bin/lld-link.exe"
    ) else (
        for /f "delims=" %%L in ('where lld-link.exe 2^>nul') do (
            if not defined LLD_LINK (
                set "LLD_RAW=%%L"
                set "LLD_DIR=%%~dpL"
                set "LLD_LINK=!LLD_RAW:\=/!"
            )
        )
    )
)

set "LINKER_ARGS="
if defined LLD_LINK (
    REM Last in PATH: first, a fresh configure takes LLVM's clang as the compiler.
    if defined LLD_DIR set "PATH=!PATH!;!LLD_DIR!"
    echo [TeleJet] Fast linker detected: !LLD_LINK!
    set "LINKER_ARGS=-D CMAKE_LINKER_TYPE=LLD"
    REM A -D value without a type is cached as CMAKE_LINKER_TYPE:UNINITIALIZED=LLD.
    REM Matching only :STRING= reconfigured CMake (~25 s) before every build.
    if exist "%REPO_DIR%\out\CMakeCache.txt" (
        findstr /R /I /C:"^CMAKE_LINKER_TYPE:[A-Z]*=LLD" "%REPO_DIR%\out\CMakeCache.txt" >nul 2>&1
        if errorlevel 1 (
            echo [TeleJet] Switching CMake cache to CMAKE_LINKER_TYPE=LLD...
            set "RECONFIGURE=1"
        )
    )
) else (
    echo [TeleJet] Linker: MSVC link.exe ^(install LLVM.LLVM for 2-5x faster lld-link^)
    if "%USE_MSVC_LINK%"=="1" (
        if exist "%REPO_DIR%\out\CMakeCache.txt" (
            findstr /R /I /C:"^CMAKE_LINKER_TYPE:[A-Z]*=LLD" "%REPO_DIR%\out\CMakeCache.txt" >nul 2>&1
            if not errorlevel 1 (
                set "LINKER_ARGS=-D CMAKE_LINKER_TYPE=DEFAULT"
                set "RECONFIGURE=1"
            )
        )
    )
)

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
        !LINKER_ARGS! ^
        -D DESKTOP_APP_DISABLE_AUTOUPDATE=ON ^
        -D DESKTOP_APP_DISABLE_CRASH_REPORTS=ON ^
        -D DESKTOP_APP_ENABLE_LTO=OFF
    set "CFG_ERR=!errorlevel!"
    popd
    if not "!CFG_ERR!"=="0" (
        if defined TJ_OLD_CP chcp !TJ_OLD_CP! >nul
        exit /b !CFG_ERR!
    )
)

REM Release objects used to embed /Z7 debug info that the link then discards
REM (/DEBUG:NONE). It made them 1.7x larger (27 GB in total) and the link I/O
REM bound, without speeding up anything. Keep a debug info format for Debug only.
findstr /R /C:"^CMAKE_MSVC_DEBUG_INFORMATION_FORMAT:STRING=.*Embedded" "%REPO_DIR%\out\CMakeCache.txt" >nul 2>&1
if not errorlevel 1 (
    echo [TeleJet] Dropping unused debug info from Release objects ^(one-time full rebuild^)...
    cmake -D "CMAKE_MSVC_DEBUG_INFORMATION_FORMAT=$<$<CONFIG:Debug>:ProgramDatabase>" "%REPO_DIR%\out" >nul
    if errorlevel 1 (
        if defined TJ_OLD_CP chcp !TJ_OLD_CP! >nul
        exit /b 1
    )
)

REM A running TeleJet.exe cannot be overwritten, but it can be renamed. Move it
REM aside so the linker can write the new binary; the running instance keeps
REM working and the next launch picks up the fresh build.
set "OUT_BIN=%REPO_DIR%\out\%CONFIG%"
del /f /q "%OUT_BIN%\TeleJet.prev*.exe" >nul 2>&1
if exist "%OUT_BIN%\TeleJet.exe" (
    (call ) 2>nul >>"%OUT_BIN%\TeleJet.exe" || (
        set "PREV_NAME=TeleJet.prev.exe"
        if exist "%OUT_BIN%\TeleJet.prev.exe" set "PREV_NAME=TeleJet.prev-!RANDOM!.exe"
        ren "%OUT_BIN%\TeleJet.exe" "!PREV_NAME!" && echo [TeleJet] TeleJet.exe is running, moved it aside as !PREV_NAME!
    )
)

REM Identical code folding took half of a warm link (13 of 28 s) to make the
REM binary 22%% smaller, so development builds skip it. lld-link and link.exe
REM read extra options from the LINK environment variable. Ninja does not see
REM that variable, so drop the binary to relink it when the mode changes.
set "LINK_MODE=dev"
set "LINK=/OPT:NOICF"
if "%RELEASE_LIKE%"=="1" (
    set "LINK_MODE=release-like"
    set "LINK="
)
set "MODE_FILE=%OUT_BIN%\telejet_link_mode.txt"
set "OLD_MODE="
if exist "%MODE_FILE%" set /p OLD_MODE=<"%MODE_FILE%"
if not "!OLD_MODE!"=="!LINK_MODE!" if exist "%OUT_BIN%\TeleJet.exe" del /f /q "%OUT_BIN%\TeleJet.exe"
echo [TeleJet] Link mode: !LINK_MODE!

REM Below normal priority keeps the desktop responsive during long rebuilds;
REM compilers and linkers started by ninja inherit it. -k 0 keeps compiling
REM after a failed file, so one build reports every broken file.
echo [TeleJet] Building TeleJet ^(%CONFIG%^)...
start "" /b /wait /belownormal cmake --build "%REPO_DIR%\out" --config %CONFIG% --target Telegram --parallel -- -k 0
set "BUILD_ERR=!errorlevel!"
if defined TJ_OLD_CP chcp !TJ_OLD_CP! >nul
if not "!BUILD_ERR!"=="0" exit /b 1
>"%MODE_FILE%" echo !LINK_MODE!

echo [TeleJet] Done! Binary: %REPO_DIR%\out\%CONFIG%\TeleJet.exe
exit /b 0
