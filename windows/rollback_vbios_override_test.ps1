<#
.SYNOPSIS
  Roll back CMP 50HX (TU102) software VBIOS override and all test RM keys.
  Can be run in Safe Mode / WinRE (driver not loaded) or normal Windows.
  Does NOT touch SPI or driver files.
#>
[CmdletBinding()]
param([switch]$Execute)
$ErrorActionPreference = 'Stop'
$keyPath = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0003'
$expectedDevice = 'pci\ven_10de&dev_1e09'
if (-not (Test-Path -LiteralPath $keyPath)) { throw "GPU class key missing: $keyPath" }
$p = Get-ItemProperty -LiteralPath $keyPath
if ($p.MatchingDeviceId -ne $expectedDevice) { throw "MatchingDeviceId mismatch: $($p.MatchingDeviceId)" }

$remove = @(
    'vbios','romOverride00','RMDisableOptimalPowerForPadlinkPll','RMDisableDispClkDisablement',
    'RmDispLowPowerFeatures','RmDispInitLatencyDispclkOptimization','RMI2cValidatedPortMask',
    'RMI2cRevalidateDdcPortWAR','RmDisableDisplayMux','RmDisableGspLoad','RMEnableIMP',
    'RMDisableDispNotifyCfgCmd','RmDisableGsp','RmDpuHdcpOffload','RmDisableHdcp22',
    'RMHdcpOffload','DevicesConnected'
)
Write-Host "Target key: $keyPath"
Write-Host "Will remove (if present): $($remove -join ', ')"
Write-Host "Will restore baseline: AdapterType=1 EnableMsHybrid=1 EnableGpuFirmware=1 RmGspBootInitialShift=2 RMPcieLinkSpeed=5"
if (-not $Execute) { Write-Host "DRY-RUN: nothing changed. Re-run with -Execute." -ForegroundColor Cyan; return }

foreach ($n in $remove) { Remove-ItemProperty -LiteralPath $keyPath -Name $n -ErrorAction SilentlyContinue }
Set-ItemProperty -LiteralPath $keyPath -Name 'AdapterType' -Value 1 -Type DWord
Set-ItemProperty -LiteralPath $keyPath -Name 'EnableMsHybrid' -Value 1 -Type DWord
Set-ItemProperty -LiteralPath $keyPath -Name 'EnableGpuFirmware' -Value 1 -Type DWord
Set-ItemProperty -LiteralPath $keyPath -Name 'RmGspBootInitialShift' -Value 2 -Type DWord
Set-ItemProperty -LiteralPath $keyPath -Name 'RMPcieLinkSpeed' -Value 5 -Type DWord
Write-Host "ROLLBACK DONE. Restart Windows (or restart GPU device if driver is loaded and healthy)." -ForegroundColor Green
