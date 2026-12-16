#Requires -Version 5.1
<#
.SYNOPSIS
Inventory an approved extracted USBDM runtime without loading or installing DLLs.
.DESCRIPTION
Reports PE architecture, SHA256, version and signature status. No binaries
are copied or executed. Dependency closure and licenses require separate review.
#>
param(
    [Parameter(Mandatory=$true)][string]$SourceDirectory
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Get-PeArchitecture([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    try {
        $reader = New-Object IO.BinaryReader($stream)
        if ($stream.Length -lt 64 -or $reader.ReadUInt16() -ne 0x5A4D) { return 'Invalid' }
        $stream.Position = 60
        $offset = $reader.ReadUInt32()
        if ($offset -lt 64 -or [long]$offset -gt ($stream.Length - 6)) { return 'Invalid' }
        $stream.Position = $offset
        if ($reader.ReadUInt32() -ne 0x4550) { return 'Invalid' }
        switch ($reader.ReadUInt16()) {
            0x014C { 'x86' }
            0x8664 { 'x64' }
            0xAA64 { 'ARM64' }
            default { 'Unknown' }
        }
    } finally { $stream.Dispose() }
}

$root = (Resolve-Path -LiteralPath $SourceDirectory).ProviderPath
if (!(Test-Path -LiteralPath $root -PathType Container)) { throw 'Select an extracted vendor directory.' }
foreach ($file in Get-ChildItem -LiteralPath $root -Recurse -File -Filter '*.dll' | Sort-Object FullName) {
    $signature = Get-AuthenticodeSignature -LiteralPath $file.FullName
    [pscustomobject]@{
        RelativePath = $file.FullName.Substring($root.TrimEnd('\').Length).TrimStart('\')
        Architecture = Get-PeArchitecture $file.FullName
        SHA256 = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
        FileVersion = $file.VersionInfo.FileVersion
        SignatureStatus = [string]$signature.Status
    }
}
