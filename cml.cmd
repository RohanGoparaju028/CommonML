@echo off
setlocal
set "CML_ROOT=%~dp0"
if "%CML_ROOT:~-1%"=="\" set "CML_ROOT=%CML_ROOT:~0,-1%"
if "%CML_COMPILER%"=="" set "CML_COMPILER=%CML_ROOT%\build\native\cml.exe"
if not exist "%CML_COMPILER%" (
    echo Bootstrap the native compiler with bootstrap-native.cmd 1>&2
    exit /b 1
)
"%CML_COMPILER%" %*
exit /b %ERRORLEVEL%
