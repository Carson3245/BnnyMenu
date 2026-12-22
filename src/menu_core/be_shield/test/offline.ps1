#Requires -RunAsAdministrator
#Requires -Version 5.1
param(
    [string]$ClientPath = (Join-Path $PSScriptRoot "..\bin\shield_client.exe"),
    [int]$SettleSeconds = 2
)

$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$bin = Join-Path $root "bin"
$client = [System.IO.Path]::GetFullPath($ClientPath)
$script:failed = $false
$target = $null

function Check([string]$Name, [bool]$Ok, [string]$Detail = "") {
    if ($Ok) {
        Write-Host "[PASS] $Name" -ForegroundColor Green
    }
    else {
        Write-Host "[FAIL] $Name $Detail" -ForegroundColor Red
        $script:failed = $true
    }
}

if (-not (Test-Path -LiteralPath $client)) {
    throw "missing client: $client"
}

if (-not (Test-Path -LiteralPath (Join-Path $bin "host.exe")) -or
    -not (Test-Path -LiteralPath (Join-Path $bin "payload.dll"))) {
    & (Join-Path $root "build.ps1")
}

$ping = & $client ping 2>&1
if ($LASTEXITCODE -ne 0) {
    throw "driver not reachable ($ping). Run ..\install.ps1 elevated first, then retry."
}

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class BeShieldVq
{
    [StructLayout(LayoutKind.Sequential)]
    public struct MEMORY_BASIC_INFORMATION
    {
        public IntPtr BaseAddress;
        public IntPtr AllocationBase;
        public uint AllocationProtect;
        public IntPtr RegionSize;
        public uint State;
        public uint Protect;
        public uint Type;
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern IntPtr OpenProcess(uint access, bool inherit, int pid);

    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern UIntPtr VirtualQueryEx(IntPtr process, IntPtr address,
        out MEMORY_BASIC_INFORMATION info, UIntPtr length);

    [DllImport("kernel32.dll")]
    public static extern bool CloseHandle(IntPtr handle);

    public static string Query(int pid, ulong address)
    {
        IntPtr process = OpenProcess(0x0410, false, pid);
        if (process == IntPtr.Zero)
            return "open-failed:" + Marshal.GetLastWin32Error();

        MEMORY_BASIC_INFORMATION info;
        UIntPtr result = VirtualQueryEx(process, (IntPtr)(long)address, out info,
            (UIntPtr)Marshal.SizeOf(typeof(MEMORY_BASIC_INFORMATION)));
        int error = Marshal.GetLastWin32Error();
        CloseHandle(process);

        if (result == UIntPtr.Zero)
            return "query-failed:" + error;

        return string.Format("base=0x{0:x} size=0x{1:x} state=0x{2:x} protect=0x{3:x}",
            info.BaseAddress.ToInt64(), info.RegionSize.ToInt64(), info.State, info.Protect);
    }
}
"@

$log = Join-Path $env:TEMP "be_shield_offline_host.log"
Remove-Item -LiteralPath $log -ErrorAction SilentlyContinue

try {
    $target = Start-Process -FilePath (Join-Path $bin "host.exe") `
        -ArgumentList "`"$(Join-Path $bin 'payload.dll')`"" `
        -WorkingDirectory $bin -PassThru -RedirectStandardOutput $log -WindowStyle Hidden

    $deadline = (Get-Date).AddSeconds(10)
    do {
        Start-Sleep -Milliseconds 250
        $lines = @(Get-Content -LiteralPath $log -ErrorAction SilentlyContinue)
    } while (-not ($lines -match '^pid=') -and (Get-Date) -lt $deadline)

    if (-not ($lines -match '^pid=')) {
        throw "host did not start; log: $log"
    }

    $pidValue = $target.Id
    Write-Host "target pid: $pidValue"

    $walk = & $client walk $pidValue
    if ($LASTEXITCODE -ne 0) {
        throw "walk failed"
    }

    $entry = @($walk | Where-Object { $_ -match '\s+payload\.dll$' } | Select-Object -First 1)
    if (-not $entry) {
        throw "payload.dll not present in the PEB walk; host log: $log"
    }

    $parts = ($entry[0].Trim() -split '\s+')
    $base = [Convert]::ToUInt64($parts[0], 16)
    $size = [Convert]::ToUInt64($parts[1], 16)
    $hexBase = "0x{0:x}" -f $base
    $hexSize = "0x{0:x}" -f $size
    Write-Host ("payload: base={0} size={1}" -f $hexBase, $hexSize)

    $beforeModule = $null
    try {
        $beforeModule = (Get-Process -Id $pidValue).Modules |
            Where-Object { $_.ModuleName -ieq "payload.dll" } |
            Select-Object -First 1
    }
    catch { }

    $vadBefore = [BeShieldVq]::Query($pidValue, $base)

    Check "payload.dll visible in PEB walk" $true
    Check "payload.dll visible in module list" ($null -ne $beforeModule)
    Check "VAD committed before hide" ($vadBefore -match 'state=0x1000') $vadBefore

    & $client hide-module $pidValue $hexBase $hexSize
    $hideOk = ($LASTEXITCODE -eq 0)
    Check "hide-module returned 0" $hideOk

    if ($hideOk) {
        Start-Sleep -Seconds $SettleSeconds

        $afterWalk = & $client walk $pidValue
        $stillListed = @($afterWalk | Where-Object { $_ -match '\s+payload\.dll$' })
        Check "payload.dll gone from PEB walk" ($stillListed.Count -eq 0)

        $afterModule = $null
        try {
            $afterModule = (Get-Process -Id $pidValue).Modules |
                Where-Object { $_.ModuleName -ieq "payload.dll" } |
                Select-Object -First 1
        }
        catch { }
        Check "payload.dll gone from module list" ($null -eq $afterModule)

        $vadAfter = [BeShieldVq]::Query($pidValue, $base)
        Check "VAD no longer committed at base" (-not ($vadAfter -match 'state=0x1000')) $vadAfter

        $tickA = (Get-Content -LiteralPath $log | Select-String '^tick=' | Select-Object -Last 1).Line
        Start-Sleep -Seconds 2
        $tickB = (Get-Content -LiteralPath $log | Select-String '^tick=' | Select-Object -Last 1).Line
        $alive = $null -ne (Get-Process -Id $pidValue -ErrorAction SilentlyContinue)
        Check "host still executes payload after hide" ($alive -and $tickA -ne $tickB) "$tickA -> $tickB"

        & $client unhide-range $pidValue $hexBase $hexSize
        Check "unhide-range returned 0" ($LASTEXITCODE -eq 0)

        Start-Sleep -Seconds 1
        $vadRestored = [BeShieldVq]::Query($pidValue, $base)
        Check "VAD committed after unhide" ($vadRestored -match 'state=0x1000') $vadRestored
    }
}
finally {
    if ($target -and -not $target.HasExited) {
        Stop-Process -Id $target.Id -Force -ErrorAction SilentlyContinue
    }
}

if ($script:failed) {
    Write-Host "RESULT: FAIL" -ForegroundColor Red
    exit 1
}

Write-Host "RESULT: PASS" -ForegroundColor Green
exit 0
