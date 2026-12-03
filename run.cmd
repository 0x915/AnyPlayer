@echo off
setlocal
rem Launch cpAnyPlayer with the Qt / MSVC / mpv environment configured.
rem Usage: run.cmd [media-file] [options]
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\run.ps1" %*
if errorlevel 1 pause
