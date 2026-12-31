@echo off
setlocal
powershell -NoProfile -Command "try { if ((Invoke-RestMethod -Uri 'http://127.0.0.1:9880/openapi.json' -TimeoutSec 2).paths.PSObject.Properties.Name -contains '/tts') { exit 0 } } catch {}; Start-Process powershell.exe -WindowStyle Hidden -ArgumentList '-NoProfile -ExecutionPolicy Bypass -File D:\HongqiVoicePet\board\start-tts.ps1'"
if "%~1"=="" (
    powershell -NoProfile -Command "if (Get-CimInstance Win32_Process -Filter 'Name = ''python.exe''' | Where-Object { $_.CommandLine -match 'agent_bridge\.py' -and $_.CommandLine -match '--port COM9' }) { Write-Host 'Hongqi voice bridge is already running on COM9.'; exit 10 }"
    if errorlevel 10 exit /b 0
)
call "%~dp0..\work\hongqi-solution\start-hongqi.cmd" %*
