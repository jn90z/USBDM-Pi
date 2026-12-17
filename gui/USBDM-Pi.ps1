#Requires -Version 5.1
<#
.SYNOPSIS
USBDM-Pi Windows programmer and HCS08 firmware preservation utility.
.DESCRIPTION
Single-file Windows PowerShell 5.1 application. Hardware access is experimental.
Use -SelfTest for hardware-free image and security classification tests.
Original targets must never be erased or unlocked.
#>
param([switch]$SelfTest)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'

# ---------------------------------------------------------------------------
# 1. Application configuration and target constants
# ---------------------------------------------------------------------------
$script:AppVersion = '0.3.0-dev'
$script:FlashStart = 0xE000
$script:FlashSize = 8192
$script:FlashEnd = $script:FlashStart + $script:FlashSize - 1
$script:ReadChunkSize = 128
$script:NvoptOffset = 0xFFBF - $script:FlashStart

# ---------------------------------------------------------------------------
# 2. Firmware image normalization and integrity
# ---------------------------------------------------------------------------
# Normalize full flash images; reject malformed, overlapping or incomplete data.
function Read-Image([string]$Path) {
    if ([IO.Path]::GetExtension($Path) -eq '.bin') {
        $b=[IO.File]::ReadAllBytes($Path)
    } else {
        $m=@{}
        foreach($line in [IO.File]::ReadAllLines($Path)) {
            $line=$line.Trim()
            if (!$line) {continue}
            if ($line -notmatch '^S[0-9][0-9A-Fa-f]+$' -or ($line.Length % 2)) {throw 'Invalid S-record'}
            $v=@(for($i=2;$i -lt $line.Length;$i+=2){[Convert]::ToByte($line.Substring($i,2),16)})
            if ($v.Count -lt 2 -or $v[0] -ne ($v.Count-1) -or ((($v | Measure-Object -Sum).Sum -band 255) -ne 255)) {throw 'S-record checksum or length error'}
            if ($line[1] -in '0','5','6','7','8','9'){continue}
            $n=switch($line[1]){'1'{2}'2'{3}'3'{4}default{throw 'Unsupported record'}}
            if ($v.Count -lt ($n+2)){throw 'Truncated record'}
            $a=[long]0
            for($j=1;$j -le $n;$j++){$a=$a*256+$v[$j]}
            for($j=$n+1;$j -lt $v.Count-1;$j++){
                if($a -lt $script:FlashStart -or $a -gt $script:FlashEnd){throw 'Outside QG8 flash'}
                if($m.ContainsKey([int]$a)){throw 'Overlapping records'}
                $m[[int]$a]=$v[$j];$a++
            }
        }
        if($m.Count -ne $script:FlashSize){throw 'Complete 8192-byte flash image required'}
        $b=New-Object byte[] $script:FlashSize
        for($i=0;$i -lt $script:FlashSize;$i++){$b[$i]=$m[$script:FlashStart+$i]}
    }
    if($b.Length -ne $script:FlashSize){throw 'Expected exactly 8192 bytes'}
    if(@($b | Where-Object {$_ -ne 255}).Count -eq 0 -or @($b | Where-Object {$_ -ne 0}).Count -eq 0){throw 'Uniform image; possible failed read'}
    return ,$b
}
function Write-S19([byte[]]$Bytes,[string]$Path){
    if($null -eq $Bytes -or $Bytes.Length -ne $script:FlashSize){throw 'Expected a complete flash image.'}
    $lines=New-Object 'System.Collections.Generic.List[string]'
    $lines.Add('S0030000FC')
    for($i=0;$i -lt $script:FlashSize;$i+=16){
        $a=$script:FlashStart+$i
        $v=@(19,($a -shr 8),($a -band 255))+@($Bytes[$i..($i+15)])
        $c=255-((($v | Measure-Object -Sum).Sum) -band 255)
        $lines.Add('S1'+(($v+@($c) | ForEach-Object {$_.ToString('X2')}) -join ''))
    }
    $lines.Add('S9030000FC')
    [IO.File]::WriteAllLines($Path,$lines.ToArray(),[Text.Encoding]::ASCII)
}
function Get-FirmwareHash([byte[]]$Bytes){
    $h=[Security.Cryptography.SHA256]::Create()
    try{return ([BitConverter]::ToString($h.ComputeHash($Bytes))).Replace('-','')}finally{$h.Dispose()}
}
# ---------------------------------------------------------------------------
# 3. Pure security classification
# ---------------------------------------------------------------------------
# Pure security classifier: a transport failure is never evidence of security.
# QG4 and QG8 share the 12-bit family identifier; confirm package marking separately.
function Get-Qg8SecurityState([System.Collections.IDictionary]$First,[System.Collections.IDictionary]$Second){
    if(!$First.TransportOk -or !$Second.TransportOk){return 'UNKNOWN'}
    $id1=(($First.SDIDH -band 15) -shl 8) -bor $First.SDIDL
    $id2=(($Second.SDIDH -band 15) -shl 8) -bor $Second.SDIDL
    if($id1 -ne 9 -or $id2 -ne 9 -or $First.FOPT -ne $Second.FOPT -or
       $First.FPROT -ne $Second.FPROT -or ($First.FOPT -band 0x3C)){return 'UNKNOWN'}
    if(($First.FOPT -band 3) -eq 2){return 'UNSECURED'}
    return 'SECURED'
}
# Read PE machine type without executing or loading the DLL.
# Reject truncated, malformed and unsupported images before native interop.
function Get-PeMachine([string]$Path){
    $stream=[IO.File]::OpenRead($Path)
    try{
        $reader=New-Object IO.BinaryReader($stream)
        if($stream.Length -lt 64 -or $reader.ReadUInt16() -ne 0x5A4D){throw 'Invalid PE DOS header'}
        $stream.Position=60
        $offset=$reader.ReadUInt32()
        if($offset -lt 64 -or [long]$offset -gt ($stream.Length-6)){throw 'Invalid PE header offset'}
        $stream.Position=$offset
        if($reader.ReadUInt32() -ne 0x4550){throw 'Invalid PE signature'}
        return $reader.ReadUInt16()
    }finally{$stream.Dispose()}
}
function Get-ProcessMachine {
    if([Environment]::Is64BitProcess){
        if($env:PROCESSOR_ARCHITECTURE -eq 'AMD64'){return 0x8664}
        throw 'Unsupported 64-bit process architecture; use x64 or x86 Windows PowerShell.'
    }
    if($env:PROCESSOR_ARCHITECTURE -eq 'x86'){return 0x014C}
    throw 'Unsupported process architecture.'
}
function Find-NativeLibrary {
    # Discovery only: never load a library during startup. Avoid PATH/current
    # directory lookups. Operator must approve a candidate before native use.
    $machine=Get-ProcessMachine
    $arch=if($machine -eq 0x8664){'x64'}else{'x86'}
    $roots=@((Join-Path (Split-Path -Parent $PSScriptRoot) "lib/$arch"))
    foreach($base in @($env:ProgramFiles,[Environment]::GetEnvironmentVariable('ProgramFiles(x86)'))){
        if(!$base){continue}
        $roots+=@(Get-ChildItem -LiteralPath $base -Directory -Filter '*USBDM*' -ErrorAction SilentlyContinue | ForEach-Object FullName)
    }
    foreach($root in $roots){
        if(!(Test-Path -LiteralPath $root -PathType Container)){continue}
        foreach($candidate in @(Get-ChildItem -LiteralPath $root -Recurse -File -Filter '*usbdm*.dll' -ErrorAction SilentlyContinue | Sort-Object FullName)){
            if($candidate.Name -notmatch '^usbdm(?:\.[0-9]+)?\.dll$'){continue}
            try{if((Get-PeMachine $candidate.FullName) -eq $machine){return $candidate.FullName}}catch{continue}
        }
    }
    return ''
}

