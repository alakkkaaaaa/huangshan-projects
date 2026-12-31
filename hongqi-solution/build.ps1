param([string]$Destination = "$PSScriptRoot/build")
$ErrorActionPreference = 'Stop'
$sdk = 'D:/siifli/SiFli-SDK/v2.5.1'
$headers = (Join-Path $PSScriptRoot "../reference/headers")
$gcc = Join-Path $env:USERPROFILE '.sifli/tools/arm-none-eabi-gcc/14.2.1/bin'
New-Item -ItemType Directory -Path $Destination -Force | Out-Null
$py = 'D:/HongqiVoicePet/GPT-SoVITS/.venv/Scripts/python.exe'
if ($env:HUANGSHAN_PYTHON) { $py = $env:HUANGSHAN_PYTHON }
elseif (!(Test-Path -LiteralPath $py)) { $py = (Get-Command python -ErrorAction Stop).Source }
& $py -B "$PSScriptRoot/make_pet_patches.py" "$PSScriptRoot/../hongqi-board/portrait/pixel-girl.png" "$Destination/pet_frames.c"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$common = @('-mcpu=cortex-m33', '-mthumb', '-mfloat-abi=hard', '-mfpu=fpv5-sp-d16',
    '-Os', '-fPIC', '-fno-plt', '-fshort-enums', '-ffreestanding', '-fno-builtin', '-Wall', '-Wextra',
    "-I$headers", "-I$sdk/external/lvgl_v8", "-I$sdk/middleware/lvgl/lv_drivers")
foreach ($entry in @(@{Sources=@('hongqi.c','voice.c','phone.c'); Target='hongqi.so'}, @{Sources=@('resources.c'); Target='hongqi_res.so'})) {
    $sources = @($entry.Sources | ForEach-Object { Join-Path $PSScriptRoot $_ })
    if ($entry.Target -eq 'hongqi.so') { $sources += "$Destination/pet_frames.c" }
    & "$gcc/arm-none-eabi-gcc.exe" @common -shared -nostdlib '-Wl,-z,max-page-size=4' '-Wl,--hash-style=sysv' `
        '-Wl,-e,0' '-Wl,--build-id=none' '-Wl,--no-warn-rwx-segments' `
        -o "$Destination/$($entry.Target)" @sources
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & "$gcc/arm-none-eabi-strip.exe" --strip-unneeded "$Destination/$($entry.Target)"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
& $py -B "$PSScriptRoot/package.py" $Destination
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& "$gcc/arm-none-eabi-gcc.exe" -mcpu=cortex-m33 -mthumb -Os -ffreestanding -fno-builtin `
    -Wall -Wextra -nostdlib '-Wl,--build-id=none' "-Wl,-T,$PSScriptRoot/shortcut.ld" `
    -o "$Destination/shortcut.elf" "$PSScriptRoot/shortcut.c"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& "$gcc/arm-none-eabi-objcopy.exe" -O binary "$Destination/shortcut.elf" "$Destination/shortcut.bin"
exit $LASTEXITCODE
