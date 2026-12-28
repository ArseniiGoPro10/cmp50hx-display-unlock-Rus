param([switch]$Execute)
# hs51 deploy (NO reboot). Dry run unless -Execute is passed. Backs up ESP EFI and log first.
$ErrorActionPreference = 'Stop'
$log = 'C:\TEST\deploy_hs51_only_log.txt'
function L($m) { Add-Content -LiteralPath $log -Value $m -Encoding UTF8; Write-Host $m }
$expected = 'AEA68A0A9111502EB5D7A27568FB66613CE660F33D4FF5DB5B7176C1321537F8'
$src = 'C:\Users\user\Documents\Default Project\cmp50hx_research\cmp50hx-unlock\efi-unlock-hs51\50HXUNLK_HS51.EFI'
if (-not (Test-Path -LiteralPath $src)) { throw "missing $src" }
$h = (Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash
Write-Host "hs51 EFI: $src"
Write-Host "sha256=$h"
if ($h -ne $expected) { throw "hs51 EFI sha mismatch: $h" }
if (-not $Execute) {
    Write-Host "DRY-RUN: will mount ESP S:, archive S:\50hx_log.txt, backup S:\EFI\50HX\50HXUNLK.EFI, copy hs51 -> S:\EFI\50HX\50HXUNLK.EFI, verify, dismount. No reboot."
    Write-Host "Re-run with -Execute after He's GO."
    return
}
Set-Content -LiteralPath $log -Value "=== deploy_hs51_only $(Get-Date -Format s) ===" -Encoding UTF8
$mounted = $false
try {
    $principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'not elevated' }
    $existingDrives = @([System.IO.DriveInfo]::GetDrives() | ForEach-Object { $_.Name.ToUpperInvariant() })
    if ($existingDrives -contains 'S:\') { throw 'S: already in use before mount' }
    & 'C:\Windows\System32\mountvol.exe' S: /S | Out-Null
    $mounted = $true
    Start-Sleep -Milliseconds 800
    if (-not (Test-Path 'S:\EFI')) { throw 'mounted S: has no \EFI' }
    $ts = Get-Date -Format 'yyyyMMdd_HHmmss'
    if (Test-Path 'S:\50hx_log.txt') {
        $arch = "C:\TEST\50hx_log.before_hs51_$ts.txt"
        Copy-Item -LiteralPath 'S:\50hx_log.txt' -Destination $arch -Force
        L "archived S:\50hx_log.txt -> $arch sha=$((Get-FileHash -LiteralPath $arch -Algorithm SHA256).Hash)"
    }
    $espdir = 'S:\EFI\50HX'
    if (-not (Test-Path $espdir)) { New-Item -ItemType Directory -Path $espdir -Force | Out-Null }
    $cur = Join-Path $espdir '50HXUNLK.EFI'
    if (Test-Path $cur) {
        if (-not (Test-Path 'C:\TEST\esp_backups')) { New-Item -ItemType Directory -Path 'C:\TEST\esp_backups' -Force | Out-Null }
        $bak = "C:\TEST\esp_backups\50HXUNLK.before_hs51_$ts.efi"
        Copy-Item -LiteralPath $cur -Destination $bak -Force
        L "backed up current ESP EFI sha=$((Get-FileHash -LiteralPath $cur -Algorithm SHA256).Hash) -> $bak"
    }
    Copy-Item -LiteralPath $src -Destination $cur -Force
    $after = (Get-FileHash -LiteralPath $cur -Algorithm SHA256).Hash
    L "deployed hs51 -> $cur sha256=$after"
    if ($after -ne $expected) { throw 'deployed EFI sha mismatch' }
    L 'DEPLOY_DONE_NO_REBOOT'
} catch {
    L ("ERROR: " + $_.Exception.Message)
    exit 1
} finally {
    if ($mounted) { try { & 'C:\Windows\System32\mountvol.exe' S: /D | Out-Null } catch {} }
    L 'esp_dismounted'
}