# ---------------------------------------------------------------------------
# 4. Hardware-free regression tests
# ---------------------------------------------------------------------------
function Initialize-ProbeDiagnostic([switch]$CompileOnly) {
    if ('ProbeDiagnosticUsb' -as [type]) { return }
    if($CompileOnly){$path='libusb-compile-only.dll'}else{
    $arch=if((Get-ProcessMachine) -eq 0x8664){'x64'}else{'x86'}
    $root=Split-Path -Parent $PSScriptRoot
    $manifest=Get-Content -LiteralPath (Join-Path $root 'tools/vendor-runtime-manifest.json') -Raw | ConvertFrom-Json
    $path=Join-Path $root "lib/$arch/libusb-1.0.dll"
    if(!(Test-Path -LiteralPath $path -PathType Leaf)){throw 'Run tools/Get-VendorRuntime.ps1 first to acquire the approved local runtime.'}
    $path=[IO.Path]::GetFullPath($path)
    if((Get-PeMachine $path) -ne (Get-ProcessMachine)){throw 'libusb architecture mismatch.'}
    if((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $manifest.files.$arch.'libusb-1.0.dll'){throw 'libusb hash does not match the pinned manifest.'}
    }
    $escaped=$path.Replace('"','""')
    $source=@"
using System;
using System.Runtime.InteropServices;
public sealed class ProbeDiagnosticUsb : IDisposable {
    const string Library = @"$escaped";
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern int libusb_init(out IntPtr ctx);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern void libusb_exit(IntPtr ctx);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern IntPtr libusb_get_device_list(IntPtr ctx, out IntPtr list);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern void libusb_free_device_list(IntPtr list, int unref);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern int libusb_get_device_descriptor(IntPtr device, [Out] byte[] desc);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern int libusb_open(IntPtr device, out IntPtr handle);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern void libusb_close(IntPtr handle);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern int libusb_claim_interface(IntPtr handle, int iface);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern int libusb_release_interface(IntPtr handle, int iface);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall)] static extern int libusb_bulk_transfer(IntPtr handle, byte endpoint, [In,Out] byte[] data, int length, out int actual, uint timeout);
    IntPtr ctx, handle;
    bool initialized, claimed;
    static void Check(int rc, string operation) {
        if (rc != 0) throw new InvalidOperationException(operation + " failed (libusb " + rc + ").");
    }
    // Test the actual native calling conventions without opening any USB device.
    public static long VerifyNativeAbi() {
        IntPtr context=IntPtr.Zero, list=IntPtr.Zero;
        Check(libusb_init(out context), "Diagnostic libusb init");
        try {
            long count=libusb_get_device_list(context,out list).ToInt64();
            if(count<0) throw new InvalidOperationException("USB enumeration failed: "+count);
            for(long i=0;i<count;i++) {
                IntPtr dev=Marshal.ReadIntPtr(list,checked((int)(i*IntPtr.Size)));
                byte[] descriptor=new byte[18];
                int rc=libusb_get_device_descriptor(dev,descriptor);
                if(rc==0 && (descriptor[0]!=18 || descriptor[1]!=1))
                    throw new InvalidOperationException("Invalid device descriptor layout.");
            }
            return count;
        } finally {
            if(list!=IntPtr.Zero)libusb_free_device_list(list,1);
            libusb_exit(context);
        }
    }
    public ProbeDiagnosticUsb() {
        IntPtr list = IntPtr.Zero;
        try {
            Check(libusb_init(out ctx), "Initialize"); initialized=true;
            long count=libusb_get_device_list(ctx,out list).ToInt64();
            if(count<0) throw new InvalidOperationException("USB enumeration failed: "+count);
            IntPtr match=IntPtr.Zero; int matches=0;
            for(long i=0;i<count;i++) {
                IntPtr dev=Marshal.ReadIntPtr(list,checked((int)(i*IntPtr.Size)));
                byte[] desc=new byte[18];
                if(libusb_get_device_descriptor(dev,desc)!=0) continue;
                if(desc[8]==0xd0 && desc[9]==0x16 && desc[10]==0x67 && desc[11]==0x05) {match=dev;matches++;}
            }
            if(matches!=1) throw new InvalidOperationException("Connect exactly one matching Pico probe.");
            Check(libusb_open(match,out handle),"Open probe");
            Check(libusb_claim_interface(handle,0),"Claim interface");claimed=true;
        } catch {
            if(list!=IntPtr.Zero){libusb_free_device_list(list,1);list=IntPtr.Zero;}
            Dispose();throw;
        } finally {if(list!=IntPtr.Zero)libusb_free_device_list(list,1);}
    }
    public static void ValidateRequest(byte[] request,int expected) {
        // This adapter cannot send ordinary BDM commands, even outside the GUI.
        if(request==null || request.Length<2 || request[0]!=request.Length ||
           !((request.Length==2 && request[1]==0xe0 && expected==6) ||
             (request.Length==2 && request[1]==0xe2 && expected==1) ||
             (request.Length==4 && request[1]==0xe1 && request[2]<=5 && request[3]==0xa5 && expected==1)))
            throw new ArgumentException("Invalid diagnostic request.");
    }
    public byte[] Exchange(byte[] request,int expected) {
        ValidateRequest(request,expected);
        if(!claimed)throw new InvalidOperationException("Probe not open.");
        int n;
        Check(libusb_bulk_transfer(handle,0x01,request,request.Length,out n,500),"Bulk OUT");
        if(n!=request.Length)throw new InvalidOperationException("Short USB request.");
        byte[] response=new byte[64];
        Check(libusb_bulk_transfer(handle,0x82,response,response.Length,out n,500),"Bulk IN");
        if(n<1 || n>response.Length)throw new InvalidOperationException("Invalid USB reply length.");
        if(response[0]!=0)throw new InvalidOperationException("Probe rejected command (status "+response[0]+").");
        if(n!=expected)throw new InvalidOperationException("Unexpected diagnostic reply length.");
        Array.Resize(ref response,n);return response;
    }
    public void Dispose() {
        if(claimed){libusb_release_interface(handle,0);claimed=false;}
        if(handle!=IntPtr.Zero){libusb_close(handle);handle=IntPtr.Zero;}
        if(initialized){libusb_exit(ctx);initialized=false;}
    }
}
"@
    Add-Type -TypeDefinition $source
}

