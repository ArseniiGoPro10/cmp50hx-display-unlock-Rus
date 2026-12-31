param([Parameter(Mandatory=$true)][int]$Hz, [string]$Device)
$ErrorActionPreference='Stop'
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class DispMode {
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Ansi)]
    public struct DEVMODE {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=32)] public string dmDeviceName;
        public short dmSpecVersion; public short dmDriverVersion; public short dmSize; public short dmDriverExtra;
        public int dmFields;
        public int dmPositionX; public int dmPositionY; public int dmDisplayOrientation; public int dmDisplayFixedOutput;
        public short dmColor; public short dmDuplex; public short dmYResolution; public short dmTTOption; public short dmCollate;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=32)] public string dmFormName;
        public short dmLogPixels; public int dmBitsPerPel; public int dmPelsWidth; public int dmPelsHeight;
        public int dmDisplayFlags; public int dmDisplayFrequency;
        public int dmICMMethod; public int dmICMIntent; public int dmMediaType; public int dmDitherType; public int dmReserved1; public int dmReserved2; public int dmPanningWidth; public int dmPanningHeight;
    }
    [DllImport("user32.dll", CharSet=CharSet.Ansi)]
    public static extern bool EnumDisplaySettingsA(string dev, int modeNum, ref DEVMODE dm);
    [DllImport("user32.dll", CharSet=CharSet.Ansi)]
    public static extern int ChangeDisplaySettingsExA(string dev, ref DEVMODE dm, IntPtr hwnd, int flags, IntPtr lp);
}
"@
$dev = $Device
if (-not $dev) {
    Add-Type -AssemblyName System.Windows.Forms
    $dev = [System.Windows.Forms.Screen]::PrimaryScreen.DeviceName
}
$dm = New-Object DispMode+DEVMODE
$dm.dmSize = [Runtime.InteropServices.Marshal]::SizeOf([type][DispMode+DEVMODE])
if (-not [DispMode]::EnumDisplaySettingsA($dev, -1, [ref]$dm)) { throw "EnumDisplaySettings failed device=$dev" }
"device=$dev current=${($dm.dmPelsWidth)}x${($dm.dmPelsHeight)}@$($dm.dmDisplayFrequency)Hz bits=$($dm.dmBitsPerPel)"
$dm.dmDisplayFrequency = $Hz
$dm.dmFields = $dm.dmFields -bor 0x400000 -bor 0x80000 -bor 0x40000
$r = [DispMode]::ChangeDisplaySettingsExA($dev, [ref]$dm, [IntPtr]::Zero, 0x00000001, [IntPtr]::Zero)
"ChangeDisplaySettingsEx flags=registry result=$r"
if ($r -ne 0) {
    $r2 = [DispMode]::ChangeDisplaySettingsExA($dev, [ref]$dm, [IntPtr]::Zero, 0x00000000, [IntPtr]::Zero)
    "ChangeDisplaySettingsEx flags=0 result=$r2"
}
$dm2 = New-Object DispMode+DEVMODE
$dm2.dmSize = [Runtime.InteropServices.Marshal]::SizeOf([type][DispMode+DEVMODE])
if ([DispMode]::EnumDisplaySettingsA($dev, -1, [ref]$dm2)) { "after=${($dm2.dmPelsWidth)}x${($dm2.dmPelsHeight)}@$($dm2.dmDisplayFrequency)Hz" }
