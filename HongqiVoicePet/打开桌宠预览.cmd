@echo off
cd /d "%~dp0"
".venv\Scripts\python.exe" "preview\serve.py" --port 8766 --open-browser
pause
