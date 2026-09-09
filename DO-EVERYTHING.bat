@echo off
title Kenshi Autopilot - Do Everything
echo.
echo   This runs setup, build and install back to back.
echo   It stops with a clear message if anything is missing.
echo.
pause
set KA_NOPAUSE=1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\setup.ps1"   || goto :failed
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build.ps1"   || goto :failed
set KA_NOPAUSE=
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\install.ps1" || goto :failed
goto :eof
:failed
echo.
echo   Stopped. Read the message above - it says exactly what to fix.
pause
