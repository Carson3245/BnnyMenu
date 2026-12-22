# stage.ps1 - copy the build outputs into both UI folders, once, with hashes.
#
# The UI maps and injects whatever sits beside its own exe, so a stale copy in
# one folder is a live failure that looks like a driver bug: a 12:09 shield
# without the hijack IOCTL answered PING as v10 and the injector saw error 1.
# This makes the staged set provable instead of assumed.
#
#   .\stage.ps1
#   .\stage.ps1 -Check      # compare only, change nothing

param(
    [switch]$Check
)

$root = Split-Path -Parent $PSScriptRoot

$artifacts = @(
    @{ Name = "BnnyInject.exe"; Source = "$root\src\inject\build\Release\BnnyInject.exe" },
    @{ Name = "be_shield.sys"; Source = "$root\src\menu_core\be_shield\build\be_shield.sys" },
    @{ Name = "YimMenuV2.dll"; Source = "$root\src\YimMenuV2\build\Release\YimMenuV2.dll" }
)

$targets = @(
    "$root\src\ui\build\Release",
    "$root\src\ui\build\RelWithDebInfo"
)

$fail = 0

foreach ($artifact in $artifacts)
{
    if (-not (Test-Path $artifact.Source))
    {
        Write-Host ("MISSING source  {0}  {1}" -f $artifact.Name, $artifact.Source)
        $fail++
        continue
    }

    $expected = (Get-FileHash $artifact.Source -Algorithm SHA256).Hash
    $expectedInfo = Get-Item $artifact.Source

    Write-Host ("{0}  {1} b  {2}  {3}" -f $artifact.Name, $expectedInfo.Length,
                $expectedInfo.LastWriteTime.ToString("HH:mm:ss"), $expected.Substring(0, 16))

    foreach ($target in $targets)
    {
        $dest = Join-Path $target $artifact.Name
        $current = if (Test-Path $dest) { (Get-FileHash $dest -Algorithm SHA256).Hash } else { "" }

        if ($current -eq $expected)
        {
            Write-Host ("  = {0}" -f $target.Replace($root, ""))
            continue
        }

        if ($Check)
        {
            Write-Host ("  x STALE {0}" -f $target.Replace($root, ""))
            $fail++
            continue
        }

        Copy-Item $artifact.Source $dest -Force
        Write-Host ("  + {0}  (was {1})" -f $target.Replace($root, ""),
                    $(if ($current) { $current.Substring(0, 16) } else { "absent" }))
    }
}

if ($fail) { Write-Host ""; Write-Host "$fail artifact(s) not staged" }
