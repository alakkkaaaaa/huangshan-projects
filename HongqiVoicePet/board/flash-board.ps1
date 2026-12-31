param(
    [Parameter(Mandatory)] [string]$Port,
    [switch]$RestoreSolution
)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$tool=Join-Path $env:USERPROFILE '.sifli/tools/sftool/0.2.5/sftool.exe'
$manifest=Get-Content -LiteralPath "$root/backup/backup-manifest.json" -Raw | ConvertFrom-Json
$full=Join-Path "$root/backup" $manifest.full_file
$prefix=Join-Path "$root/backup" $manifest.restore_prefix
if((Get-Item -LiteralPath $full).Length -ne 16777216 -or
   (Get-FileHash -LiteralPath $full).Hash -ne $manifest.full_sha256) {
    throw 'Complete Solution backup is missing or invalid.'
}
if((Get-Item -LiteralPath $prefix).Length -ne 0xE0000 -or
   (Get-FileHash -LiteralPath $prefix).Hash -ne $manifest.restore_prefix_sha256) {
    throw 'Solution restore image is missing or invalid.'
}
$portsOut=(pnputil /enum-devices /class Ports /connected | Out-String)
$driver=[regex]::Match($portsOut, 'VID_1A86&PID_7523[\s\S]{0,200}?\(' + [regex]::Escape($Port) + '\)')
if(-not $driver.Success) {
    throw 'The specified port is not the connected CH340.'
}
$activeHash=(Get-FileHash -LiteralPath "$env:WINDIR/System32/drivers/CH341S64.SYS").Hash
if($activeHash -ne '7D9392264BE55BD1DB659417429B0EA791981CDC3868272D136F0A646030637D') {
    throw 'CH340 driver changed. Check the driver before opening the port.'
}
$stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
if($RestoreSolution) {
    $files=@("$prefix@0x12000000")
    $log="$root/restore-solution-$stamp.log"
} else {
    $build="$root/firmware/project/build_sf32lb52-lchspi-ulp_hcpu"
    $map=Get-Content -LiteralPath "$build/sftool_param.json" -Raw | ConvertFrom-Json
    $entries=@($map.write_flash.files)
    if($map.chip -ne 'SF32LB52' -or $map.memory -ne 'NOR' -or $entries.Count -ne 3) {
        throw 'Unexpected device or flash layout.'
    }
    $files=@(foreach($entry in $entries | Sort-Object { [Convert]::ToUInt32($_.address.Substring(2),16) } -Descending) {
        $path=Join-Path $build $entry.path
        $address=[Convert]::ToUInt32($entry.address.Substring(2),16)
        $length=(Get-Item -LiteralPath $path).Length
        if($address -lt 0x12000000 -or $length -lt 1 -or ($address+$length) -gt 0x120E0000) {
            throw 'Firmware overlaps the existing Solution application or storage.'
        }
        "$path@$($entry.address)"
    })
    $log="$root/flash-hongqi-$stamp.log"
}
& $tool -c SF32LB52 -p $Port -b 460800 --connect-attempts 2 --quiet write_flash --verify @files *> $log
$result=$LASTEXITCODE
Get-Content -LiteralPath $log -Tail 24
if($result -ne 0) { throw "sftool failed with exit code $result. See $log." }
"Flash write and tool verification succeeded. Log: $log"