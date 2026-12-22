# extract-sigs.ps1 - pull IDA-style signature strings out of a blob.
#
# Themida strips names but it cannot strip the data a menu needs at runtime. A
# pattern table is plain hex text in .rdata, so a dump of the unpacked payload
# contains every signature the menu scans with. This finds all of them.
#
#   .\extract-sigs.ps1 -Blob ..\captures\menace\payload-1Apgjk9lVK.dump `
#                      -Out ..\captures\menace\payload-signatures.txt

param(
    [Parameter(Mandatory = $true)][string]$Blob,
    [string]$Out = "signatures.txt",
    [int]$MinBytes = 8
)

$bytes = [System.IO.File]::ReadAllBytes((Resolve-Path $Blob).Path)
$text = [System.Text.Encoding]::ASCII.GetString($bytes)

# A signature is two hex digits or a wildcard, separated by single spaces, with
# at least $MinBytes fields, terminated by a non-signature character.
$pattern = '(?<![0-9A-F?])(?:[0-9A-F]{2}|\?\?)' + '(?: (?:[0-9A-F]{2}|\?\?)){' + ($MinBytes - 1) + ',}'
$rx = [regex]::new($pattern)

$seen = New-Object 'System.Collections.Generic.HashSet[string]'
$rows = New-Object 'System.Collections.Generic.List[string]'

foreach ($m in $rx.Matches($text)) {
    $sig = $m.Value.Trim()
    # A run of hex bytes can continue past the end of one signature into a
    # neighbouring string; cap at 40 fields, which is longer than any pattern
    # in either tree.
    $parts = $sig -split ' '
    if ($parts.Count -gt 40) {
        $sig = ($parts[0..39] -join ' ')
    }
    if ($seen.Add($sig)) {
        $rows.Add($sig)
    }
}

$rows | Sort-Object -Unique | Set-Content -Path $Out -Encoding ASCII

"blob        : $Blob"
"strings     : $($rows.Count)"
"-> $Out"
$rows | Select-Object -First 12 | ForEach-Object { "  $_" }
