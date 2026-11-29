@echo off
setlocal enabledelayedexpansion
REM Bootstrap the native CommonML compiler on Windows.
REM Usage: bootstrap-native.cmd [path\to\cml.exe]
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
cd /d "%ROOT%"

if not exist "%ROOT%\build\native" mkdir "%ROOT%\build\native"
set "WORK=%ROOT%\build\native\bootstrap_win"
if exist "%WORK%" rmdir /s /q "%WORK%"
mkdir "%WORK%"

set "CC=%CML_CC%"
if "%CC%"=="" (
    where clang >nul 2>nul && set "CC=clang"
)
if "%CC%"=="" (
    where gcc >nul 2>nul && set "CC=gcc"
)
if "%CC%"=="" (
    where cl >nul 2>nul && set "CC=cl"
)
if "%CC%"=="" (
    echo No C compiler (clang, gcc, or cl) found in PATH. 1>&2
    exit /b 1
)

set "CML_ROOT=%ROOT%"
if /i "%CC%"=="cl" (
    cl /nologo /O2 /c runtime\cml_rt.c /Fo"%WORK%\runtime.obj"
    if errorlevel 1 exit /b 1
    set "RT_OBJ=%WORK%\runtime.obj"
    set "DEST_RT=%ROOT%\build\native\runtime.obj"
) else (
    "%CC%" -O2 -c runtime\cml_rt.c -o "%WORK%\runtime.o"
    if errorlevel 1 exit /b 1
    set "RT_OBJ=%WORK%\runtime.o"
    set "DEST_RT=%ROOT%\build\native\runtime.o"
)

set "SEED=%~1"
if "%SEED%"=="" (
    if exist "%ROOT%\build\native\cml.exe" set "SEED=%ROOT%\build\native\cml.exe"
    if "!SEED!"=="" if exist "%ROOT%\build\Release\cml.exe" set "SEED=%ROOT%\build\Release\cml.exe"
    if "!SEED!"=="" if exist "%ROOT%\build\cml.exe" set "SEED=%ROOT%\build\cml.exe"
)
if "%SEED%"=="" (
    if not exist "%ROOT%\runtime\cml_seed.c" (
        echo No seed binary and no runtime\cml_seed.c found. 1>&2
        exit /b 2
    )
    if /i "%CC%"=="cl" (
        cl /nologo /O2 /Fe:"%WORK%\seed.exe" "%ROOT%\runtime\cml_seed.c" "%RT_OBJ%" ws2_32.lib
    ) else (
        "%CC%" -O2 -o "%WORK%\seed.exe" "%ROOT%\runtime\cml_seed.c" "%RT_OBJ%" -lws2_32
    )
    if errorlevel 1 exit /b 1
    set "SEED=%WORK%\seed.exe"
)

set "CML_RUNTIME_OBJECT=%RT_OBJ%"
"%SEED%" --legacy -o "%WORK%\compiler.exe" main.cml
if errorlevel 1 exit /b 1

"%WORK%\compiler.exe" -o "%WORK%\add.exe" examples\add.cml
if errorlevel 1 exit /b 1
for /f "delims=" %%R in ('"%WORK%\add.exe"') do set "ADD_OUT=%%R"
if not "%ADD_OUT%"=="5" (
    echo Smoke test failed: expected 5, got %ADD_OUT% 1>&2
    exit /b 1
)

move /y "%RT_OBJ%" "%DEST_RT%" >nul
move /y "%WORK%\compiler.exe" "%ROOT%\build\native\cml.exe" >nul
rmdir /s /q "%WORK%" >nul 2>nul
echo Native compiler ready. Try cml.cmd run examples\arguments.cml -- 12 10 8
