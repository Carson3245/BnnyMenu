#Requires -RunAsAdministrator
param(
    [string]$SysPath = (Join-Path $PSScriptRoot "bin\be_shield.sys"),
    [string]$Subject = "CN=Bnny Shield Test",
    [switch]$EnableTestSigning
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $SysPath)) {
    throw "missing driver: $SysPath"
}

$signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Recurse -Filter "signtool.exe" -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match "\\x64\\signtool\.exe$" } |
    Select-Object -First 1 -ExpandProperty FullName

if (-not $signtool) {
    throw "signtool.exe not found under Windows Kits\10\bin"
}

$cert = New-SelfSignedCertificate `
    -Type CodeSigningCert `
    -Subject $Subject `
    -CertStoreLocation "Cert:\LocalMachine\My" `
    -KeyUsage DigitalSignature `
    -KeyExportPolicy Exportable `
    -NotAfter (Get-Date).AddYears(3)

$cer = Join-Path $PSScriptRoot "bin\be_shield_test.cer"
Export-Certificate -Cert $cert -FilePath $cer -Force | Out-Null
Import-Certificate -FilePath $cer -CertStoreLocation "Cert:\LocalMachine\Root" | Out-Null
Import-Certificate -FilePath $cer -CertStoreLocation "Cert:\LocalMachine\TrustedPublisher" | Out-Null

& $signtool sign /fd SHA256 /sm /s My /sha1 $cert.Thumbprint $SysPath
if ($LASTEXITCODE -ne 0) {
    throw "signtool failed"
}

& $signtool verify /pa /v $SysPath

if ($EnableTestSigning) {
    bcdedit /set testsigning on
    Write-Host "Test signing enabled. Reboot before loading the driver."
}
