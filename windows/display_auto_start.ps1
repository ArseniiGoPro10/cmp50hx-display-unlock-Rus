$ErrorActionPreference = 'Continue'
$wlog = 'C:\TEST\display_auto_start_log.txt'
function WL($m) { Add-Content -LiteralPath $wlog -Value ((Get-Date -Format s) + ' ' + $m) -Encoding UTF8 }
WL '=== display_auto_start ==='
$py = 'C:\Users\ArseniiGoPro10\AppData\Local\Programs\Python\Python310\python.exe'
if (-not (Test-Path $py)) { WL "ABORT python missing $py"; exit 1 }
if (-not (Test-Path 'C:\TEST\win_step5b_replay.py')) { WL 'ABORT replay script missing'; exit 1 }

# Display output profile: DP (J3 / SOR0) or HDMI (J6 / SOR1).
# Edit C:\TEST\display_profile.txt to choose: DP, HDMI, or DP_ONCE (try DP once, then revert to HDMI).
$dispProfile = 'DP'
$dpOnce = $false
$dispProfileFile = 'C:\TEST\display_profile.txt'
if (Test-Path $dispProfileFile) {
    $p = (Get-Content -LiteralPath $dispProfileFile -Raw -ErrorAction SilentlyContinue)
    if ($p -match 'DP_ONCE') { $dispProfile = 'DP'; $dpOnce = $true }
    elseif ($p -match 'DP') { $dispProfile = 'DP' }
    elseif ($p -match 'HDMI') { $dispProfile = 'HDMI' }
}
if ($dispProfile -eq 'HDMI') {
    $switchScript = 'C:\TEST\win_uphy_hdmi_switch.py'
    $switchLog = 'C:\TEST\win_uphy_hdmi_switch_log.txt'
    $switchName = 'HDMI'
} else {
    $switchScript = 'C:\TEST\win_uphy_dp_switch.py'
    $switchLog = 'C:\TEST\win_uphy_dp_switch_log.txt'
    $switchName = 'DP'
}
WL ("display profile=" + $dispProfile + " switch=" + $switchScript)
if (-not (Test-Path $switchScript)) { WL ("ABORT uphy switch script missing " + $switchScript); exit 1 }

# wait until NVIDIA driver is loaded and sees the CMP 50HX
$ready = $false
for ($i = 0; $i -lt 180; $i++) {
    $svc = (& sc.exe query nvlddmkm 2>&1) -join "`n"
    $smi = (& 'C:\Windows\System32\nvidia-smi.exe' --query-gpu=name --format=csv,noheader 2>&1) -join "`n"
    if (($svc -match 'RUNNING') -and ($smi -match 'CMP 50HX')) { $ready = $true; break }
    Start-Sleep -Seconds 1
}
if (-not $ready) { WL 'ABORT nvlddmkm/nvidia-smi not ready'; exit 1 }
WL 'driver ready; settling 8s before Step-5B replay'
Start-Sleep -Seconds 8

$lockOk = $false
for ($attempt = 1; $attempt -le 2; $attempt++) {
    WL ("replay attempt " + $attempt)
    & $py 'C:\TEST\win_step5b_replay.py' --execute *>> 'C:\TEST\display_auto_python_out.txt'
    $rc = $LASTEXITCODE
    WL ("replay rc=" + $rc)
    if (Test-Path 'C:\TEST\win_step5b_replay_log.txt') {
        $tail = Get-Content 'C:\TEST\win_step5b_replay_log.txt' -Tail 12 -ErrorAction SilentlyContinue
        foreach ($l in $tail) { WL ("REPLAY " + $l) }
        $done = Get-Content 'C:\TEST\win_step5b_replay_log.txt' -Raw -ErrorAction SilentlyContinue
        if ($done -match 'STEP5B_REPLAY_DONE lock=1') { $lockOk = $true; break }
    }
    if ($attempt -lt 2) { Start-Sleep -Seconds 3 }
}
if (-not $lockOk) { WL 'WARN replay lock not confirmed; continuing to UPHY switch' }

WL ("running UPHY " + $switchName + " switch")
& $py $switchScript *>> 'C:\TEST\display_auto_python_out.txt'
WL ("uphy switch rc=" + $LASTEXITCODE)
if (Test-Path $switchLog) {
    $tail = Get-Content $switchLog -Tail 8 -ErrorAction SilentlyContinue
    foreach ($l in $tail) { WL ("UPHY " + $l) }
}
if ($dpOnce) {
    Set-Content -LiteralPath $dispProfileFile -Value 'HDMI' -Encoding ASCII
    WL 'DP_ONCE: profile reverted to HDMI for next boot'
}
WL '=== display_auto_start done ==='
exit 0
