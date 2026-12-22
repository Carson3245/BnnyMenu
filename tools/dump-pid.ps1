# dump-pid.ps1 - user-mode image dump of a live process.
#
# Themida decrypts into the process it protects. This walks the target's
# committed regions with ReadProcessMemory, writes every readable byte into one
# blob, and records where each region landed in a sidecar map. A region whose
# first bytes are a PE header is tagged with its SizeOfImage, so an injected or
# unpacked module can be found without the loader's help.
#
#   .\dump-pid.ps1 -Name MenaceEngine -Out engine.mem -Map engine.map
#   .\dump-pid.ps1 -ProcessId 1856 -Out engine.mem -Map engine.map

param(
    [int]$ProcessId = 0,
    [string]$Name = "",
    [string]$Out = "mem.bin",
    [string]$Map = "mem.map"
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
using System.Text;

public static class MemDump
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

    static bool PeHeader(IntPtr h, long baseAddr, long size, out uint imageSize)
    {
        imageSize = 0;
        if (size < 0x200) return false;
        byte[] head = new byte[0x1000];
        int want = (int)Math.Min((long)head.Length, size);
        IntPtr got;
        if (!ReadProcessMemory(h, (IntPtr)baseAddr, head, (IntPtr)want, out got)) return false;
        if (head[0] != (byte)'M' || head[1] != (byte)'Z') return false;
        int pe = BitConverter.ToInt32(head, 0x3C);
        if (pe <= 0 || pe + 0x40 >= want) return false;
        if (head[pe] != (byte)'P' || head[pe + 1] != (byte)'E') return false;
        imageSize = BitConverter.ToUInt32(head, pe + 24 + 56);
        return true;
    }

    public static int Run(int pid, string outPath, string mapPath)
    {
        IntPtr h = OpenProcess(VM_READ | QUERY, false, pid);
        if (h == IntPtr.Zero)
        {
            Console.WriteLine("OpenProcess failed: " + Marshal.GetLastWin32Error());
            return 1;
        }

        FileStream fs = new FileStream(outPath, FileMode.Create, FileAccess.Write, FileShare.Read, 1 << 20);
        StreamWriter map = new StreamWriter(mapPath, false, Encoding.ASCII);
        map.WriteLine("# blob-offset size virtual-address protect type pe");

        byte[] buf = new byte[1 << 20];
        long blob = 0, read = 0, badPages = 0;
        int regions = 0, peCount = 0;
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
                uint imageSize;
                bool pe = PeHeader(h, baseAddr, size, out imageSize);
                if (pe) peCount++;

                long wrote = 0;
                for (long off = 0; off < size; )
                {
                    int want = (int)Math.Min((long)buf.Length, size - off);
                    IntPtr got;
                    if (ReadProcessMemory(h, (IntPtr)(baseAddr + off), buf, (IntPtr)want, out got))
                    {
                        fs.Write(buf, 0, want);
                        wrote += want;
                        read += want;
                    }
                    else
                    {
                        Array.Clear(buf, 0, want);
                        fs.Write(buf, 0, want);
                        wrote += want;
                        badPages++;
                    }
                    off += want;
                }

                map.WriteLine(string.Format("{0} {1} {2} 0x{3:X} 0x{4:X} {5}",
                    blob, wrote, baseAddr, m.Protect, m.Type, pe ? ("pe:0x" + imageSize.ToString("X")) : "-"));
                if (pe)
                    Console.WriteLine(string.Format("PE  base 0x{0:X} size 0x{1:X} image 0x{2:X} blob 0x{3:X}",
                        baseAddr, wrote, imageSize, blob));
                blob += wrote;
                regions++;
            }

            addr = (IntPtr)(baseAddr + size);
        }

        fs.Flush();
        fs.Close();
        map.Close();
        CloseHandle(h);

        Console.WriteLine(string.Format(
            "regions {0}  pe {1}  bytes 0x{2:X}  failed-reads {3}  blob {4}  map {5}",
            regions, peCount, blob, badPages, outPath, mapPath));
        return 0;
    }
}
'@ -Language CSharp

$rc = [MemDump]::Run($ProcessId, (Join-Path (Get-Location) $Out), (Join-Path (Get-Location) $Map))
exit $rc
