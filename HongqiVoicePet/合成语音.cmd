@echo off
cd /d "%~dp0"
".venv\Scripts\python.exe" tts_client.py --play %*
pause
