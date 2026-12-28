param(
    [ValidateSet('Default','HostRM','GSP')]
    [string]$Mode = 'Default',
    [switch]$Execute
)
# Stage C: switch 621.47 GSP policy while keeping Stage A2 display keys + v2 override.
# Dry-run unless -Execute. Never writes RmDisableGsp=1. Backs up 0003 first.
$ErrorActionPreference = 'Stop'
$keyPath = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0003'
$expectedDevice = 'pci\ven_10de&dev_1e09'
if (-not (Test-Path -LiteralPath $keyPath)) { throw "GPU class key missing: $keyPath" }
$p = Get-ItemProperty -LiteralPath $keyPath
if ($p.MatchingDeviceId -ne $expectedDevice) { throw "MatchingDeviceId mismatch: $($p.MatchingDeviceId)" }
if ($p.DriverVersion -ne '32.0.16.2147') { throw "Unexpected driver version: $($p.DriverVersion)" }
if ($null -eq $p.vbios -or $p.vbios.Length -ne 328704) { throw "v2 vbios override missing or wrong size" }

$remove = @('RmDisableGsp', 'romOverride00', 'DevicesConnected', 'VixLoaderPreviousEnableGpuFirmware')
$dwords = [ordered]@{
    'AdapterType'                          = 1
    'EnableMsHybrid'                       = 0
    'RMDisableOptimalPowerForPadlinkPll'   = 1
    'RMDisableDispClkDisablement'          = 1
    'RmDispLowPowerFeatures'               = 0
    'RmDispInitLatencyDispclkOptimization' = 0
    'RMI2cValidatedPortMask'               = 0x3FF
    'RMI2cRevalidateDdcPortWAR'            = 1
    'RMEnableIMP'                          = 0
    'RMDisableDispNotifyCfgCmd'            = 1
    'RmDisableDisplayMux'                  = 17
    'RmDpuHdcpOffload'                     = 0
    'RmDisableHdcp22'                      = 1
    'RMHdcpOffload'                        = 0
}
switch ($Mode) {
    'Default' {
        # Panchovix loader default state: EnableGpuFirmware absent or 0x12; no RmDisableGspLoad.
        $remove += 'RmDisableGspLoad'
        $dwords['EnableGpuFirmware'] = 0x12
    }
    'HostRM' {
        # CMP40HX/Cyridd default V19 host-RM profile: GSP off, RmDisableGspLoad=1.
        $dwords['EnableGpuFirmware'] = 0
        $dwords['RmDisableGspLoad'] = 1
    }
    'GSP' {
        # Cyridd GSP-on profile style: EnableGpuFirmware=1, RmDisableGspLoad removed.
        $remove += 'RmDisableGspLoad'
        $dwords['EnableGpuFirmware'] = 1
    }
}
Write-Host "Stage C mode: $Mode"
Write-Host "Target key  : $keyPath"
Write-Host "VBIOS       : $($p.vbios.Length) B (override kept)"
foreach ($kv in $dwords.GetEnumerator()) { Write-Host ("  {0,-40} = {1} (0x{1:X})" -f $kv.Key, $kv.Value) }
Write-Host "Will remove: $($remove -join ', ')"
Write-Host "Will NEVER set: RmDisableGsp=1 (BSOD 0x3B)"
if (-not $Execute) { Write-Host "DRY-RUN: nothing written. Re-run with -Mode $Mode -Execute after He's GO." -ForegroundColor Cyan; return }

$ts = Get-Date -Format 'yyyyMMdd_HHmmss'
$backup = "C:\TEST\reg_backup_gpu_0003_before_stageC_${Mode}_$ts.reg"
& reg.exe export 'HKLM\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0003' $backup /y | Out-Null
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $backup)) { throw "Registry backup failed" }
Write-Host "Backup      : $backup" -ForegroundColor Green
foreach ($n in $remove) { Remove-ItemProperty -LiteralPath $keyPath -Name $n -ErrorAction SilentlyContinue }
foreach ($kv in $dwords.GetEnumerator()) { Set-ItemProperty -LiteralPath $keyPath -Name $kv.Key -Value $kv.Value -Type DWord }
$rb = Get-ItemProperty -LiteralPath $keyPath
foreach ($kv in $dwords.GetEnumerator()) {
    if ($rb.($kv.Key) -ne $kv.Value) { throw "readback mismatch for $($kv.Key)" }
}
Write-Host "STAGE C ($Mode) APPLIED. Full reboot Windows via He's approved method." -ForegroundColor Green
