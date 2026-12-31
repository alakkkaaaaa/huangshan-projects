@echo off
setlocal
powershell -NoProfile -Command "try { $r=Invoke-RestMethod -Uri 'http://127.0.0.1:9880/openapi.json' -TimeoutSec 2; if ($r.paths.PSObject.Properties.Name -contains '/tts') { exit 0 } } catch {}; exit 1"
if not errorlevel 1 (
  echo TTS API already running: http://127.0.0.1:9880/docs
  pause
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
".venv\Scripts\python.exe" -u api_v2.py -a 127.0.0.1 -p 9880 -c hongqi_tts.yaml
pause