if($SelfTest){
    Initialize-ProbeDiagnostic -CompileOnly
    if(!('ProbeDiagnosticUsb' -as [type])){throw 'Probe diagnostic interop compilation failed'}
    [ProbeDiagnosticUsb]::ValidateRequest([byte[]]@(2,0xE0),6)
    [ProbeDiagnosticUsb]::ValidateRequest([byte[]]@(4,0xE1,5,0xA5),1)
    [ProbeDiagnosticUsb]::ValidateRequest([byte[]]@(2,0xE2),1)
    foreach($bad in @(
        @{Request=[byte[]]@(2,15);Expected=1},
        @{Request=[byte[]]@(4,0xE1,6,0xA5);Expected=1},
        @{Request=[byte[]]@(4,0xE1,1,0);Expected=1},
        @{Request=[byte[]]@(2,0xE0);Expected=1}
    )){
        $rejected=$false
        try{[ProbeDiagnosticUsb]::ValidateRequest($bad.Request,$bad.Expected)}catch{$rejected=$true}
        if(!$rejected){throw 'Invalid diagnostic request accepted'}
    }
    $p=Join-Path ([IO.Path]::GetTempPath()) (([guid]::NewGuid().ToString())+'.s19')
    try{
        $b=New-Object byte[] $script:FlashSize
        for($i=0;$i -lt $script:FlashSize;$i++){$b[$i]=[byte]($i%251)}
        Write-S19 $b $p
        if((Get-FirmwareHash (Read-Image $p)) -ne (Get-FirmwareHash $b)){throw 'Round-trip failed'}
        # Exercise every FOPT value, plus transport and identity failures.
        $sample=@{TransportOk=$true;SDIDH=0;SDIDL=9;FOPT=2;FPROT=255}
        for($i=0;$i -lt 256;$i++){
            $sample.FOPT=$i
            $expected=if($i -band 0x3C){'UNKNOWN'}elseif(($i -band 3) -eq 2){'UNSECURED'}else{'SECURED'}
            if((Get-Qg8SecurityState $sample $sample) -ne $expected){throw "FOPT classifier failure: $i"}
        }
        $sample.FOPT=2
        $other=$sample.Clone();$other.TransportOk=$false
        if((Get-Qg8SecurityState $sample $other) -ne 'UNKNOWN'){throw 'Transport failure classification'}
        $other=$sample.Clone();$other.SDIDL=0
        if((Get-Qg8SecurityState $sample $other) -ne 'UNKNOWN'){throw 'Identity failure classification'}
        # Synthetic PE headers exercise architecture detection without loading code.
        $pe=Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()+'.dll')
        try{
            $header=New-Object byte[] 70
            $header[0]=0x4D;$header[1]=0x5A;$header[60]=64
            $header[64]=0x50;$header[65]=0x45
            $header[68]=0x64;$header[69]=0x86
            [IO.File]::WriteAllBytes($pe,$header)
            if((Get-PeMachine $pe) -ne 0x8664){throw 'x64 PE machine test failed'}
            $header[68]=0x4C;$header[69]=0x01
            [IO.File]::WriteAllBytes($pe,$header)
            if((Get-PeMachine $pe) -ne 0x014C){throw 'x86 PE machine test failed'}
            $header[60]=255
            [IO.File]::WriteAllBytes($pe,$header)
            $rejected=$false
            try{[void](Get-PeMachine $pe)}catch{$rejected=$true}
            if(!$rejected){throw 'Malformed PE offset was accepted'}
        }finally{Remove-Item -LiteralPath $pe -Force -ErrorAction SilentlyContinue}
        'Self-test passed'
    }finally{Remove-Item -LiteralPath $p -Force -ErrorAction SilentlyContinue}
    return
}
# ---------------------------------------------------------------------------
# 5. Windows Forms setup and vendor utility operations
# ---------------------------------------------------------------------------
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[Windows.Forms.Application]::EnableVisualStyles()
$work=Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'HCS08-Gui'
[void][IO.Directory]::CreateDirectory($work)
$f=New-Object Windows.Forms.Form
$f.Text="USBDM-Pi Programmer $script:AppVersion"
$f.ClientSize=New-Object Drawing.Size(850,660)
$f.StartPosition='CenterScreen'
$f.FormBorderStyle='FixedDialog'
$f.MaximizeBox=$false
function Label([string]$t,[int]$x,[int]$y){
    $c=New-Object Windows.Forms.Label
    $c.Text=$t;$c.SetBounds($x,$y,810,24);$f.Controls.Add($c)
}
function Field([int]$x,[int]$y,[int]$w,[string]$v=''){
    $c=New-Object Windows.Forms.TextBox
    $c.SetBounds($x,$y,$w,25);$c.Text=$v;$f.Controls.Add($c);return $c
}
function Button([string]$t,[int]$x,[int]$y,[int]$w,[scriptblock]$action){
    $c=New-Object Windows.Forms.Button
    $c.Text=$t;$c.SetBounds($x,$y,$w,32);$c.Tag=$action
    $c.Add_Click({param($sender,$e) try{& $sender.Tag}catch{[void][Windows.Forms.MessageBox]::Show($_.Exception.Message,'Operation failed')}})
    $f.Controls.Add($c)
}
function Find-Tool([string[]]$names){
    foreach($n in $names){
        $cmd=Get-Command $n -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if($cmd){return $cmd.Source}
    }
    foreach($root in @($env:ProgramFiles,[Environment]::GetEnvironmentVariable('ProgramFiles(x86)'))){
        if(!$root){continue}
        foreach($d in @(Get-ChildItem -LiteralPath $root -Directory -Filter '*USBDM*' -ErrorAction SilentlyContinue)){
            foreach($n in $names){
                $p=Get-ChildItem -LiteralPath $d.FullName -Recurse -File -Filter $n -ErrorAction SilentlyContinue | Select-Object -First 1
                if($p){return $p.FullName}
            }
        }
    }
    return ''
}
Label 'MC9S08QG8 | E000-FFFF | External target power only' 16 10
Label 'USBDM Memory Dump executable' 16 40
$dump=Field 16 62 690 (Find-Tool @('UsbdmMemoryDump.exe'))
Label 'USBDM Flash Programmer executable' 16 92
$prog=Field 16 114 690 (Find-Tool @('HCS08_FlashProgrammer.exe','UsbdmFlashProgrammer.exe','FlashProgrammer.exe'))
Label 'Local flash image (BIN or Motorola S-record)' 16 144
$image=Field 16 166 690
function Browse([Windows.Forms.TextBox]$field,[string]$filter){
    $d=New-Object Windows.Forms.OpenFileDialog
    $d.Filter=$filter
    try{if($d.ShowDialog() -eq 'OK'){$field.Text=$d.FileName}}finally{$d.Dispose()}
}
Button 'Browse' 720 58 110 {Browse $dump 'Executable|*.exe'}
Button 'Browse' 720 110 110 {Browse $prog 'Executable|*.exe'}
Button 'Browse' 720 162 110 {Browse $image 'Flash images|*.bin;*.s19;*.srec;*.mot'}
$ack=New-Object Windows.Forms.CheckBox
$ack.Text='Verified wiring, measured target VDD, probe power OFF, only one probe connected.'
$ack.SetBounds(16,200,820,24);$f.Controls.Add($ack)
$replacement=New-Object Windows.Forms.CheckBox
$replacement.Text='Replacement target ONLY; original physically disconnected.'
$replacement.SetBounds(16,226,820,24);$f.Controls.Add($replacement)
$log=New-Object Windows.Forms.TextBox
$log.Multiline=$true;$log.ReadOnly=$true;$log.ScrollBars='Vertical'
$log.SetBounds(16,440,814,204);$f.Controls.Add($log)
function Log([string]$t){$log.AppendText(("{0:HH:mm:ss} {1}" -f (Get-Date),$t)+[Environment]::NewLine)}
function Check-Tool([string]$p){
    if(!(Test-Path -LiteralPath $p -PathType Leaf) -or [IO.Path]::GetExtension($p) -ne '.exe'){throw 'Select installed executable'}
    if(!$ack.Checked){throw 'Confirm wiring and power first'}
}
function Run-Flash([ValidateSet('program','verify')][string]$mode){
    Check-Tool $prog.Text
    if(!$replacement.Checked){throw 'Replacement target only'}
    $b=Read-Image $image.Text
    if(($b[$script:NvoptOffset] -band 3) -ne 2){throw 'Image security byte not unsecured; review separately'}
    if($mode -eq 'program'){
        if([Windows.Forms.MessageBox]::Show('This erases the replacement target. Is the original disconnected?','Destructive operation','YesNo','Warning') -ne 'Yes'){return}
    }
    $p=Join-Path $work (([guid]::NewGuid().ToString())+'.s19')
    $erase='None'
    if($mode -eq 'program'){$erase='Mass'}
    try{
        Write-S19 $b $p
        $argsLine="-target=HCS08 -device=MC9S08QG8 -erase=$erase -security=image -$mode "+'"'+$p+'"'
        Log "$mode started; SHA256 $(Get-FirmwareHash $b)"
        $f.Enabled=$false
        $proc=Start-Process -FilePath $prog.Text -ArgumentList $argsLine -PassThru -Wait
        if($proc.ExitCode -ne 0){throw "USBDM exit code $($proc.ExitCode)"}
        Log "USBDM reported success ($mode); independent hardware validation required."
    }finally{
        $f.Enabled=$true;$replacement.Checked=$false
        Remove-Item -LiteralPath $p -Force -ErrorAction SilentlyContinue
    }
}
Button 'Open read utility' 16 260 190 {
    Check-Tool $dump.Text
    if([Windows.Forms.MessageBox]::Show('Select HCS08, external power, E000-FFFF. Never erase or unsecure. Save two independent dumps.','Read workflow','YesNo','Information') -ne 'Yes'){return}
    $f.Enabled=$false
    try{Start-Process -FilePath $dump.Text -Wait;Log 'Read utility closed; select exported image for validation.'}finally{$f.Enabled=$true}
}
Button 'Validate / hash' 215 260 190 {
    $b=Read-Image $image.Text
    Log "$script:FlashSize bytes; SHA256 $(Get-FirmwareHash $b)"
    Log ('NVOPT: 0x{0:X2}; reset vector: 0x{1:X2}{2:X2}' -f $b[$script:NvoptOffset],$b[($script:FlashSize-2)],$b[($script:FlashSize-1)])
}
Button 'Compare two reads' 414 260 190 {
    $b=Read-Image $image.Text
    $d=New-Object Windows.Forms.OpenFileDialog
    $d.Filter='Flash images|*.bin;*.s19;*.srec;*.mot'
    try{
        if($d.ShowDialog() -ne 'OK'){return}
        if([IO.Path]::GetFullPath($d.FileName) -eq [IO.Path]::GetFullPath($image.Text)){throw 'Select a separate read file'}
        if((Get-FirmwareHash $b) -ne (Get-FirmwareHash (Read-Image $d.FileName))){throw 'Images differ'}
        Log 'Images match byte-for-byte.'
    }finally{$d.Dispose()}
}
Button 'Program replacement' 613 260 217 {Run-Flash 'program'}
Button 'Verify replacement' 16 300 190 {Run-Flash 'verify'}
Button 'Save local log' 215 300 190 {
    $p=Join-Path $work ('operation-'+[guid]::NewGuid().ToString()+'.log')
    [IO.File]::WriteAllText($p,$log.Text);Log 'Log saved locally.'
}
Button 'Open local folder' 414 300 190 {Start-Process explorer.exe -ArgumentList ('"'+$work+'"')}

