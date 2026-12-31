$ErrorActionPreference='Stop'
$sdk='D:/siifli/SiFli-SDK/v2.5.1'
$tools=Join-Path $env:USERPROFILE '.sifli'
$scons=Get-ChildItem (Join-Path $tools 'envs/default') -Recurse -Filter scons.exe | Select-Object -First 1
if (-not $scons) { throw 'SiFli SDK Python environment not found' }
$sdkVenv=$scons.Directory.Parent.FullName
$python=Join-Path $env:APPDATA 'uv/python/cpython-3.13.15-windows-x86_64-none/python.exe'
if (-not (Test-Path -LiteralPath $python)) { $python=Join-Path $sdkVenv 'python.exe' }
$gcc=Join-Path $tools 'tools/arm-none-eabi-gcc/14.2.1/bin'
$env:SIFLI_SDK=$sdk
$env:SIFLI_SDK_TOOLS_PATH=$tools
$env:RTT_EXEC_PATH=$gcc
$env:RTT_CC='gcc'
$env:PYTHONPATH="$sdkVenv/Lib/site-packages;$sdk/tools/build"
$env:PATH="$gcc;$($scons.DirectoryName);$env:PATH"
Push-Location (Join-Path $PSScriptRoot 'firmware/project')
try {
    & $python -m SCons '--board=sf32lb52-lchspi-ulp_hcpu' '-j8'
    exit $LASTEXITCODE
} finally { Pop-Location }