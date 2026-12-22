# join-cache.ps1 - name the RVAs in a foreign pattern cache.
#
# The cache is (uint64 hash, int32 rva) records and the hash is not reproducible
# without the module size the writing menu saw. The join avoids the hash
# entirely: scan the same signature set in a dump of the same module, then keep
# every (name, rva) whose rva is also present in the cache. Two independent
# producers, one number - that is the confirmation.
#
#   .\join-cache.ps1 -Scanned ..\captures\menace\gta5-patterns.csv `
#                    -Cache ..\captures\menace\Menace_Enhanced-pattern_cache.bin `
#                    -Out ..\captures\menace\offsets-confirmed.csv

param(
    [Parameter(Mandatory = $true)][string]$Scanned,
    [Parameter(Mandatory = $true)][string]$Cache,
    [string]$Out = "confirmed.csv"
)

$rows = Import-Csv (Resolve-Path $Scanned).Path
$blob = [System.IO.File]::ReadAllBytes((Resolve-Path $Cache).Path)

$cached = @{}
for ($o = 0; $o + 12 -le $blob.Length; $o += 12)
{
    $rva = [BitConverter]::ToInt32($blob, $o + 8)
    $cached[$rva] = [BitConverter]::ToUInt64($blob, $o)
}

$confirmed = @()
foreach ($row in $rows)
{
    if (-not $row.rva) { continue }
    $rva = [Convert]::ToInt32($row.rva.Substring(2), 16)
    if ($cached.ContainsKey($rva))
    {
        $confirmed += [pscustomobject]@{
            Name  = $row.name
            Rva   = "0x{0:X8}" -f $rva
            Hits  = [int]$row.hits
            Hash  = "{0:X16}" -f $cached[$rva]
        }
    }
}

$confirmed = $confirmed | Sort-Object { [Convert]::ToInt32($_.Rva.Substring(2), 16) }
$confirmed | Export-Csv -Path $Out -NoTypeInformation -Encoding ASCII

"cache records : $($cached.Count)"
"scanned       : $(@($rows | Where-Object { $_.rva }).Count)"
"confirmed     : $($confirmed.Count)"
""

$seen = @($confirmed | ForEach-Object { [Convert]::ToInt32($_.Rva.Substring(2), 16) })
$orphans = $cached.Keys | Where-Object { $seen -notcontains $_ } | Sort-Object
if ($orphans)
{
    ""
    "cache records with no matching scan row:"
    foreach ($o in $orphans) { "  0x{0:X8}  {1:X16}" -f $o, $cached[$o] }
}
