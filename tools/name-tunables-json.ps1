# name-tunables-json.ps1 - name the table from the published tunables file.
#
# The names are not in the menu and not reachable in the game's memory while it
# is protected. They are published: the tunables file is what the cloud sends
# the game, and it is tracked in the clear. Every JSON key in it is a tunable
# name; joaat each one and intersect with tunables.bin.
#
#   .\name-tunables-json.ps1 -Tunables ..\assets\menace\tunables.bin `
#                            -Json ..\assets\menace\tunables-pcros-decrypted.json `
#                            -Out ..\assets\menace\tunables-named.csv

param(
    [Parameter(Mandatory = $true)][string]$Tunables,
    [Parameter(Mandatory = $true)][string]$Json,
    [string]$Out = "tunables-named.csv"
)

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

public static class JsonNamer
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

    // Keys, not values. A tunable name is a JSON property name and looks like
    // `SOMETHING_LIKE_THIS`; matching the `"KEY":` shape is enough and avoids
    // dragging a JSON parser into Add-Type.
    public static string Run(string tunables, string json, string outPath)
    {
        byte[] b = File.ReadAllBytes(tunables);
        var map = new Dictionary<uint, long>();
        for (int at = 20; at + 8 <= b.Length; at += 8)
            map[BitConverter.ToUInt32(b, at)] = BitConverter.ToUInt32(b, at + 4);

        var byHash = new Dictionary<uint, string>();
        var rx = new Regex("\\\"([A-Z][A-Z0-9_]{3,})\\\"\\s*:", RegexOptions.Compiled);
        foreach (Match m in rx.Matches(File.ReadAllText(json)))
            byHash[Joaat(m.Groups[1].Value)] = m.Groups[1].Value;

        var sb = new StringBuilder();
        sb.AppendLine("hash,name,index");
        int rows = 0;
        long maxIndex = 0;
        foreach (var kv in map)
        {
            string name;
            if (!byHash.TryGetValue(kv.Key, out name)) continue;
            sb.AppendLine(string.Format("0x{0:X8},{1},0x{2:X}", kv.Key, name, kv.Value));
            rows++;
            if (kv.Value > maxIndex) maxIndex = kv.Value;
        }
        File.WriteAllText(outPath, sb.ToString(), new UTF8Encoding(false));

        return string.Format("json keys {0}  tunables {1}  named {2}  max index 0x{3:X}  -> {4}",
            byHash.Count, map.Count, rows, maxIndex, outPath);
    }
}
'@ -Language CSharp

$target = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path (Get-Location) $Out }
$result = [JsonNamer]::Run((Resolve-Path $Tunables).Path, (Resolve-Path $Json).Path, $target)
$result

if (Test-Path $target)
{
    ""
    "sample:"
    Get-Content $target -TotalCount 21 | Select-Object -Skip 1
}
