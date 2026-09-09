@echo off
title Kenshi Autopilot - Install
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\install.ps1"
if errorlevel 1 (
  echo.
  echo Something went wrong - read the message above.
  pause
)
