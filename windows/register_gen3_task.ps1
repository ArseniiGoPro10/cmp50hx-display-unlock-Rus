$ErrorActionPreference = 'Stop'
$log = 'C:\TEST\register_gen3_task_log.txt'
function L($m) { Add-Content -LiteralPath $log -Value $m -Encoding UTF8; Write-Host $m }
Set-Content -LiteralPath $log -Value "=== register_gen3_task $(Get-Date -Format s) ===" -Encoding UTF8
try {
    $principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'not elevated' }
    if (-not (Test-Path -LiteralPath 'C:\TEST\gen3_auto_start.ps1')) { throw 'missing C:\TEST\gen3_auto_start.ps1' }
    if (-not (Test-Path -LiteralPath 'C:\TEST\win_gen3_auto.py')) { throw 'missing C:\TEST\win_gen3_auto.py' }
    if (-not (Test-Path -LiteralPath 'C:\TEST\set_refresh.ps1')) { throw 'missing C:\TEST\set_refresh.ps1' }
    $user = "$env:USERDOMAIN\$env:USERNAME"
    $action = New-ScheduledTaskAction -Execute 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe' -Argument '-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "C:\TEST\gen3_auto_start.ps1"'
    $trigger = New-ScheduledTaskTrigger -AtLogOn -User $user
    $trigger.Delay = 'PT35S'
    $principal2 = New-ScheduledTaskPrincipal -UserId $user -LogonType Interactive -RunLevel Highest
    $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable -ExecutionTimeLimit (New-TimeSpan -Minutes 5) -MultipleInstances IgnoreNew
    Register-ScheduledTask -TaskName '50HX Gen3 Auto' -Action $action -Trigger $trigger -Principal $principal2 -Settings $settings -Force | Out-Null
    L 'REGISTERED 50HX Gen3 Auto'
    $t = Get-ScheduledTask -TaskName '50HX Gen3 Auto'
    L ("State=" + $t.State + " User=" + $t.Principal.UserId + " RunLevel=" + $t.Principal.RunLevel)
    $t.Actions | ForEach-Object { L ("Action=" + $_.Execute + " " + $_.Arguments) }
    $t.Triggers | ForEach-Object { L ("Trigger=" + $_.CimClass.CimClassName + " Delay=" + $_.Delay) }
    $gen2 = Get-ScheduledTask -TaskName '50HX Gen2 Auto' -ErrorAction SilentlyContinue
    if ($gen2 -and $gen2.State -ne 'Disabled') {
        Disable-ScheduledTask -TaskName '50HX Gen2 Auto' | Out-Null
        L 'DISABLED 50HX Gen2 Auto (must not overwrite Gen3 policy)'
    }
} catch {
    L ("ERROR: " + $_.Exception.Message)
    exit 1
}
