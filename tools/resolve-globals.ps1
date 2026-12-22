# resolve-globals.ps1 - every RIP-relative global in a scanned table, resolved.
#
# A signature match is a code address. The global a feature actually writes is
# one disp32 away: `mov rcx, [rip + disp]` at the match. This walks the scanned
# table, finds the first RIP-relative operand in each signature, computes the
# target, and reads the qword that sits there out of the image dump.
#
#   .\resolve-globals.ps1 -Scanned ..\captures\menace\gta5-patterns.csv `
#                         -Image ..\captures\menace\gta5-image-1158.dump `
#                         -Out ..\captures\menace\globals.csv

param(
    [Parameter(Mandatory = $true)][string]$Scanned,
    [Parameter(Mandatory = $true)][string]$Image,
    [string]$Out = "globals.csv"
)

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

public static class Globals
{
    // Opcodes that take a mod=00 rm=101 disp32 operand, i.e. RIP-relative.
    static readonly string[] Ops =
    {
        "48 8B 0D", "48 8B 05", "48 8B 15", "48 8B 1D", "48 8B 25", "48 8B 2D", "48 8B 35", "48 8B 3D",
        "4C 8B 05", "4C 8B 0D", "4C 8B 15", "4C 8B 1D", "4C 8B 35", "4C 8B 3D",
        "4C 8D 05", "4C 8D 0D", "4C 8D 15", "4C 8D 1D", "4C 8D 25", "4C 8D 2D", "4C 8D 35", "4C 8D 3D",
        "48 8D 05", "48 8D 0D", "48 8D 15", "48 8D 1D", "48 8D 25", "48 8D 2D", "48 8D 35", "48 8D 3D",
        "0F B6 05", "0F B7 05", "0F 10 05", "0F 11 05", "0F 28 05", "0F 57 05", "F3 0F 10 05",
        "8B 05", "8B 0D", "8D 05", "8D 0D", "89 05", "89 0D", "89 15", "89 1D", "A1"
    };

    sealed class Pat
    {
        public string Name;
        public int Rva;
        public byte[] Bytes;
        public bool[] Mask;
        public int OpAt = -1;
        public int OpLen;
    }

    static byte[] ParseBytes(string text, out bool[] mask)
    {
        var parts = text.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
        var b = new byte[parts.Length];
        mask = new bool[parts.Length];
        for (int i = 0; i < parts.Length; i++)
        {
            if (parts[i].StartsWith("?")) continue;
            mask[i] = true;
            b[i] = Convert.ToByte(parts[i], 16);
        }
        return b;
    }

    static bool MatchesAt(byte[] hay, bool[] mask, int at, byte[] op)
    {
        if (at + op.Length > hay.Length) return false;
        for (int i = 0; i < op.Length; i++)
            if (!mask[at + i] || hay[at + i] != op[i]) return false;
        return true;
    }

    static int FindOp(Pat p)
    {
        for (int at = 0; at + 2 <= p.Bytes.Length; at++)
        {
            foreach (var text in Ops)
            {
                bool[] opMask;
                var op = ParseBytes(text, out opMask);
                if (!MatchesAt(p.Bytes, p.Mask, at, op)) continue;

                // The disp may or may not be inside the signature. If it is,
                // those four fields must be wildcards; if the pattern ends on
                // the opcode the disp is simply read from the image.
                int left = p.Bytes.Length - (at + op.Length);
                if (left >= 4)
                {
                    bool wild = true;
                    for (int i = 0; i < 4; i++)
                        if (p.Mask[at + op.Length + i]) { wild = false; break; }
                    if (!wild) continue;
                }
                else if (left != 0)
                {
                    continue;
                }

                p.OpLen = op.Length;
                return at;
            }
        }
        return -1;
    }

    public static string Run(string scanned, string image, string outPath)
    {
        byte[] d = File.ReadAllBytes(image);
        var rows = new List<string>();
        rows.Add("name,match_rva,global_rva,value,kind,signature");

        var seen = new Dictionary<long, string>();

        foreach (var line in File.ReadAllLines(scanned))
        {
            if (line.StartsWith("name,")) continue;
            var cols = SplitCsv(line);
            if (cols.Length < 4) continue;
            if (cols[1].Length == 0) continue;

            var p = new Pat();
            p.Name = cols[0].Trim('"');
            p.Rva = Convert.ToInt32(cols[1].Trim('"').Substring(2), 16);
            string sig = cols[3].Trim('"');
            p.Bytes = ParseBytes(sig, out p.Mask);

            int opAt = FindOp(p);
            if (opAt < 0) continue;

            int dispAt = p.Rva + opAt + p.OpLen;
            if (dispAt + 4 > d.Length) continue;

            int disp = BitConverter.ToInt32(d, dispAt);
            long target = (long)p.Rva + opAt + p.OpLen + 4 + disp;

            if (target < 0 || target + 8 > d.Length)
                continue;

            ulong value = BitConverter.ToUInt64(d, (int)target);

            string kind;
            if (value == 0) kind = "zero";
            else if (value >= 0x7FF000000000UL && value < 0x800000000000UL) kind = "module";
            else if (value >= 0x100000000UL && value < 0x800000000000UL) kind = "heap";
            else kind = "data";

            string key = target.ToString();
            if (seen.ContainsKey(target)) continue;
            seen[target] = p.Name;

            rows.Add(string.Format("\"{0}\",0x{1:X8},0x{2:X8},0x{3:X16},{4},\"{5}\"",
                p.Name, p.Rva, target, value, kind, sig));
        }

        File.WriteAllLines(outPath, rows, new ASCIIEncoding());

        var sb = new StringBuilder();
        sb.AppendLine("global      value               kind    name");
        foreach (var row in rows)
        {
            if (row.StartsWith("name,")) continue;
            var c = SplitCsv(row);
            sb.AppendLine(string.Format("{0}  {1}  {2,-6}  {3}",
                c[2].Trim('"'), c[3].Trim('"'), c[4].Trim('"'), c[0].Trim('"')));
        }
        return sb.ToString();
    }

    static string[] SplitCsv(string line)
    {
        var list = new List<string>();
        var sb = new StringBuilder();
        bool quoted = false;
        foreach (char c in line)
        {
            if (c == '"') { quoted = !quoted; sb.Append(c); continue; }
            if (c == ',' && !quoted) { list.Add(sb.ToString()); sb.Clear(); continue; }
            sb.Append(c);
        }
        list.Add(sb.ToString());
        return list.ToArray();
    }
}
'@ -Language CSharp

$target = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path (Get-Location) $Out }
$table = [Globals]::Run((Resolve-Path $Scanned).Path, (Resolve-Path $Image).Path, $target)
$table
"-> $target"
