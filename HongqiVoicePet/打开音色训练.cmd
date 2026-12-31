@echo off
setlocal
powershell -NoProfile -Command "try { $r=Invoke-WebRequest -UseBasicParsing -Uri 'http://127.0.0.1:9874/' -TimeoutSec 2; if ($r.Content -match 'GPT-SoVITS') { exit 0 } } catch {}; exit 1"
if not errorlevel 1 (
  start "" "http://127.0.0.1:9874/"
  exit /b 0
)
cd /d "%~dp0GPT-SoVITS"
set "PATH=%CD%;%CD%\.venv\Scripts;%PATH%"
set "version=v2"
set "is_share=False"
set "HF_HUB_OFFLINE=1"
set "TRANSFORMERS_OFFLINE=1"
set "HF_HOME=%CD%\cache\huggingface"
set "MODELSCOPE_CACHE=%CD%\cache\modelscope"
set "TORCH_HOME=%CD%\cache\torch"
set "TOKENIZERS_PARALLELISM=false"
set "OMP_NUM_THREADS=4"
set "MKL_NUM_THREADS=4"
set "GRADIO_ANALYTICS_ENABLED=False"
".venv\Scripts\python.exe" -u webui.py zh_CN
pause
