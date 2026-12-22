param(
    [string]$Configuration = "Release",
    [string]$WDKRoot = ""
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$build = Join-Path $root "build"

$cmakeArgs = @("-S", $root, "-B", $build, "-G", "Visual Studio 17 2022", "-A", "x64")
if ($WDKRoot -ne "" -and (Test-Path $WDKRoot)) {
    $cmakeArgs += "-DWDK_ROOT=$WDKRoot"
}

& cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& cmake --build $build --config $Configuration
exit $LASTEXITCODE
