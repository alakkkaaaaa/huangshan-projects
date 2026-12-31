param([string]$Destination = "$PSScriptRoot/build")
$ErrorActionPreference = 'Stop'
$sdk = 'D:/siifli/SiFli-SDK/v2.5.1'
$headers = (Join-Path $PSScriptRoot "../reference/headers")
$gcc = Join-Path $env:USERPROFILE '.sifli/tools/arm-none-eabi-gcc/14.2.1/bin'
$map = (Join-Path $PSScriptRoot "../reference/hcpu.map")
$bindings = @{ rt_alarm_create='122ac4ec'; rt_alarm_start='122ac398'; gmtime_r='12353d94' }
foreach ($binding in $bindings.GetEnumerator()) {
    if (!(Select-String -Path $map -Pattern "^\s+0x$($binding.Value)\s+$($binding.Key)\s*$" -Quiet)) {
        throw "Focus RTC binding does not match the reference map: $($binding.Key)"
    }
}
New-Item -ItemType Directory -Path $Destination -Force | Out-Null
$common = @('-mcpu=cortex-m33', '-mthumb', '-mfloat-abi=hard', '-mfpu=fpv5-sp-d16',
    '-Os', '-fPIC', '-fno-plt', '-fshort-enums', '-ffreestanding', '-fno-builtin', '-Wall', '-Wextra',
    '-fvisibility=hidden', "-I$headers", "-I$sdk/external/lvgl_v8", "-I$sdk/middleware/lvgl/lv_drivers")
foreach ($name in @('focus', 'focus_core', 'focus_res')) {
    & "$gcc/arm-none-eabi-gcc.exe" @common -shared -nostdlib '-Wl,-z,max-page-size=4' '-Wl,--hash-style=sysv' `
        '-Wl,-e,0' '-Wl,--build-id=none' '-Wl,--no-warn-rwx-segments' -o "$Destination/$name.so" "$PSScriptRoot/$name.c"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & "$gcc/arm-none-eabi-strip.exe" --strip-unneeded "$Destination/$name.so"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
$py = 'D:/HongqiVoicePet/GPT-SoVITS/.venv/Scripts/python.exe'
if ($env:HUANGSHAN_PYTHON) { $py = $env:HUANGSHAN_PYTHON }
elseif (!(Test-Path -LiteralPath $py)) { $py = (Get-Command python -ErrorAction Stop).Source }
& $py -B "$PSScriptRoot/package_focus.py" $Destination
exit $LASTEXITCODE
