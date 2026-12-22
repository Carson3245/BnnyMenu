# scan-patterns.ps1 - locate every YimMenu-style signature in a module dump.
#
# Reads the constexpr Pattern<"...">("Name") table out of a source file, builds
# the longest concrete run as an anchor for each, and does one pass over the
# image. Output is name -> first-match RVA. This is measurement: the RVA is
# where the bytes actually are, which is what a scan would store in a cache.
#
#   .\scan-patterns.ps1 -Pointers ..\src\YimMenuV2\src\game\pointers\Pointers.cpp `
#                       -Image ..\captures\menace\gta5-image-1158.dump `
#                       -Out ..\captures\menace\gta5-patterns.csv

param(
    [Parameter(Mandatory = $true)][string]$Pointers,
    [Parameter(Mandatory = $true)][string]$Image,
    [string]$Out = "patterns.csv"
)

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;
using System.Text.RegularExpressions;

public static class SigScan
{
    public sealed class Sig
    {
        public string Name;
        public string Text;
        public byte[] Bytes;
        public bool[] Mask;
        public int AnchorAt;
        public int AnchorLen;
        public uint Anchor;
        public int Rva = -1;
        public int Hits;
    }

    public static Sig[] Parse(string text)
    {
        var list = new List<Sig>();
        int idx = 0;
        while ((idx = text.IndexOf("Pattern<", idx, StringComparison.Ordinal)) >= 0)
        {
            int p = idx + 8;
            var sb = new System.Text.StringBuilder();
            while (p < text.Length)
            {
                if (text[p] == '"')
                {
                    int q = text.IndexOf('"', p + 1);
                    if (q < 0) break;
                    sb.Append(text, p + 1, q - p - 1);
                    p = q + 1;
                }
                else if (text[p] == '>' && p + 1 < text.Length && text[p + 1] == '(')
                {
                    break;
                }
                else p++;
            }

            int np = text.IndexOf('"', p);
            int nq = np < 0 ? -1 : text.IndexOf('"', np + 1);
            if (nq < 0) { idx = p; continue; }

            var sig = new Sig();
            sig.Text = sb.ToString();
            sig.Name = text.Substring(np + 1, nq - np - 1);
            idx = nq;

            var parts = sig.Text.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
            sig.Bytes = new byte[parts.Length];
            sig.Mask = new bool[parts.Length];
            for (int i = 0; i < parts.Length; i++)
            {
                if (parts[i].StartsWith("?"))
                {
                    sig.Mask[i] = false;
                    continue;
                }
                sig.Mask[i] = true;
                sig.Bytes[i] = Convert.ToByte(parts[i], 16);
            }

            int bestAt = -1, bestLen = 0;
            for (int i = 0; i < parts.Length; )
            {
                if (!sig.Mask[i]) { i++; continue; }
                int j = i;
                while (j < parts.Length && sig.Mask[j]) j++;
                int len = j - i;
                if (len > bestLen)
                {
                    bestLen = len;
                    bestAt = i;
                }
                i = j;
            }
            if (bestLen < 2)
                throw new Exception("pattern has no two-byte concrete run: " + sig.Name);

            sig.AnchorAt = bestAt;
            sig.AnchorLen = Math.Min(bestLen, 4);
            uint a = 0;
            for (int i = 0; i < sig.AnchorLen; i++)
                a |= (uint)sig.Bytes[bestAt + i] << (8 * i);
            sig.Anchor = a;
            list.Add(sig);
        }
        return list.ToArray();
    }

    static ulong Key(uint value, int len)
    {
        return ((ulong)len << 32) | value;
    }

    public static Sig[] Run(Sig[] sigs, string imagePath)
    {
        byte[] d = File.ReadAllBytes(imagePath);

        var byAnchor = new Dictionary<ulong, List<Sig>>();
        foreach (var s in sigs)
        {
            ulong key = Key(s.Anchor, s.AnchorLen);
            List<Sig> bucket;
            if (!byAnchor.TryGetValue(key, out bucket))
            {
                bucket = new List<Sig>();
                byAnchor[key] = bucket;
            }
            bucket.Add(s);
        }

        for (int pos = 0; pos + 2 <= d.Length; pos++)
        {
            for (int len = 2; len <= 4; len++)
            {
                if (pos + len > d.Length) break;
                uint v = (uint)(d[pos] | (d[pos + 1] << 8) |
                                (len > 2 ? d[pos + 2] << 16 : 0) |
                                (len > 3 ? d[pos + 3] << 24 : 0));
                List<Sig> bucket;
                if (!byAnchor.TryGetValue(Key(v, len), out bucket))
                    continue;

                foreach (var s in bucket)
                {
                    int start = pos - s.AnchorAt;
                    if (start < 0 || start + s.Bytes.Length > d.Length)
                        continue;

                    bool ok = true;
                    for (int i = 0; i < s.Bytes.Length; i++)
                    {
                        if (s.Mask[i] && d[start + i] != s.Bytes[i])
                        {
                            ok = false;
                            break;
                        }
                    }
                    if (!ok) continue;

                    s.Hits++;
                    if (s.Rva < 0) s.Rva = start;
                }
            }
        }

        var rows = new List<Sig>(sigs);
        rows.Sort(delegate(Sig a, Sig b)
        {
            if (a.Rva < 0 && b.Rva >= 0) return 1;
            if (a.Rva >= 0 && b.Rva < 0) return -1;
            return a.Rva.CompareTo(b.Rva);
        });
        return rows.ToArray();
    }
}
'@ -Language CSharp

$text = [System.IO.File]::ReadAllText((Resolve-Path $Pointers).Path)
$sigs = [SigScan]::Parse($text)
$rows = [SigScan]::Run($sigs, (Resolve-Path $Image).Path)

$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine("name,rva,hits,signature")
foreach ($r in $rows) {
    $rva = if ($r.Rva -ge 0) { "0x{0:X8}" -f $r.Rva } else { "" }
    [void]$sb.AppendLine(('"{0}",{1},{2},"{3}"' -f $r.Name, $rva, $r.Hits, $r.Text))
}
$target = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path (Get-Location) $Out }
[System.IO.File]::WriteAllText($target, $sb.ToString(), (New-Object System.Text.UTF8Encoding($false)))

$found = @($rows | Where-Object { $_.Rva -ge 0 })
"patterns : $($rows.Count)"
"found    : $($found.Count)"
"missing  : $($rows.Count - $found.Count)"
""
"rva        hits  name"
foreach ($r in $found) { "0x{0:X8} {1,5}  {2}" -f $r.Rva, $r.Hits, $r.Name }
$bad = @($rows | Where-Object { $_.Rva -lt 0 })
if ($bad) { ""; "not found:"; foreach ($r in $bad) { "  $($r.Name)  [$($r.Text)]" } }
