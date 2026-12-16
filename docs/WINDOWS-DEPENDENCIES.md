# Windows dependencies

The GUI requires Windows PowerShell 5.1. CI has validated x86 and x64 native initialization without a target. Initial physical USB detection with WINUSB was reported on one workstation; compatibility and automatic binding on other workstations are not guaranteed.

## Local runtime acquisition

From the root of the combined package:

```powershell
powershell.exe -NoProfile -File .\tools\Get-VendorRuntime.ps1
```

This obtains the pinned official USBDM MSI listed in `tools/vendor-runtime-manifest.json`, verifies its hash, extracts the runtime and verifies DLL hashes. It creates local `lib/x86` and `lib/x64` directories. A full USBDM installation is not required for native GUI diagnostics. It does not install USB drivers, elevate automatically or install the standalone Memory Dump/Flash Programmer applications. Network and local execution permissions are required. Do not bypass IT policy or download individual DLLs from unofficial sites.

The GUI searches these local directories and approved installed libraries, checks the PE machine field, displays the candidate path and asks for hash approval before loading. Match the DLL architecture to the PowerShell process. A correct PE machine field alone does not establish ABI compatibility.

## Driver binding

The firmware implements the Microsoft OS 1.0 compatible-ID response advertising WINUSB; extended interface properties are not implemented. Windows driver binding depends on policy and device identity. Use **USB driver status** for PnP inventory without loading a DLL. If binding fails, consult an administrator and use an approved driver installation if needed. See [USB qualification](USB-QUALIFICATION.md).

- [Official USBDM downloads](https://sourceforge.net/projects/usbdm/files/)
- [Vendor driver instructions](https://usbdm.sourceforge.io/USBDM_V4.12/USBDM_JS16/html/driver_page.html)
- [Vendor software instructions](https://usbdm.sourceforge.io/USBDM_V4.12/USBDM_JS16/html/software_installation_page.html)
- [Microsoft WinUSB automatic installation](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/automatic-installation-of-winusb)

## API and distribution

The [USBDM API header](https://usbdm.sourceforge.io/USBDM_V4.12/USBDM_JS16/html/_u_s_b_d_m___a_p_i_8h_source.html) documents WINAPI, an unsigned-byte device index, unsigned integer counts and addresses; HCS08 target type is 1, 4.12.x version encoding is 0x040Cxx. FindDevices creates a list released by ReleaseDevices. Target-free initialization and enumeration are not proof of target attach safety or correct physical readout.

The combined CI artifact contains project firmware, GUI, documentation and acquisition tools, not vendor DLLs or drivers. CI separately assembles and checks a temporary standalone ZIP with both five-DLL runtimes, without uploading it. Do not redistribute vendor binaries until exact corresponding source, provenance, notices and project licensing compatibility have been reviewed.
