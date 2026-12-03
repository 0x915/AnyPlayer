@echo off
setlocal
rem Launch the Debug build (build\cpap_app.exe).
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\run.ps1" -Config debug %*
if errorlevel 1 pause
