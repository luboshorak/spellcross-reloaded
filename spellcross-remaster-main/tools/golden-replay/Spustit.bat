@echo off
cd /d "%~dp0"
where py >nul 2>nul
if errorlevel 1 (
    python golden_replay.py
) else (
    py -3 golden_replay.py
)
if errorlevel 1 pause
