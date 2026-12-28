$ErrorActionPreference = 'Continue'
$wlog = 'C:\TEST\gen2_auto_start_log.txt'
function WL($m) { Add-Content -LiteralPath $wlog -Value ((Get-Date -Format s) + ' ' + $m) -Encoding UTF8 }
WL '=== gen2_auto_start ==='
$py = 'C:\Users\ArseniiGoPro10\AppData\Local\Programs\Python\Python310\python.exe'
$ready = $false
for ($i = 0; $i -lt 120; $i++) {
    $svc = (& sc.exe query nvlddmkm 2>&1) -join "`n"
    $smi = (& 'C:\Windows\System32\nvidia-smi.exe' --query-gpu=name --format=csv,noheader 2>&1) -join "`n"
    if (($svc -match 'RUNNING') -and ($smi -match 'CMP 50HX')) { $ready = $true; break }
    Start-Sleep -Seconds 1
}
if (-not $ready) { WL 'ABORT nvlddmkm/nvidia-smi not ready'; exit 1 }
WL 'driver ready; running win_gen2_kick.py'
& $py 'C:\TEST\win_gen2_kick.py' *>> 'C:\TEST\gen2_auto_python_out.txt'
$rc = $LASTEXITCODE
WL ("win_gen2_kick rc=" + $rc)
if (Test-Path 'C:\TEST\win_gen2_kick_log.txt') {
    $tail = Get-Content 'C:\TEST\win_gen2_kick_log.txt' -Tail 25 -ErrorAction SilentlyContinue
    foreach ($l in $tail) { WL ("LOG " + $l) }
}
exit $rc
