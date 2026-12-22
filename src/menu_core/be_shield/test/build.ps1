#Requires -Version 5.1
param(
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$bin = Join-Path $root "bin"
New-Item -ItemType Directory -Path $bin -Force | Out-Null

$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path -LiteralPath $vswhere)) {
    throw "vswhere.exe not found; install Visual Studio Build Tools with C++"
}

$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) {
    throw "no Visual Studio installation with the C++ toolset"
}

$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path -LiteralPath $vcvars)) {
    throw "vcvars64.bat not found under $vs"
}

Push-Location $root
try {
    $common = "/nologo /O2 /W4 /sdl /MT"
    $lines = @(
        "call `"$vcvars`" >nul",
        "cl $common /LD /Fo:bin\payload.obj /Fe:bin\payload.dll payload.c /link /IMPLIB:bin\payload.lib /PDB:bin\payload.pdb",
        "if errorlevel 1 exit /b 1",
        "cl $common /DUNICODE /D_UNICODE /Fo:bin\host.obj /Fe:bin\host.exe host.c /link /PDB:bin\host.pdb"
    )
    $batch = Join-Path $env:TEMP "be_shield_build_test.bat"
    Set-Content -LiteralPath $batch -Value "@echo off`r`n$($lines -join "`r`n")" -Encoding Ascii
    cmd.exe /d /c "`"$batch`""
    if ($LASTEXITCODE -ne 0) {
        throw "test build failed with exit code $LASTEXITCODE"
    }
}
finally {
    Pop-Location
    Remove-Item -LiteralPath (Join-Path $env:TEMP "be_shield_build_test.bat") -ErrorAction SilentlyContinue
}

Get-ChildItem $bin -File | Select-Object Name, Length
