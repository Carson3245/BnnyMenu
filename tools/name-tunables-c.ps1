# name-tunables-c.ps1 - name the table from a decompiled tuneables_processing.c
#
# YimMenu's decompiled script dump carries every tunable name the game registers
# as a joaat() argument. That is the full name list; tunables.bin supplies the
# index. Intersect on the hash and the table is named.
#
#   .\name-tunables-c.ps1 -Tunables ..\assets\menace\tunables.bin `
#                         -Source ..\assets\menace\tuneables_processing.c `
#                         -Out ..\assets\menace\tunables-named.csv

param(
    [Parameter(Mandatory = $true)][string]$Tunables,
    [Parameter(Mandatory = $true)][string]$Source,
    [string]$Out = "tunables-named.csv"
)

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

public static class ScriptNamer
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

    public static string Run(string tunables, string source, string outPath)
    {
        byte[] b = File.ReadAllBytes(tunables);
        var map = new Dictionary<uint, long>();
        for (int at = 20; at + 8 <= b.Length; at += 8)
            map[BitConverter.ToUInt32(b, at)] = BitConverter.ToUInt32(b, at + 4);

        var byHash = new Dictionary<uint, string>();
        var rx = new Regex("joaat\\(\"([A-Za-z0-9_]{3,})\"\\)", RegexOptions.Compiled);
        foreach (Match m in rx.Matches(File.ReadAllText(source)))
        {
            string name = m.Groups[1].Value;
            byHash[Joaat(name)] = name;
        }

        var sb = new StringBuilder();
        sb.AppendLine("hash,name,index");
        int rows = 0;
        foreach (var kv in map)
        {
            string name;
            if (!byHash.TryGetValue(kv.Key, out name)) continue;
            sb.AppendLine(string.Format("0x{0:X8},{1},0x{2:X}", kv.Key, name, kv.Value));
            rows++;
        }
        File.WriteAllText(outPath, sb.ToString(), new UTF8Encoding(false));

        return string.Format("names in source {0}  tunables {1}  named {2}  -> {3}",
            byHash.Count, map.Count, rows, outPath);
    }
}
'@ -Language CSharp

$target = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path (Get-Location) $Out }
[ScriptNamer]::Run((Resolve-Path $Tunables).Path, (Resolve-Path $Source).Path, $target)

if (Test-Path $target)
{
    ""
    $rows = Import-Csv $target
    "by prefix:"
    $rows | ForEach-Object { ($_.name -split '_')[0] } | Group-Object |
        Sort-Object Count -Descending | Select-Object -First 12 |
        ForEach-Object { "  {0,-14} {1}" -f $_.Name, $_.Count }
}
