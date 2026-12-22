# prepare.ps1 - machine prep for the kdmapper provider on a customer box.
#
# The shield itself is mapped, not loaded. The map goes through iqvw64e.sys,
# which is a signed-but-vulnerable Intel driver. Windows 11 22H2 and later ship
# a vulnerable-driver blocklist that refuses it; the Program Compatibility
# Assistant popup names the provider by the random service name kdmapper gave
# it (for example TkUXaOYRdEH), not by the file name.
#
#   .\prepare.ps1            show state, change nothing
#   .\prepare.ps1 -Apply     write the two values, then reboot
#   .\prepare.ps1 -Revert    put both values back to 1, then reboot
#
# Requires an elevated shell. A reboot is mandatory: the blocklist and HVCI are
# read at boot.

param(
    [switch]$Apply,
    [switch]$Revert
)

$ErrorActionPreference = 'Stop'

$ci   = 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Config'
$hvci = 'HKLM:\SYSTEM\CurrentControlSet\Control\DeviceGuard\Scenarios\HypervisorEnforcedCodeIntegrity'

function Read-Dword([string]$Path, [string]$Name) {
    if (-not (Test-Path $Path)) { return $null }
    $item = Get-ItemProperty -Path $Path -Name $Name -ErrorAction SilentlyContinue
    if ($null -eq $item) { return $null }
    return [uint32]$item.$Name
}

function Show-State {
    $blocklist = Read-Dword $ci 'VulnerableDriverBlocklistEnable'
    $memory    = Read-Dword $hvci 'Enabled'

    $blocklistText = if ($null -eq $blocklist) { 'absent (default: on for 22H2+)' } else { "$blocklist" }
    $memoryText    = if ($null -eq $memory)    { 'absent (off or policy-managed)' }  else { "$memory" }

    "vulnerable driver blocklist : $blocklistText"
    "memory integrity (HVCI)     : $memoryText"

    if ($blocklist -eq 0 -and $memory -ne 1) {
        "state: ready for the map"
    } else {
        "state: the provider will be refused; run -Apply and reboot"
    }
}

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    throw 'run this from an elevated PowerShell'
}

if (-not $Apply -and -not $Revert) {
    Show-State
    ''
    'Nothing written. -Apply to disable the blocklist and HVCI, -Revert to restore.'
    exit 0
}

if (-not (Test-Path $ci))   { New-Item -Path $ci   -Force | Out-Null }
if (-not (Test-Path $hvci)) { New-Item -Path $hvci -Force | Out-Null }

if ($Apply) {
    Set-ItemProperty -Path $ci   -Name 'VulnerableDriverBlocklistEnable' -Type DWord -Value 0
    Set-ItemProperty -Path $hvci -Name 'Enabled'                         -Type DWord -Value 0
    'written: blocklist=0, HVCI=0'
} else {
    Set-ItemProperty -Path $ci   -Name 'VulnerableDriverBlocklistEnable' -Type DWord -Value 1
    Set-ItemProperty -Path $hvci -Name 'Enabled'                         -Type DWord -Value 1
    'written: blocklist=1, HVCI=1'
}

Show-State
''
'reboot now. The values are read at boot; the map fails until the machine restarts.'