# ---------------------------------------------------------------------------
# 6. Experimental native USBDM adapter and security preflight
# ---------------------------------------------------------------------------
# Native diagnostics use candidate USBDM API bindings; ABI qualification pending. No target-memory
# write, erase, unsecure or clock-trim API is exposed by this adapter.
function Initialize-Native {
    $p=[IO.Path]::GetFullPath($dll.Text)
    if (!(Test-Path -LiteralPath $p -PathType Leaf) -or [IO.Path]::GetExtension($p) -ne '.dll'){throw 'Select the installed USBDM native DLL.'}
    if ('Hcs08Native' -as [type]) {
        if ($script:loadedDll -ne $p){throw 'Restart the GUI to change native DLL.'}
        return
    }
    # Absolute DLL path; matching PowerShell and DLL architecture required.
    if((Get-PeMachine $p) -ne (Get-ProcessMachine)){throw 'DLL architecture does not match this PowerShell process.'}
    $digest=(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash
    if([Windows.Forms.MessageBox]::Show(("Load only an approved vendor library. SHA256: "+$digest+"`n"+$p),'Confirm native library','YesNo','Warning') -ne 'Yes'){throw 'Native library loading cancelled.'}
    $escaped=$p.Replace('"','""')
    # x86 GNU builds export Name@StackBytes; x64 exports undecorated names.
    $source=@"
using System;
using System.Runtime.InteropServices;
public static class Hcs08Native {
    const string Library = @"$escaped";
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_DLLVersion__ABI_0__")] public static extern uint USBDM_DLLVersion();
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_Init__ABI_0__")] public static extern int USBDM_Init();
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_Exit__ABI_0__")] public static extern int USBDM_Exit();
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_FindDevices__ABI_4__")] public static extern int USBDM_FindDevices(out uint count);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_ReleaseDevices__ABI_0__")] public static extern int USBDM_ReleaseDevices();
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_Open__ABI_4__")] public static extern int USBDM_Open(byte index);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_Close__ABI_0__")] public static extern int USBDM_Close();
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_SetTargetVdd__ABI_4__")] public static extern int USBDM_SetTargetVdd(int mode);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_SetTargetType__ABI_4__")] public static extern int USBDM_SetTargetType(int target);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_Connect__ABI_0__")] public static extern int USBDM_Connect();
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_ReadMemory__ABI_16__")] public static extern int USBDM_ReadMemory(uint space, uint count, uint address, [Out] byte[] data);
    [DllImport(Library, CallingConvention=CallingConvention.StdCall, ExactSpelling=true, EntryPoint="USBDM_GetErrorString__ABI_4__")] public static extern IntPtr USBDM_GetErrorString(int code);
}
"@
    $source=[regex]::Replace($source,'__ABI_(\d+)__',{param($match) if([IntPtr]::Size -eq 4){return '@'+$match.Groups[1].Value};return ''})
    Add-Type -TypeDefinition $source
    $script:loadedDll=$p
}
function Check-Native([int]$Code,[string]$Operation){
    if($Code -ne 0){
        $detail=[Runtime.InteropServices.Marshal]::PtrToStringAnsi([Hcs08Native]::USBDM_GetErrorString($Code))
        throw "$Operation failed ($Code): $detail. No erase or unlock attempted."
    }
}
# Read each diagnostic register explicitly; never invoke a flash algorithm
# or request automatic recovery on a failed security check.
function Read-NativeSecuritySample {
    $sample=@{TransportOk=$false;SDIDH=0;SDIDL=0;FOPT=0;FPROT=0}
    foreach($reg in @(@{Name='SDIDH';Address=0x1806},@{Name='SDIDL';Address=0x1807},
                     @{Name='FOPT';Address=0x1821},@{Name='FPROT';Address=0x1824})){
        $data=New-Object byte[] 1
        Check-Native ([Hcs08Native]::USBDM_ReadMemory(1,1,$reg.Address,$data)) ("Read "+$reg.Name)
        $sample[$reg.Name]=$data[0]
    }
    $sample.TransportOk=$true
    return $sample
}
function Invoke-SecurityPreflight {
    $securityLabel.Text='Security: UNKNOWN'
    $a=Read-NativeSecuritySample
    $b=Read-NativeSecuritySample
    $state=Get-Qg8SecurityState $a $b
    $id=(($a.SDIDH -band 15) -shl 8) -bor $a.SDIDL
    $protection=if($state -eq 'UNKNOWN'){'UNKNOWN'}elseif($a.FPROT -band 1){'No block protection'}else{'Block protection enabled'}
    $securityLabel.Text="Security: $state | Flash: $protection"
    Log ('Security {0}; ID 0x{1:X3}; FOPT 0x{2:X2}/0x{3:X2}; FPROT 0x{4:X2}/0x{5:X2}' -f $state,$id,$a.FOPT,$b.FOPT,$a.FPROT,$b.FPROT)
    return $state
}
function Invoke-Native([switch]$Read,[switch]$Security){
    # Clear stale security results even when DLL loading or attach fails.
    if($Read -or $Security){$securityLabel.Text='Security: UNKNOWN'}
    Initialize-Native
    $ver=[Hcs08Native]::USBDM_DLLVersion()
    if (($ver -shr 8) -ne 0x040C){throw ('Unsupported USBDM API version 0x{0:X}; expected 4.12.x' -f $ver)}
    if(($Read -or $Security) -and !$ack.Checked){throw 'Confirm external target power and wiring first.'}
    $f.Enabled=$false
    $initialized=$false;$opened=$false;$enumerated=$false
    try{
        Check-Native ([Hcs08Native]::USBDM_Init()) 'Initialize'
        $initialized=$true
        [uint32]$count=0
        # FindDevices owns a native device list even if no device is found.
        $enumerated=$true
        Check-Native ([Hcs08Native]::USBDM_FindDevices([ref]$count)) 'Enumerate probes'
        Log "Native USB probe count: $count (DLL version 0x$($ver.ToString('X')))"
        if(!$Read -and !$Security){return}
        $securityLabel.Text='Security: UNKNOWN'
        if($count -ne 1){throw 'Connect exactly one USBDM probe.'}
        Check-Native ([Hcs08Native]::USBDM_Open(0)) 'Open probe'
        $opened=$true
        Check-Native ([Hcs08Native]::USBDM_SetTargetVdd(0)) 'Disable probe power'
        Check-Native ([Hcs08Native]::USBDM_SetTargetType(1)) 'Select HCS08'
        # No automatic reset, power cycle or recovery. Stop on failed attach.
        Check-Native ([Hcs08Native]::USBDM_Connect()) 'Attach'
        $state=Invoke-SecurityPreflight
        if($Security){return}
        if($state -ne 'UNSECURED'){throw "Security $state; flash read refused."}
        $b=New-Object byte[] $script:FlashSize
        for($offset=0;$offset -lt $script:FlashSize;$offset+=$script:ReadChunkSize){
            $chunk=New-Object byte[] $script:ReadChunkSize
            Check-Native ([Hcs08Native]::USBDM_ReadMemory(1,$script:ReadChunkSize,($script:FlashStart+$offset),$chunk)) ('Read 0x{0:X4}' -f ($script:FlashStart+$offset))
            [Array]::Copy($chunk,0,$b,$offset,$script:ReadChunkSize)
        }
        if(@($b | Where-Object {$_ -ne 255}).Count -eq 0 -or @($b | Where-Object {$_ -ne 0}).Count -eq 0){throw 'Uniform read rejected.'}
        if(($b[$script:NvoptOffset] -band 3) -ne 2){throw 'Security byte not unsecured; refusing to accept dump.'}
        if((Invoke-SecurityPreflight) -ne 'UNSECURED'){throw 'Post-read security check failed; no image saved.'}
        $p=Join-Path $work ('read-'+[guid]::NewGuid().ToString()+'.bin')
        [IO.File]::WriteAllBytes($p,$b)
        $image.Text=$p
        Log "Native read candidate saved locally; SHA256 $(Get-FirmwareHash $b). Repeat independently."
    }finally{
        if($opened){$rc=[Hcs08Native]::USBDM_Close();if($rc -ne 0){Log "Close returned $rc"}}
        if($enumerated){$rc=[Hcs08Native]::USBDM_ReleaseDevices();if($rc -ne 0){Log "ReleaseDevices returned $rc"}}
        if($initialized){$rc=[Hcs08Native]::USBDM_Exit();if($rc -ne 0){Log "Exit returned $rc"}}
        $f.Enabled=$true
    }
}
# ---------------------------------------------------------------------------
# 7. Native controls and application entry point
# ---------------------------------------------------------------------------
Label 'Native USBDM 4.12 DLL (experimental; match process architecture)' 16 340
$dll=Field 16 362 690 (Find-NativeLibrary)
Button 'Browse' 720 358 110 {Browse $dll 'USBDM DLL|*.dll'}
Button 'Detect USB probe' 16 394 190 {Invoke-Native}
Button 'USB driver status' 613 394 217 {
    # PnP inventory only: does not open the probe or communicate with a target.
    $devices=@(Get-PnpDevice -PresentOnly | Where-Object InstanceId -like '*VID_16D0&PID_0567*')
    if(!$devices.Count){Log 'No matching USB device found.'}
    foreach($device in $devices){
        Log ("USB: {0}; status {1}; class {2}" -f $device.FriendlyName,$device.Status,$device.Class)
        $service=Get-PnpDeviceProperty -InstanceId $device.InstanceId -KeyName 'DEVPKEY_Device_Service' -ErrorAction SilentlyContinue
        if($service){Log ("Driver service: "+$service.Data)}
    }
}
Button 'Native read (test)' 215 394 190 {
    if([Windows.Forms.MessageBox]::Show('Experimental: use a sacrificial target first. Debug attach can halt execution. No erase or automatic reset. Continue?','Native read','YesNo','Warning') -eq 'Yes'){Invoke-Native -Read}
}
Button 'Detect MCU security' 414 394 190 {
    if([Windows.Forms.MessageBox]::Show('Experimental native attach. Use an expendable target first. Continue?','Security detection','YesNo','Warning') -eq 'Yes'){Invoke-Native -Security}
}
$securityLabel=New-Object Windows.Forms.Label
$securityLabel.Text='Security: UNKNOWN'
$securityLabel.SetBounds(16,430,814,24)
$f.Controls.Add($securityLabel)
$log.SetBounds(16,460,814,184)


