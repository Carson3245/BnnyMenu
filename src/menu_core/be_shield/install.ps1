#Requires -RunAsAdministrator
param(
    [string]$DriverPath = (Join-Path $PSScriptRoot "bin\be_shield.sys"),
    [string]$ClientPath = (Join-Path $PSScriptRoot "bin\shield_client.exe"),
    [string]$ServiceName = "BnnyShield"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $DriverPath)) {
    throw "missing driver: $DriverPath"
}

$target = Join-Path $env:SystemRoot "System32\drivers\be_shield.sys"
Copy-Item -LiteralPath $DriverPath -Destination $target -Force

$existing = Get-Service -Name $ServiceName -ErrorAction SilentlyContinue
if ($existing) {
    if ($existing.Status -ne "Stopped") {
        Stop-Service -Name $ServiceName -Force
    }
    sc.exe delete $ServiceName | Out-Null
    Start-Sleep -Milliseconds 400
}

$create = sc.exe create $ServiceName type= kernel start= demand binPath= $target DisplayName= "Bnny Shield"
if ($LASTEXITCODE -ne 0) {
    throw "sc create failed: $create"
}

$start = sc.exe start $ServiceName
if ($LASTEXITCODE -ne 0) {
    throw "sc start failed: $start`nEnable test signing and sign the image, or use a manual mapper."
}

if (Test-Path -LiteralPath $ClientPath) {
    & $ClientPath ping
    if ($LASTEXITCODE -ne 0) {
        throw "driver started but the device ping failed"
    }
}
