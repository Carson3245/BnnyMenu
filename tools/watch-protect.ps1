# watch-protect.ps1 - log page-protection transitions in a live process.
#
# Themida decrypts a section, flips it to execute, then runs it. The flip is the
# unpack event, and it is visible from outside the process: VirtualQueryEx over
# the module range, sampled, diffed. No debugger, no breakpoints, nothing for
# the anti-debug checks to find.
#
#   .\watch-protect.ps1 -Name MenaceEngine -Seconds 20 -Out transitions.txt
#   .\watch-protect.ps1 -Name GTA5_Enhanced -Module 1Apgjk9lVK.dll -Seconds 20

param(
    [int]$ProcessId = 0,
    [string]$Name = "",
    [string]$Module = "",
    [int]$Seconds = 20,
    [int]$IntervalMs = 5,
    [string]$Out = "transitions.txt"
)

if (-not $ProcessId -and $Name) {
    $proc = Get-Process -Name $Name -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $proc) { throw "process $Name is not running" }
    $ProcessId = $proc.Id
}
if (-not $ProcessId) { throw "pass -ProcessId or -Name" }

$range = @{ Base = [UInt64]0; Size = [UInt64]0 }
if ($Module) {
    $m = Get-Process -Id $ProcessId | Select-Object -ExpandProperty Modules |
         Where-Object { $_.ModuleName -eq $Module } | Select-Object -First 1
    if (-not $m) { throw "module $Module is not loaded in pid $ProcessId" }
    $range.Base = [UInt64]$m.BaseAddress
    $range.Size = [UInt64]$m.ModuleMemorySize
}

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Diagnostics;

public static class ProtectWatch
{
    [StructLayout(LayoutKind.Sequential)]
    public struct MBI
    {
        public IntPtr Base;
        public IntPtr Alloc;
        public uint AllocProtect;
        public uint Align1;
        public IntPtr Size;
        public uint State;
        public uint Protect;
        public uint Type;
        public uint Align2;
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr OpenProcess(uint access, bool inherit, int pid);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr VirtualQueryEx(IntPtr h, IntPtr addr, out MBI mbi, IntPtr len);

    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr h);

    const uint QUERY = 0x0400;

    static string Name(uint p)
    {
        switch (p & 0xFF)
        {
            case 0x01: return "NOACCESS";
            case 0x02: return "R";
            case 0x04: return "RW";
            case 0x08: return "WC";
            case 0x10: return "X";
            case 0x20: return "RX";
            case 0x40: return "RWX";
            case 0x80: return "WCX";
            default: return "0x" + p.ToString("X2");
        }
    }

    public static int Run(int pid, ulong baseAddr, ulong size, int seconds, int intervalMs, string outPath)
    {
        IntPtr h = OpenProcess(QUERY, false, pid);
        if (h == IntPtr.Zero)
        {
            Console.WriteLine("OpenProcess failed: " + Marshal.GetLastWin32Error());
            return 1;
        }

        ulong lo = baseAddr, hi = size > 0 ? baseAddr + size : 0x7FFFFFFFFFFFUL;
        var last = new Dictionary<ulong, uint>();
        var writer = new StreamWriter(outPath, false, Encoding.ASCII);
        writer.WriteLine("# t(ms) address size from -> to   state type");

        var sw = Stopwatch.StartNew();
        long flips = 0;

        while (sw.Elapsed.TotalSeconds < seconds)
        {
            ulong at = baseAddr;
            while (at < hi)
            {
                MBI m;
                if (VirtualQueryEx(h, (IntPtr)at, out m, (IntPtr)Marshal.SizeOf(typeof(MBI))) == IntPtr.Zero)
                    break;

                ulong start = (ulong)m.Base;
                ulong len = (ulong)m.Size;
                if (len == 0) break;

                uint prev;
                if (!last.TryGetValue(start, out prev))
                {
                    last[start] = m.Protect;
                }
                else if (prev != m.Protect)
                {
                    writer.WriteLine(string.Format("{0} 0x{1:X} 0x{2:X} {3} -> {4}  state 0x{5:X} type 0x{6:X}",
                        sw.ElapsedMilliseconds, start, len, Name(prev), Name(m.Protect), m.State, m.Type));
                    last[start] = m.Protect;
                    if ((m.Protect & 0xFF) == 0x20 || (m.Protect & 0xFF) == 0x40)
                        flips++;
                }

                at = start + len;
            }
            System.Threading.Thread.Sleep(intervalMs);
        }

        writer.Close();
        CloseHandle(h);
        Console.WriteLine("executable transitions: " + flips + "  -> " + outPath);
        return 0;
    }
}
'@ -Language CSharp

$target = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path (Get-Location) $Out }
$rc = [ProtectWatch]::Run($ProcessId, $range.Base, $range.Size, $Seconds, $IntervalMs, $target)
exit $rc
