@echo off
setlocal EnableExtensions
title Remove BackageClient Firewall

whoami /groups 2>nul | findstr /C:"S-1-16-12288" /C:"S-1-16-16384" >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Run this script as Administrator.
    exit /b 1
)

echo Removing firewall rules for BackageClient* programs...
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command ^
  "Get-NetFirewallRule -ErrorAction SilentlyContinue | Where-Object { $_.DisplayName -like '*BackageClient*' } | Remove-NetFirewallRule -Confirm:$false -ErrorAction SilentlyContinue"
if errorlevel 1 (
    echo [FAILED] Could not remove BackageClient firewall rules.
    exit /b 1
)

echo Done.
exit /b 0
