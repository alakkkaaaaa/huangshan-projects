@echo off
setlocal
set "PYTHONUTF8=1"
set "PYTHONPATH=D:\HongqiVoicePet\.venv\Lib\site-packages;D:\Edge_download\2026-10-10\y\work\game2048\python-deps"
set "HONGQI_PY=%APPDATA%\uv\python\cpython-3.13.15-windows-x86_64-none\python.exe"
if not exist "%HONGQI_PY%" set "HONGQI_PY=D:\HongqiVoicePet\.venv\Scripts\python.exe"
"%HONGQI_PY%" -B -u "%~dp0agent_bridge.py" %*
if errorlevel 1 pause
