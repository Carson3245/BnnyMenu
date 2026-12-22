param(
    [string]$Version = (Get-Content (Join-Path $PSScriptRoot "VERSION") -Raw).Trim(),
    [string]$Repo = "Carson3245/BnnyMenu",
    [switch]$Build,
    [switch]$Publish,
    [string]$Notes = ""
)
$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$stage = Join-Path $root "dist\BnnyMenu-$Version"
$msbuild = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe"

function Run([string]$file, [string[]]$arguments) {
    & $file @arguments
    if ($LASTEXITCODE -ne 0) { throw "$file failed ($LASTEXITCODE)" }
}
if ($Version -notmatch '^\d+(\.\d+){1,3}$') { throw "Version must be numeric dotted: $Version" }

if ($Build) {
    Run cmake @("-S", "$root\src\inject", "-B", "$root\src\inject\build", "-G", "Visual Studio 17 2022", "-A", "x64")
    Run cmake @("--build", "$root\src\inject\build", "--config", "Release")
    Run cmake @("-S", "$root\src\updater", "-B", "$root\src\updater\build", "-G", "Visual Studio 17 2022", "-A", "x64")
    Run cmake @("--build", "$root\src\updater\build", "--config", "Release")
    Run $msbuild @("$root\src\ui\build\BnnyUI.vcxproj", "/p:Configuration=Release", "/p:Platform=x64", "/m", "/v:m", "/nologo")
}

$inputs = [ordered]@{
    "BnnyUI.exe"     = "$root\src\ui\build\Release\BnnyUI.exe"
    "BnnyInject.exe" = "$root\src\inject\build\Release\BnnyInject.exe"
    "BnnyUpdater.exe"= "$root\src\updater\build\Release\BnnyUpdater.exe"
    "be_shield.sys"  = "$root\src\ui\build\Release\be_shield.sys"
    "YimMenuV2.dll"  = "$root\src\ui\build\Release\YimMenuV2.dll"
}
New-Item -ItemType Directory -Force -Path $stage | Out-Null
$lines = @("version=$Version")
foreach ($name in $inputs.Keys) {
    $src = $inputs[$name]
    if (-not (Test-Path $src)) { throw "missing build output: $src" }
    $dst = Join-Path $stage $name
    Copy-Item $src $dst -Force
    $hash = (Get-FileHash $dst -Algorithm SHA256).Hash.ToLowerInvariant()
    $lines += "file=$name sha256=$hash"
    Write-Host ("  {0,-16} {1,9}  {2}" -f $name, (Get-Item $dst).Length, $hash.Substring(0, 12))
}
Set-Content (Join-Path $stage "version.txt") "$Version" -Encoding ASCII
Set-Content (Join-Path $stage "latest.ini") ($lines -join "`n") -Encoding ASCII
$zip = Join-Path $root "dist\BnnyMenu-$Version.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip
Write-Host "[+] staged $stage ($Version)"
if (-not $Publish) { Write-Host "[*] not published; pass -Publish to create/upload the GitHub release"; exit 0 }

$tag = "v$Version"
$title = "BnnyMenu $Version"
if (-not $Notes) { $Notes = "BnnyUI (4 actions, Matrix theme) + BnnyInject + BnnyUpdater + be_shield.sys + YimMenuV2.dll. Auto-update manifest: latest.ini." }
cmd /c "gh release view $tag --repo $Repo >nul 2>&1"
if ($LASTEXITCODE -ne 0) {
    Run gh @("release", "create", $tag, $zip, "--repo", $Repo, "--title", $title, "--notes", $Notes)
}
$assets = @($zip, (Join-Path $stage "latest.ini"))
foreach ($name in $inputs.Keys) { $assets += Join-Path $stage $name }
$assets += Join-Path $stage "version.txt"
$uploadArgs = @("release", "upload", $tag, "--repo", $Repo, "--clobber") + $assets
Run gh $uploadArgs
Write-Host "[+] published $tag to $Repo"
