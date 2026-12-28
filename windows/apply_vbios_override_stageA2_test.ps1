<#
.SYNOPSIS
  CMP 50HX (TU102) Stage A2: same validated VBIOS v1 override, but with the full
  CMP40HX-proven official RM key set for the GSP path (RMEnableIMP=0, notify-cfg skip,
  display mux off, HDCP offload off). REVERSIBLE TEST; dry-run by default.

  Does NOT set RmDisableGsp (BSOD 0x3B), does NOT set RmDisableGspLoad=1 (keeps full GSP),
  does NOT touch SPI, drivers, or nvlddmkm.sys. Requires -Execute after He's GO.
#>
[CmdletBinding()]
param(
    [string]$VbiosPath = 'C:\Users\user\Documents\CMP_50_HX\cmp50hx_vbios_override_v1.bin',
    [string]$ExpectedSha256 = 'AC36A1C0C935296AA8DA7BAF8698A09CE378C60490176BE2C1930A96FDB850F8',
    [switch]$Execute
)
$ErrorActionPreference = 'Stop'
$keyPath = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0003'
$expectedDevice = 'pci\ven_10de&dev_1e09'
if (-not (Test-Path -LiteralPath $VbiosPath)) { throw "VBIOS file not found: $VbiosPath" }
$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $VbiosPath))
$sha = (Get-FileHash -LiteralPath $VbiosPath -Algorithm SHA256).Hash
if ($sha -ne $ExpectedSha256) { throw "VBIOS SHA256 mismatch: $sha" }
if ($bytes.Length -ne 328704 -or $bytes[0] -ne 0x55 -or $bytes[1] -ne 0xAA) { throw "Invalid override payload (len=$($bytes.Length))" }
if (-not (Test-Path -LiteralPath $keyPath)) { throw "GPU class key missing: $keyPath" }
$p = Get-ItemProperty -LiteralPath $keyPath
if ($p.MatchingDeviceId -ne $expectedDevice) { throw "MatchingDeviceId mismatch: $($p.MatchingDeviceId)" }
if ($p.DriverVersion -ne '32.0.16.2147') { throw "Unexpected driver version: $($p.DriverVersion)" }
if ($p.EnableGpuFirmware -ne 1) { Write-Host "WARNING: baseline EnableGpuFirmware=$($p.EnableGpuFirmware) (Stage A2 expects 1/GSP; override only with GO)" -ForegroundColor Yellow }

$remove = @('RmDisableGsp', 'romOverride00', 'DevicesConnected')
$dwords = [ordered]@{
    'AdapterType'                          = 1
    'EnableMsHybrid'                       = 0
    'EnableGpuFirmware'                    = 1     # KEEP GSP mode: 621.47 host-RM removes KernelDisplay
    'RMDisableOptimalPowerForPadlinkPll'   = 1
    'RMDisableDispClkDisablement'          = 1
    'RmDispLowPowerFeatures'               = 0
    'RmDispInitLatencyDispclkOptimization' = 0
    'RMI2cValidatedPortMask'               = 0x3FF
    'RMI2cRevalidateDdcPortWAR'            = 1
    # NEW in Stage A2: CMP40HX-proven RM barriers (official keys)
    'RMEnableIMP'                          = 0
    'RMDisableDispNotifyCfgCmd'            = 1
    'RmDisableDisplayMux'                  = 17    # 0x11
    'RmDpuHdcpOffload'                     = 0
    'RmDisableHdcp22'                      = 1
    'RMHdcpOffload'                        = 0
}
Write-Host "Target key : $keyPath"
Write-Host "Device     : $($p.MatchingDeviceId) / $($p.DriverDesc) / $($p.DriverVersion)"
Write-Host "VBIOS      : $VbiosPath ($($bytes.Length) B, SHA256=$sha)"
foreach ($kv in $dwords.GetEnumerator()) { Write-Host ("  {0,-40} = {1} (0x{1:X})" -f $kv.Key, $kv.Value) }
Write-Host "Will remove: $($remove -join ', ')"
Write-Host "Will NOT set: RmDisableGsp, RmDisableGspLoad, romOverrideXX"
if (-not $Execute) { Write-Host "DRY-RUN: nothing written. Re-run with -Execute after He's GO." -ForegroundColor Cyan; return }

$ts = Get-Date -Format 'yyyyMMdd_HHmmss'
$backup = "C:\TEST\reg_backup_gpu_0003_before_stageA2_$ts.reg"
& reg.exe export 'HKLM\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0003' $backup /y | Out-Null
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $backup)) { throw "Registry backup failed" }
Write-Host "Backup     : $backup" -ForegroundColor Green

foreach ($n in $remove) { Remove-ItemProperty -LiteralPath $keyPath -Name $n -ErrorAction SilentlyContinue }
Set-ItemProperty -LiteralPath $keyPath -Name 'vbios' -Value $bytes -Type Binary
foreach ($kv in $dwords.GetEnumerator()) {
    Set-ItemProperty -LiteralPath $keyPath -Name $kv.Key -Value $kv.Value -Type DWord
}
$rb = Get-ItemProperty -LiteralPath $keyPath
if ($rb.vbios.Length -ne $bytes.Length) { throw "vbios readback length mismatch" }
foreach ($kv in $dwords.GetEnumerator()) {
    if ($rb.($kv.Key) -ne $kv.Value) { throw "readback mismatch for $($kv.Key)" }
}
Write-Host "STAGE A2 APPLIED. Reboot Windows (full restart) via He's approved method." -ForegroundColor Green
