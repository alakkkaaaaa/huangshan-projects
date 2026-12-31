@echo off
cd /d "%~dp0"
".venv\Scripts\python.exe" prepare_voice_dataset.py %*
pause
