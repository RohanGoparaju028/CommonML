@echo off
setlocal
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
cd /d "%ROOT%"

if "%PREFIX%"=="" set "PREFIX=%USERPROFILE%\.local"
set "BIN_DIR=%PREFIX%\bin"
set "SHARE_DIR=%PREFIX%\share\commonml"

if not exist "%ROOT%\build\native\cml.exe" (
    call "%ROOT%\bootstrap-native.cmd"
    if errorlevel 1 exit /b 1
)

if not exist "%BIN_DIR%" mkdir "%BIN_DIR%"
if not exist "%SHARE_DIR%\runtime" mkdir "%SHARE_DIR%\runtime"
if not exist "%SHARE_DIR%\stdlib" mkdir "%SHARE_DIR%\stdlib"

copy /y "%ROOT%\build\native\cml.exe" "%BIN_DIR%\cml.exe" >nul
if exist "%ROOT%\build\native\runtime.obj" copy /y "%ROOT%\build\native\runtime.obj" "%SHARE_DIR%\runtime.obj" >nul
if exist "%ROOT%\build\native\runtime.o" copy /y "%ROOT%\build\native\runtime.o" "%SHARE_DIR%\runtime.o" >nul
copy /y "%ROOT%\runtime\cml_rt.c" "%SHARE_DIR%\runtime\" >nul
copy /y "%ROOT%\runtime\cml_rt.h" "%SHARE_DIR%\runtime\" >nul
copy /y "%ROOT%\stdlib\*.cml" "%SHARE_DIR%\stdlib\" >nul
copy /y "%ROOT%\*.cml" "%SHARE_DIR%\" >nul

echo Installed cml.exe to %BIN_DIR%\cml.exe
echo Add %BIN_DIR% to your PATH to run 'cml' from any directory.
