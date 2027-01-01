$ErrorActionPreference = 'Continue'
$wlog = 'C:\TEST\gen3_auto_task_log.txt'
function WL($m) { Add-Content -LiteralPath $wlog -Value ((Get-Date -Format s) + ' ' + $m) -Encoding UTF8 }
WL '=== 50HX Gen3 Auto task start ==='
$py = 'C:\Users\ArseniiGoPro10\AppData\Local\Programs\Python\Python310\python.exe'
if (-not (Test-Path -LiteralPath $py)) { WL "ABORT python missing $py"; exit 1 }
if (-not (Test-Path -LiteralPath 'C:\TEST\win_gen3_auto.py')) { WL 'ABORT win_gen3_auto.py missing'; exit 1 }
$ready = $false
for ($i = 0; $i -lt 90; $i++) {
    $svc = (& sc.exe query nvlddmkm 2>&1) -join "`n"
    $smi = (& 'C:\Windows\System32\nvidia-smi.exe' --query-gpu=name --format=csv,noheader 2>&1) -join "`n"
    if (($svc -match 'RUNNING') -and ($smi -match 'CMP 50HX')) { $ready = $true; break }
    Start-Sleep -Seconds 1
}
if (-not $ready) { WL 'ABORT nvlddmkm/nvidia-smi not ready'; exit 1 }
# Wait for 50HX Display Auto (SYSTEM AtStartup task) to finish its replay + UPHY switch.
# Its WinRing0 replay/UPHY activity overlaps the DPMS-off window and keeps the GPU at P0.
try {
    $boot = (Get-CimInstance Win32_OperatingSystem -ErrorAction SilentlyContinue).LastBootUpTime
    $dispLog = 'C:\TEST\display_auto_start_log.txt'
    $dispDone = $false
    for ($i = 0; $i -lt 150; $i++) {
        $t = Get-ScheduledTask -TaskName '50HX Display Auto' -ErrorAction SilentlyContinue
        $running = $false
        if ($t) { $running = ($t.State -eq 'Running') }
        if (Test-Path -LiteralPath $dispLog) {
            $fi = Get-Item -LiteralPath $dispLog -ErrorAction SilentlyContinue
            $fresh = ($fi -and $boot -and ($fi.LastWriteTime -ge $boot))
            if ($fresh -and -not $running) {
                $tail = Get-Content -LiteralPath $dispLog -Tail 8 -ErrorAction SilentlyContinue
                if (($tail -join "`n") -match '=== display_auto_start done ===') { $dispDone = $true; break }
            }
        }
        Start-Sleep -Seconds 1
    }
    WL ("display_auto_done=" + $dispDone)
} catch {
    WL ("display_auto_wait_error=" + $_.Exception.Message)
}
# Apply volatile SS0/SS1 FEAT SM-speed/Tensor override before Gen3 link training (win_gen2_kick is disabled in Gen3 mode).
& $py 'C:\TEST\win_ss_unlock.py' *>> 'C:\TEST\win_ss_unlock_out.txt'
WL ("win_ss_unlock rc=" + $LASTEXITCODE)
WL 'driver ready; running win_gen3_auto.py'
& $py 'C:\TEST\win_gen3_auto.py' *>> 'C:\TEST\win_gen3_auto_out.txt'
$rc = $LASTEXITCODE
WL ("win_gen3_auto rc=" + $rc)
if ($rc -eq 0) {
    Start-Sleep -Seconds 1
    try {
        $sr = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File 'C:\TEST\set_refresh.ps1' -Hz 200 2>&1 | Out-String
        WL ("refresh_200: " + (($sr -replace "`r?`n", ' | ').Trim()))
        $nv = Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Where-Object { $_.Name -match 'NVIDIA' } | Select-Object -First 1
        if ($nv) { WL ("refresh_now=" + $nv.CurrentHorizontalResolution + "x" + $nv.CurrentVerticalResolution + "@" + $nv.CurrentRefreshRate) }
    } catch {
        WL ("refresh_200_error=" + $_.Exception.Message)
    }
}
if (Test-Path -LiteralPath 'C:\TEST\win_gen3_auto_log.txt') {
    $tail = Get-Content -LiteralPath 'C:\TEST\win_gen3_auto_log.txt' -Tail 14 -ErrorAction SilentlyContinue
    foreach ($l in $tail) { WL ("LOG " + $l) }
}
WL '=== 50HX Gen3 Auto task done ==='
exit $rc
