#Requires -Version 5.1
<#
.SYNOPSIS
Acquire the exact qualified USBDM runtime from the official vendor installer.
.DESCRIPTION
Downloads (or accepts a local copy of) the pinned MSI, verifies the installer
and each DLL, and stages only the five approved files per architecture.
No driver installation, elevation, or target communication is requested.
Administrative extraction may be restricted by local Windows policy.
#>
param([string]$Installer)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'vendor-runtime-manifest.json') -Raw | ConvertFrom-Json
$temporary = Join-Path ([IO.Path]::GetTempPath()) ('USBDM-runtime-' + [guid]::NewGuid().ToString('N'))
[void](New-Item -ItemType Directory -Path $temporary)
try {
    if (!$Installer) {
        $Installer = Join-Path $temporary 'vendor.msi'
        Write-Host 'Downloading pinned official USBDM installer...'
        # Use the same HTTPS redirect-aware downloader proven in vendor CI.
        # Never accept a mirror error page in place of the MSI.
        $curl = Get-Command curl.exe -ErrorAction Stop
        & $curl.Source --fail --location --retry 2 --max-time 300 --proto '=https' --output $Installer $manifest.source
        if ($LASTEXITCODE -ne 0) { throw "Vendor download failed: $LASTEXITCODE" }
    }
    $Installer = (Resolve-Path -LiteralPath $Installer).ProviderPath
    if ((Get-FileHash -LiteralPath $Installer -Algorithm SHA256).Hash -ne $manifest.installerSha256) {
        throw 'Installer SHA-256 mismatch. No extraction attempted.'
    }
    $extracted = Join-Path $temporary 'extracted'
    $arguments = @('/a', ('"'+$Installer+'"'), '/qn', ('TARGETDIR="'+$extracted+'"'), '/norestart')
    $process = Start-Process msiexec.exe -ArgumentList $arguments -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "MSI extraction failed: $($process.ExitCode). Consult IT if extraction is restricted." }
    # Identify the canonical vendor locations by both path and primary DLL hash.
    $primary = @(Get-ChildItem -LiteralPath $extracted -Recurse -File -Filter 'usbdm.4.dll')
    $stage = Join-Path $temporary 'verified'
    foreach ($arch in @('x64','x86')) {
        $expected = $manifest.files.$arch
        $candidate = @($primary | Where-Object {
            ($arch -eq 'x64' -or $_.Directory.Name -eq 'i386-win-gnu') -and
            (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash -eq $expected.'usbdm.4.dll'
        })
        if ($candidate.Count -ne 1) { throw "Expected $arch library not uniquely identified." }
        $dest = Join-Path $stage $arch
        [void](New-Item -ItemType Directory -Path $dest -Force)
        foreach ($entry in $expected.PSObject.Properties) {
            $source = Join-Path $candidate[0].DirectoryName $entry.Name
            if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne $entry.Value) {
                throw "Hash mismatch: $arch/$($entry.Name)"
            }
            Copy-Item -LiteralPath $source -Destination $dest
        }
    }
    # Refuse to overwrite an existing runtime. All candidates must pass before
    # publishing either architecture; staging and final move remain local.
    $lib = Join-Path $root 'lib'
    if (Test-Path -LiteralPath $lib) { throw 'Existing lib directory found; move it aside before acquiring a fresh runtime.' }
    Move-Item -LiteralPath $stage -Destination $lib
    Write-Host "Verified vendor runtime acquired locally: $lib"
} finally {
    Remove-Item -LiteralPath $temporary -Recurse -Force -ErrorAction SilentlyContinue
}