# ---------------------------------------------------------------------------
# 8. Target-disconnected electrical probe diagnostic (private bulk protocol)
# ---------------------------------------------------------------------------
# Use the pinned libusb runtime directly, not the vendor target API.
# The modal dialog owns the USB interface; no target utilities can run here.
function Invoke-ProbeOutputTest {
    # Never reuse the target-wiring or replacement-target acknowledgements.
    if([Windows.Forms.MessageBox]::Show('Disconnect ALL target wires (including BKGD, ground and power). Connect only the Pico USB cable. GP15 can drive 3.3 V. Is the target physically disconnected?','Probe Output Test','YesNo','Warning','Button2') -ne 'Yes'){return}
    $ack.Checked=$false;$replacement.Checked=$false;$securityLabel.Text='Security: UNKNOWN'
    Initialize-ProbeDiagnostic
    $usb=New-Object ProbeDiagnosticUsb
    $verified=$false
    $dialog=$null;$timer=$null
    try {
        $reply=$usb.Exchange([byte[]]@(2,0xE0),6)
        if($reply[1] -ne 0x50 -or $reply[2] -ne 0x44 -or $reply[3] -ne 1){throw 'Unsupported probe firmware. Flash the matching experimental UF2.'}
        $verified=$true
        # Do not inherit another session's active output.
        [void]$usb.Exchange([byte[]]@(2,0xE2),1)
        $dialog=New-Object Windows.Forms.Form
        $dialog.Text='GP15 Probe Output Test (target disconnected)'
        $dialog.ClientSize=New-Object Drawing.Size(480,230)
        $dialog.StartPosition='CenterParent';$dialog.FormBorderStyle='FixedDialog'
        $dialog.MaximizeBox=$false;$dialog.MinimizeBox=$false
        $info=New-Object Windows.Forms.Label
        $info.Text="USB only. GP15 to meter/scope, reference to Pico GND. Each test expires in 10 seconds. Do not attach a target."
        $info.SetBounds(12,12,456,48);$dialog.Controls.Add($info)
        $mode=New-Object Windows.Forms.ComboBox
        $mode.DropDownStyle='DropDownList';$mode.SetBounds(12,68,456,28)
        [void]$mode.Items.AddRange([object[]]@('High impedance','HIGH (3.3 V)','LOW (0 V)','1 Hz square wave','1 kHz square wave','BDM SYNC (single pulse)'))
        $mode.SelectedIndex=0;$dialog.Controls.Add($mode)
        $status=New-Object Windows.Forms.Label
        $status.Text='Ready; GP15 released.';$status.SetBounds(12,112,456,36);$dialog.Controls.Add($status)
        $start=New-Object Windows.Forms.Button
        $start.Text='Start (10 s max)';$start.SetBounds(12,168,148,34);$dialog.Controls.Add($start)
        $stop=New-Object Windows.Forms.Button
        $stop.Text='Stop / release';$stop.SetBounds(168,168,148,34);$stop.Enabled=$false;$dialog.Controls.Add($stop)
        $close=New-Object Windows.Forms.Button
        $close.Text='Close';$close.SetBounds(324,168,144,34);$dialog.Controls.Add($close)
        $timer=New-Object Windows.Forms.Timer
        $timer.Interval=250
        # Query firmware state rather than assuming the host timer controls GP15.
        $timer.Add_Tick({
            try {
                $r=$usb.Exchange([byte[]]@(2,0xE0),6)
                if($r[1] -ne 0x50 -or $r[2] -ne 0x44 -or $r[3] -ne 1){throw 'Invalid diagnostic reply.'}
                if($r[4] -eq 0){$timer.Stop();$status.Text='Released by firmware.';$start.Enabled=$true;$stop.Enabled=$false;$mode.Enabled=$true}
            } catch {
                $timer.Stop();$start.Enabled=$false;$stop.Enabled=$false
                $status.Text='USB lost or unresponsive. Firmware deadline still applies.'
                Log ('Diagnostic query failed: '+$_.Exception.Message)
                try{[void]$usb.Exchange([byte[]]@(2,0xE2),1)}catch{}
            }
        }.GetNewClosure())
        $start.Add_Click({
            $start.Enabled=$false;$mode.Enabled=$false;$stop.Enabled=$true
            try {
                [void]$usb.Exchange([byte[]]@(4,0xE1,$mode.SelectedIndex,0xA5),1)
                $status.Text='Active: '+$mode.Text+' (10 s maximum)'
                Log ('GP15 diagnostic started: '+$mode.Text);$timer.Start()
            } catch {
                $status.Text='Start failed; releasing or waiting for firmware timeout.'
                $stop.Enabled=$false
                Log ('Diagnostic start failed: '+$_.Exception.Message)
                try{[void]$usb.Exchange([byte[]]@(2,0xE2),1)}catch{}
            }
        }.GetNewClosure())
        $stop.Add_Click({
            $timer.Stop()
            try {
                [void]$usb.Exchange([byte[]]@(2,0xE2),1)
                $status.Text='Released.';$start.Enabled=$true;$mode.Enabled=$true
                Log 'GP15 diagnostic stopped.'
            } catch {
                $status.Text='Stop unconfirmed; firmware deadline still applies.'
                Log ('Diagnostic stop failed: '+$_.Exception.Message)
            } finally {$stop.Enabled=$false}
        }.GetNewClosure())
        $close.Add_Click({$dialog.Close()}.GetNewClosure())
        [void]$dialog.ShowDialog($f)
    } finally {
        if($timer){$timer.Stop();$timer.Dispose()}
        if($verified){
            try{[void]$usb.Exchange([byte[]]@(2,0xE2),1);Log 'GP15 released on dialog close.'}
            catch{Log 'Release unconfirmed; disconnect USB and allow firmware timeout before attaching a target.'}
        }
        $usb.Dispose()
        if($dialog){$dialog.Dispose()}
    }
}
Button 'Probe Output Test' 613 300 217 {Invoke-ProbeOutputTest}

Log 'Ready. Start with USB driver status and Detect USB probe, with ALL target wires disconnected. Do not connect original targets until hardware qualification is complete.'
[void]$f.ShowDialog()
$f.Dispose()
