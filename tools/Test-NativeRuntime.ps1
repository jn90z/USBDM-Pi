#Requires -Version 5.1
<#
.SYNOPSIS
Test the actual GUI native declarations with an approved local runtime.
.DESCRIPTION
No probe is opened. Only DLL version, Init, FindDevices, ReleaseDevices
and Exit are invoked. Never connect a target during this test.
#>
param([Parameter(Mandatory=$true)][string]$Library)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$path=(Resolve-Path -LiteralPath $Library).ProviderPath
$gui=Join-Path (Split-Path -Parent $PSScriptRoot) 'gui/USBDM-Pi.ps1'
# Extract only the C# declaration template, not GUI code or target operations.
$source=[IO.File]::ReadAllText($gui)
function Get-InteropTemplate([string]$ClassName) {
    # Anchor to the class, not the first C# here-string in the GUI.
    $class=$source.IndexOf('class '+$ClassName+' ',[StringComparison]::Ordinal)
    if($class -lt 0){$class=$source.IndexOf('class '+$ClassName+' {',[StringComparison]::Ordinal)}
    if($class -lt 0){throw "Native declaration class missing: $ClassName"}
    $begin=$source.LastIndexOf('using System;',$class,[StringComparison]::Ordinal)
    if($begin -lt 0){throw "Native declaration start missing: $ClassName"}
    $end=$source.IndexOf([Environment]::NewLine+'"@',$class)
    if($end -lt 0){$end=$source.IndexOf([char]10+'"@',$class)}
    if($end -le $begin){throw "Native declaration end missing: $ClassName"}
    return $source.Substring($begin,$end-$begin).TrimEnd()
}
$declarations=Get-InteropTemplate 'Hcs08Native'
$declarations=$declarations.Replace('$escaped',$path.Replace('"','""'))
$declarations=[regex]::Replace($declarations,'__ABI_(\d+)__',{param($match) if([IntPtr]::Size -eq 4){return '@'+$match.Groups[1].Value};return ''})
# Private runner process, explicit vendor directory, no global PATH changes.
$env:PATH=(Split-Path -Parent $path)+';'+$env:SystemRoot+'\System32;'+$env:SystemRoot
Add-Type -TypeDefinition $declarations
$version=[Hcs08Native]::USBDM_DLLVersion()
Write-Output ('DLL version: 0x{0:X8}; process bitness: {1}' -f $version,([IntPtr]::Size*8))
if(($version -shr 8) -ne 0x040C){throw 'Unexpected API version encoding'}
$initialized=$false
$enumerated=$false
try{
    $rc=[Hcs08Native]::USBDM_Init()
    if($rc -ne 0){throw "Init failed: $rc"}
    $initialized=$true
    [uint32]$count=0
    $enumerated=$true
    $rc=[Hcs08Native]::USBDM_FindDevices([ref]$count)
    Write-Output "FindDevices: rc=$rc count=$count"
    # A no-device result may be nonzero. Report actual status instead of
    # treating all nonzero results as an ABI error.
    if($count -ne 0){throw 'Unexpected probe in target-free test environment'}
}finally{
    try{
        if($enumerated){
            $rc=[Hcs08Native]::USBDM_ReleaseDevices()
            Write-Output "ReleaseDevices: $rc"
            if($rc -ne 0){throw "ReleaseDevices failed: $rc"}
        }
    }finally{
        if($initialized){
            $rc=[Hcs08Native]::USBDM_Exit()
            Write-Output "Exit: $rc"
            if($rc -ne 0){throw "Exit failed: $rc"}
        }
    }
}
# The diagnostic class uses the separately pinned libusb DLL in the same
# approved runtime directory. Verify init/list/descriptor/free/exit on this
# architecture without claiming an interface or issuing any USB command.
$usbPath=Join-Path (Split-Path -Parent $path) 'libusb-1.0.dll'
if(!(Test-Path -LiteralPath $usbPath -PathType Leaf)){throw 'Diagnostic libusb missing'}
$usbDeclarations=(Get-InteropTemplate 'ProbeDiagnosticUsb').Replace('$escaped',$usbPath.Replace('"','""'))
Add-Type -TypeDefinition $usbDeclarations
$usbCount=[ProbeDiagnosticUsb]::VerifyNativeAbi()
Write-Output "Diagnostic libusb ABI smoke test: enumerated $usbCount USB devices; none opened."
Write-Output 'Native target-free smoke test completed.'
