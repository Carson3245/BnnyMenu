param(
    [string]$Version = (Get-Content (Join-Path $PSScriptRoot "VERSION") -Raw).Trim(),
    [string]$Repo = "Carson3245/BnnyMenu",
    [switch]$Build,
    [switch]$Publish,
    [switch]$Clean,
    [string]$Notes = ""
)
$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$stage = Join-Path $root "dist\BnnyMenu-$Version"
$kit = @("BnnyMenu.exe", "be_shield.sys", "BnnyMenu.dll")

function Run([string]$file, [string[]]$arguments) {
    & $file @arguments
    if ($LASTEXITCODE -ne 0) { throw "$file failed ($LASTEXITCODE)" }
}
if ($Version -notmatch '^\d+(\.\d+){1,3}$') { throw "Version must be numeric dotted: $Version" }

if ($Build) {
    Run cmake @("-S", "$root\src\menu_core\be_shield", "-B", "$root\src\menu_core\be_shield\build", "-G", "Visual Studio 17 2022", "-A", "x64")
    Run cmake @("--build", "$root\src\menu_core\be_shield\build", "--config", "Release")
    Run cmake @("-S", "$root\tools\kdmapper", "-B", "$root\tools\kdmapper\build", "-G", "Visual Studio 17 2022", "-A", "x64")
    Run cmake @("--build", "$root\tools\kdmapper\build", "--config", "Release")
    Run cmake @("-S", "$root\src\inject", "-B", "$root\src\inject\build", "-G", "Visual Studio 17 2022", "-A", "x64")
    Run cmake @("--build", "$root\src\inject\build", "--config", "Release")
    Run cmake @("-S", "$root\src\BnnyMenu", "-B", "$root\src\BnnyMenu\build", "-G", "Visual Studio 17 2022", "-A", "x64")
    Run cmake @("--build", "$root\src\BnnyMenu\build", "--config", "Release")
    Run cargo @("build", "--release", "--manifest-path", "$root\Cargo.toml")
}

$inputs = [ordered]@{
    "BnnyMenu.exe"  = "$root\target\release\BnnyMenu.exe"
    "be_shield.sys" = "$root\src\menu_core\be_shield\build\be_shield.sys"
    "BnnyMenu.dll" = "$root\src\BnnyMenu\build\Release\BnnyMenu.dll"
}
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
foreach ($name in $inputs.Keys) {
    $src = $inputs[$name]
    if (-not (Test-Path -LiteralPath $src)) { throw "missing build output: $src" }
    $dst = Join-Path $stage $name
    Copy-Item -LiteralPath $src -Destination $dst -Force
    Write-Host ("  {0,-14} {1,9}" -f $name, (Get-Item -LiteralPath $dst).Length)
}
Set-Content (Join-Path $stage "version.txt") "$Version" -Encoding ASCII
$zip = Join-Path $root "dist\BnnyMenu-$Version.zip"
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
# Compatibility entry: updaters through 2026.12.23.3 require YimMenuV2.dll in the
# zip. They extract it and restart into the new exe, which then repairs the
# renamed BnnyMenu.dll kit on its next boot. New updaters ignore this member.
$zipRoot = Join-Path $root "dist\.zip-$Version"
if (Test-Path -LiteralPath $zipRoot) { Remove-Item -LiteralPath $zipRoot -Recurse -Force }
New-Item -ItemType Directory -Force -Path (Join-Path $zipRoot "compat") | Out-Null
Copy-Item -Path (Join-Path $stage "*") -Destination $zipRoot -Force
Copy-Item -LiteralPath (Join-Path $stage "BnnyMenu.dll") -Destination (Join-Path $zipRoot "compat\YimMenuV2.dll") -Force
Compress-Archive -Path (Join-Path $zipRoot "*") -DestinationPath $zip
Remove-Item -LiteralPath $zipRoot -Recurse -Force
Write-Host "[+] staged $stage ($Version)"
foreach ($f in $kit + @("version.txt")) {
    if (-not (Test-Path -LiteralPath (Join-Path $stage $f))) { throw "stage incomplete: $f" }
}

Write-Host "[+] staged $stage ($Version)"
if (-not $Publish) { Write-Host "[*] not published; pass -Publish to create/upload the GitHub release"; exit 0 }

$tag = "v$Version"
$title = "BnnyMenu $Version"
if (-not $Notes) { $Notes = "BnnyMenu kit: one exe (terminal + mapper + boot updater), be_shield.sys, BnnyMenu.dll. Download BnnyMenu-$Version.zip, extract beside a previous copy; the app checks this release on boot and replaces itself." }
if ($Clean) {
    $existing = @(gh release list --repo $Repo --limit 100 --json tagName --jq '.[].tagName')
    foreach ($t in $existing) {
        if ($t) {
            gh release delete $t --repo $Repo --yes --cleanup-tag 2>$null | Out-Null
            Write-Host "[+] removed release $t"
        }
    }
}
cmd /c "gh release view $tag --repo $Repo >nul 2>&1"
if ($LASTEXITCODE -eq 0) { gh release delete $tag --repo $Repo --yes --cleanup-tag | Out-Null }
Run gh @("release", "create", $tag, $zip, "--repo", $Repo, "--title", $title, "--notes", $Notes, "--latest")
Run gh @("release", "upload", $tag, $zip, "--repo", $Repo, "--clobber")
Write-Host "[+] published $tag with single asset $(Split-Path -Leaf $zip)"
