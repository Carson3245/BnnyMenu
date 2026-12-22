# name-tunables.ps1 - turn tunables.bin's 36,796 hashes into names.
#
# tunables.bin is (u32 joaat, u32 rva). The hashes are joaat of the tunable's
# name string, and the names have to exist somewhere in the menu that wrote the
# cache - a menu cannot show a tunable it cannot name. So: pull every printable
# string out of the unpacked payload dump, joaat each one, intersect.
#
#   .\name-tunables.ps1 -Tunables ..\assets\menace\tunables.bin `
#                       -Blob ..\captures\menace\payload-1Apgjk9lVK.dump `
#                       -Out ..\captures\menace\tunable-names.csv

param(
    [Parameter(Mandatory = $true)][string]$Tunables,
    [Parameter(Mandatory = $true)][string]$Blob,
    [string]$Out = "tunable-names.csv",
    [int]$MinLength = 4
)

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

public static class TunableNamer
{
    public static uint Joaat(string s)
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

    // Printable ASCII run extractor. Cheap and exact for string literals; the
    // payload is 18 MB so a byte loop is the whole cost.
    public static IEnumerable<string> Strings(byte[] d, int minLen)
    {
        var sb = new StringBuilder(64);
        foreach (byte b in d)
        {
            if (b >= 0x20 && b < 0x7F)
            {
                sb.Append((char)b);
            }
            else
            {
                if (sb.Length >= minLen) yield return sb.ToString();
                sb.Clear();
            }
        }
        if (sb.Length >= minLen) yield return sb.ToString();
    }

    public static Dictionary<uint, string> LoadTunables(string path)
    {
        byte[] b = File.ReadAllBytes(path);
        var map = new Dictionary<uint, string>();
        for (int at = 20; at + 8 <= b.Length; at += 8)
            map[BitConverter.ToUInt32(b, at)] = null;
        return map;
    }

    public static int Run(string tunables, string blob, string outPath, int minLen)
    {
        var map = LoadTunables(tunables);
        byte[] d = File.ReadAllBytes(blob);

        int candidates = 0, named = 0;
        foreach (var s in Strings(d, minLen))
        {
            candidates++;
            uint h = Joaat(s);
            if (map.ContainsKey(h) && map[h] == null)
            {
                map[h] = s;
                named++;
            }
        }

        var sb = new StringBuilder();
        sb.AppendLine("hash,name");
        int rows = 0;
        foreach (var kv in map)
        {
            if (kv.Value == null) continue;
            sb.AppendLine(string.Format("0x{0:X8},{1}", kv.Key, kv.Value));
            rows++;
        }
        File.WriteAllText(outPath, sb.ToString(), new ASCIIEncoding());

        Console.WriteLine(string.Format(
            "tunables {0}  strings {1}  named {2}  unnamed {3}  -> {4}",
            map.Count, candidates, rows, map.Count - rows, outPath));
        return rows;
    }
}
'@ -Language CSharp

$target = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path (Get-Location) $Out }
[void][TunableNamer]::Run((Resolve-Path $Tunables).Path, (Resolve-Path $Blob).Path, $target, $MinLength)

if (Test-Path $target)
{
    ""
    "sample:"
    Get-Content $target -TotalCount 16 | Select-Object -Skip 1
}
