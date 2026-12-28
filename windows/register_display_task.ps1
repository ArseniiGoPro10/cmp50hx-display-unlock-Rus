$ErrorActionPreference = 'Stop'
$log = 'C:\TEST\register_display_task_log.txt'
function L($m) { Add-Content -LiteralPath $log -Value $m -Encoding UTF8; Write-Host $m }
Set-Content -LiteralPath $log -Value "=== register_display_task $(Get-Date -Format s) ===" -Encoding UTF8
try {
    $principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'not elevated' }
    $script = 'C:\TEST\display_auto_start.ps1'
    if (-not (Test-Path $script)) { throw "missing $script" }
    $action = New-ScheduledTaskAction -Execute 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe' -Argument '-NoProfile -ExecutionPolicy Bypass -File "C:\TEST\display_auto_start.ps1"'
    $trigger = New-ScheduledTaskTrigger -AtStartup
    $trigger.Delay = 'PT30S'
    $principal2 = New-ScheduledTaskPrincipal -UserId 'NT AUTHORITY\SYSTEM' -LogonType ServiceAccount -RunLevel Highest
    $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable -ExecutionTimeLimit (New-TimeSpan -Minutes 5) -MultipleInstances IgnoreNew
    Register-ScheduledTask -TaskName '50HX Display Auto' -Action $action -Trigger $trigger -Principal $principal2 -Settings $settings -Force | Out-Null
    L 'REGISTERED'
    $t = Get-ScheduledTask -TaskName '50HX Display Auto'
    L ("State=" + $t.State + " User=" + $t.Principal.UserId + " RunLevel=" + $t.Principal.RunLevel)
    $t.Actions | ForEach-Object { L ("Action=" + $_.Execute + " " + $_.Arguments) }
    $t.Triggers | ForEach-Object { L ("Trigger=" + $_.CimClass.CimClassName + " Delay=" + $_.Delay) }
} catch {
    L ("ERROR: " + $_.Exception.Message)
    exit 1
}
