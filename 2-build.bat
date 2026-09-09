@echo off
title Kenshi Autopilot - Build
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build.ps1"
if errorlevel 1 (
  echo.
  echo Something went wrong - read the message above.
  pause
)
