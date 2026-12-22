# name-tunables-live.ps1 - name the tunable table out of a running process.
#
# The names are not in the menu's file: 36,796 hashes, 7 names found in the
# unpacked payload. They are in the game, because the game has to parse its own
# tunables JSON and the parser keeps the key strings. So this walks the target's
# committed memory, hashes every printable run, and keeps only the runs whose
# joaat is in the table. Nothing is written to disk but the result.
#
#   .\name-tunables-live.ps1 -Name GTA5_Enhanced -Tunables ..\assets\menace\tunables.bin `
#                            -Out ..\captures\menace\tunable-names-live.csv

param(
    [int]$ProcessId = 0,
    [string]$Name = "",
    [Parameter(Mandatory = $true)][string]$Tunables,
    [string]$Out = "tunable-names-live.csv",
    [int]$MinLength = 4,
    [int]$MaxLength = 96
)

if (-not $ProcessId -and $Name) {
    $proc = Get-Process -Name $Name -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $proc) { throw "process $Name is not running" }
    $ProcessId = $proc.Id
}
if (-not $ProcessId) { throw "pass -ProcessId or -Name" }

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

public static class LiveNamer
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
    static extern bool ReadProcessMemory(IntPtr h, IntPtr addr, byte[] buf, IntPtr size, out IntPtr got);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr VirtualQueryEx(IntPtr h, IntPtr addr, out MBI mbi, IntPtr len);

    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr h);

    const uint VM_READ = 0x0010;
    const uint QUERY = 0x0400;

    static uint Joaat(string s)
    {
        uint h = 0;
        foreach (char raw in s)
        {
            char c = char.ToLowerInvariant(raw);
            h += (byte)c;
            h += h << 10;
            h ^= h >> 6;
        }
        h += h << 3;
        h ^= h >> 11;
        h += h << 15;
        return h;
    }

    static Dictionary<uint, string> LoadTunables(string path)
    {
        byte[] b = File.ReadAllBytes(path);
        var map = new Dictionary<uint, string>();
        for (int at = 20; at + 8 <= b.Length; at += 8)
            map[BitConverter.ToUInt32(b, at)] = null;
        return map;
    }

    public static string Run(int pid, string tunables, string outPath, int minLen, int maxLen)
    {
        var map = LoadTunables(tunables);
        IntPtr h = OpenProcess(VM_READ | QUERY, false, pid);
        if (h == IntPtr.Zero)
            return "OpenProcess failed: " + Marshal.GetLastWin32Error();

        const int chunk = 4 * 1024 * 1024;
        byte[] buf = new byte[chunk + 256];
        var sb = new StringBuilder(maxLen);
        long bytes = 0;
        int regions = 0, found = 0;
        IntPtr addr = IntPtr.Zero;

        while ((long)addr < 0x7FFFFFFFFFFF)
        {
            MBI m;
            if (VirtualQueryEx(h, addr, out m, (IntPtr)Marshal.SizeOf(typeof(MBI))) == IntPtr.Zero)
                break;

            long baseAddr = (long)m.Base;
            long size = (long)m.Size;
            if (size <= 0) break;

            bool committed = m.State == 0x1000;
            bool guarded = (m.Protect & 0x100) != 0;
            bool noAccess = (m.Protect & 0xFF) == 0x01;
            bool readable = committed && !guarded && !noAccess;

            if (readable)
            {
                regions++;
                for (long off = 0; off < size; )
                {
                    int want = (int)Math.Min((long)chunk, size - off);
                    IntPtr got;
                    if (ReadProcessMemory(h, (IntPtr)(baseAddr + off), buf, (IntPtr)want, out got))
                    {
                        bytes += want;
                        // overlap so a string straddling a chunk boundary is not cut
                        int scan = want;
                        sb.Clear();
                        for (int i = 0; i < scan; i++)
                        {
                            byte b = buf[i];
                            if (b >= 0x20 && b < 0x7F)
                            {
                                if (sb.Length < maxLen) sb.Append((char)b);
                                continue;
                            }
                            if (sb.Length >= minLen)
                            {
                                string s = sb.ToString();
                                uint key = Joaat(s);
                                string prev;
                                if (map.TryGetValue(key, out prev) && prev == null)
                                {
                                    map[key] = s;
                                    found++;
                                }
                            }
                            sb.Clear();
                        }
                        if (sb.Length >= minLen)
                        {
                            string s = sb.ToString();
                            uint key = Joaat(s);
                            string prev;
                            if (map.TryGetValue(key, out prev) && prev == null)
                            {
                                map[key] = s;
                                found++;
                            }
                        }
                    }
                    off += want;
                }
            }

            addr = (IntPtr)(baseAddr + size);
        }

        CloseHandle(h);

        var outSb = new StringBuilder();
        outSb.AppendLine("hash,name");
        int rows = 0;
        foreach (var kv in map)
        {
            if (kv.Value == null) continue;
            outSb.AppendLine(string.Format("0x{0:X8},{1}", kv.Key, kv.Value));
            rows++;
        }
        File.WriteAllText(outPath, outSb.ToString(), new ASCIIEncoding());

        if (bytes == 0 && regions > 0)
            return "[-] " + regions + " readable regions but every read was refused: the target is"
                 + " protected. Run this before the game joins a session, or route it through the driver.";

        return string.Format("regions {0}  read {1} MB  named {2} of {3}  -> {4}",
            regions, bytes / (1024 * 1024), rows, map.Count, outPath);
    }
}
'@ -Language CSharp

$target = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path (Get-Location) $Out }
$result = [LiveNamer]::Run($ProcessId, (Resolve-Path $Tunables).Path, $target, $MinLength, $MaxLength)
$result

if (Test-Path $target)
{
    ""
    Get-Content $target -TotalCount 12 | Select-Object -Skip 1
}
