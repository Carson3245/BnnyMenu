# dump-module.ps1 - one module range out of a live process, user mode.
#
# Unlike dump-pid.ps1 this reads a single base..base+size range, which is what
# an injected payload needs: the loader already told us where it is and how big
# it is, so the game's several gigabytes of committed memory stay untouched.
#
#   .\dump-module.ps1 -Name GTA5_Enhanced -Base 0x7ff990200000 -Size 0x011c0000 -Out menace.payload

param(
    [int]$ProcessId = 0,
    [string]$Name = "",
    [Parameter(Mandatory = $true)][UInt64]$Base,
    [Parameter(Mandatory = $true)][UInt64]$Size,
    [string]$Out = "module.dump"
)

if (-not $ProcessId -and $Name) {
    $proc = Get-Process -Name $Name -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $proc) { throw "process $Name is not running" }
    $ProcessId = $proc.Id
}
if (-not $ProcessId) { throw "pass -Pid or -Name" }

Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;

public static class ModuleDump
{
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr OpenProcess(uint access, bool inherit, int pid);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool ReadProcessMemory(IntPtr h, IntPtr addr, byte[] buf, IntPtr size, out IntPtr got);

    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr h);

    const uint VM_READ = 0x0010;
    const uint QUERY = 0x0400;

    public static int Run(int pid, ulong baseAddr, ulong size, string outPath)
    {
        IntPtr h = OpenProcess(VM_READ | QUERY, false, pid);
        if (h == IntPtr.Zero)
        {
            Console.WriteLine("OpenProcess failed: " + Marshal.GetLastWin32Error());
            return 1;
        }

        FileStream fs = new FileStream(outPath, FileMode.Create, FileAccess.Write, FileShare.Read, 1 << 20);
        byte[] buf = new byte[1 << 20];
        byte[] page = new byte[0x1000];
        ulong wrote = 0;
        long badPages = 0;

        for (ulong off = 0; off < size; )
        {
            int want = (int)Math.Min((ulong)buf.Length, size - off);
            IntPtr got;
            if (!ReadProcessMemory(h, (IntPtr)(baseAddr + off), buf, (IntPtr)want, out got))
            {
                for (int at = 0; at < want; at += 0x1000)
                {
                    int span = Math.Min(0x1000, want - at);
                    if (!ReadProcessMemory(h, (IntPtr)(baseAddr + off + (ulong)at), page, (IntPtr)span, out got))
                    {
                        Array.Clear(page, 0, span);
                        badPages++;
                    }
                    Buffer.BlockCopy(page, 0, buf, at, span);
                }
            }

            fs.Write(buf, 0, want);
            wrote += (ulong)want;
            off += (ulong)want;
        }

        fs.Flush();
        fs.Close();
        CloseHandle(h);

        Console.WriteLine(string.Format("wrote 0x{0:X} bytes, {1} unreadable pages, to {2}",
            wrote, badPages, outPath));
        if (badPages > 0 && wrote <= (ulong)(badPages * 0x1000))
        {
            Console.WriteLine("[-] every page refused: the target is protected. Dump it before it"
                              + " joins a protected session, or read it through the driver.");
            return 3;
        }
        return 0;
    }
}
'@ -Language CSharp

$target = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path (Get-Location) $Out }
$rc = [ModuleDump]::Run($ProcessId, $Base, $Size, $target)
exit $rc
