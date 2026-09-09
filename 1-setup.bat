@echo off
title Kenshi Autopilot - Setup
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\setup.ps1"
if errorlevel 1 (
  echo.
  echo Something went wrong - read the message above.
  pause
)
