# decode-menace-data.ps1 - Menace's cached data files, read out.
#
# Both files carry the same 20-byte header:
#
#   00 00 00 00 | 10 5F A4 6A | payloadSize u32 | 00 00 00 00 | count u32
#
# and then fixed-size records. tunables.bin is (u32 joaat hash, u32 value) and
# is the whole tunable table as the game holds it; scr_pointers.bin is
# (u32 joaat name, u32 program pointer) for the script VM.
#
#   .\decode-menace-data.ps1 -In "$env:APPDATA\Menace_Enhanced" `
#                            -Out ..\captures\menace

param(
    [string]$In = "$env:APPDATA\Menace_Enhanced",
    [Parameter(Mandatory = $true)][string]$Out
)

function Read-Container([string]$path)
{
    $b = [System.IO.File]::ReadAllBytes($path)
    if ($b.Length -lt 20) { throw "$path is too small to carry a header" }

    $magic = [BitConverter]::ToUInt32($b, 4)
    $size  = [BitConverter]::ToUInt32($b, 8)
    $count = [BitConverter]::ToUInt32($b, 16)

    if ($b.Length - 20 -ne [int64]$count * 8)
    {
        throw ("{0}: header says {1} records ({2} bytes), file holds {3}" -f
               (Split-Path $path -Leaf), $count, ($count * 8), ($b.Length - 20))
    }

    [pscustomobject]@{ Magic = $magic; Payload = $size; Count = $count; Bytes = $b }
}

$outPath = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path (Get-Location) $Out }
New-Item -ItemType Directory -Force -Path $outPath | Out-Null

foreach ($name in @("tunables.bin", "scr_pointers.bin"))
{
    $path = Join-Path $In $name
    if (-not (Test-Path $path)) { Write-Host "MISSING $name"; continue }

    $file = Read-Container $path
    $csv = Join-Path $outPath ($name -replace '\.bin$', '.csv')

    $lines = New-Object System.Collections.Generic.List[string]
    $lines.Add("hash,value")
    for ($i = 0; $i -lt $file.Count; $i++)
    {
        $at = 20 + $i * 8
        $hash = [BitConverter]::ToUInt32($file.Bytes, $at)
        $value = [BitConverter]::ToUInt32($file.Bytes, $at + 4)
        $lines.Add(("0x{0:X8},0x{1:X8}" -f $hash, $value))
    }
    [System.IO.File]::WriteAllLines($csv, $lines, (New-Object System.Text.ASCIIEncoding))

    "{0,-18} magic 0x{1:X8}  payload {2,8}  records {3,8}  -> {4}" -f `
        $name, $file.Magic, $file.Payload, $file.Count, (Split-Path $csv -Leaf)
}
