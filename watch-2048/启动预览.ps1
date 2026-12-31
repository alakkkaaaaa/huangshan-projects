$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$gamePython = 'C:\Users\26379\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe'
if (-not (Test-Path -LiteralPath $gamePython)) {
    $gamePython = (Get-Command python -ErrorAction Stop).Source
}
Write-Host '打开浏览器访问 http://127.0.0.1:8765/preview.html；Ctrl+C 停止预览。'
& $gamePython -m http.server 8765 --bind 127.0.0.1 --directory $PSScriptRoot
