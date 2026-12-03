@echo off
setlocal
rem Launch the Release build (build-release\cpap_app.exe).
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\run.ps1" -Config release %*
if errorlevel 1 pause
