@echo off
setlocal EnableExtensions EnableDelayedExpansion
title Register BackageClient Firewall

whoami /groups 2>nul | findstr /C:"S-1-16-12288" /C:"S-1-16-16384" >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Run this script as Administrator.
    exit /b 1
)

set "SCRIPT_DIR=%~dp0"
set "PROJECT_ROOT=%~dp0.."
set "FOUND="
set "FAILED=0"

rem First prefer BackageClient*.exe next to this script.
for %%F in ("%SCRIPT_DIR%BackageClient*.exe") do (
    set "FOUND=1"
    call :AddProgram "%%~fF"
)

rem If the script lives in tools, scan the project's build directory.
if not defined FOUND if exist "%PROJECT_ROOT%\build" (
    for /r "%PROJECT_ROOT%\build" %%F in (BackageClient*.exe) do (
        set "FOUND=1"
        call :AddProgram "%%~fF"
    )
)

if not defined FOUND (
    echo [ERROR] No BackageClient*.exe found.
    echo         Searched: %SCRIPT_DIR%
    echo         Searched: %PROJECT_ROOT%\build
    exit /b 1
)

if "%FAILED%"=="1" exit /b 1
echo.
echo Done.
exit /b 0

:AddProgram
echo.
echo Program: %~1
set "EXE=%~1"
set "PARENT=%~nx1"
for %%P in ("%~dp1.") do set "PARENT=%%~nxP"
set "BASE=BackageClient %~n1 %PARENT%"
call :AddRule "%BASE% UDP" udp
call :AddRule "%BASE% TCP" tcp
exit /b 0

:AddRule
set "RULE_NAME=%~1"
set "PROTOCOL=%~2"
echo [add] %RULE_NAME%
echo       program : %EXE%
echo       protocol: %PROTOCOL%
netsh advfirewall firewall delete rule name="%RULE_NAME%" >nul 2>&1
netsh advfirewall firewall add rule name="%RULE_NAME%" dir=in action=allow program="%EXE%" protocol=%PROTOCOL% profile=any enable=yes
if errorlevel 1 (
    echo [FAILED] %RULE_NAME%
    set "FAILED=1"
    exit /b 1
)
echo [OK] %RULE_NAME%
exit /b 0
