$ErrorActionPreference = 'Stop'
$ttsDir = Join-Path (Split-Path $PSScriptRoot) 'GPT-SoVITS'
try {
    $existing = Invoke-RestMethod -Uri 'http://127.0.0.1:9880/openapi.json' -TimeoutSec 2
    if ($existing.paths.PSObject.Properties.Name -contains '/tts') {
        Write-Host 'TTS API is running.'
        exit 0
    }
} catch {}
Set-Location $ttsDir
$env:PATH = "$ttsDir;$ttsDir\.venv\Scripts;$env:PATH"
$env:version = 'v2'
$env:is_share = 'False'
$env:HF_HUB_OFFLINE = '1'
$env:TRANSFORMERS_OFFLINE = '1'
$env:HF_HOME = Join-Path $ttsDir 'cache/huggingface'
$env:MODELSCOPE_CACHE = Join-Path $ttsDir 'cache/modelscope'
$env:TORCH_HOME = Join-Path $ttsDir 'cache/torch'
$env:OMP_NUM_THREADS = '4'
$env:MKL_NUM_THREADS = '4'
$env:GRADIO_ANALYTICS_ENABLED = 'False'
& '.\.venv\Scripts\python.exe' -u api_v2.py -a 127.0.0.1 -p 9880 -c hongqi_tts.yaml
exit $LASTEXITCODE
