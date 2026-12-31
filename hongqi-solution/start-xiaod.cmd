@echo off
setlocal
if "%~1"=="" (
    powershell -NoProfile -Command "if (Get-CimInstance Win32_Process -Filter 'Name = ''python.exe''' | Where-Object { $_.CommandLine -match 'agent_bridge\.py' -and $_.CommandLine -match '--port COM9' }) { Write-Host 'XiaoD voice bridge is already running on COM9.'; exit 10 }"
    if errorlevel 10 exit /b 0
)
call "%~dp0start-hongqi.cmd" %*
