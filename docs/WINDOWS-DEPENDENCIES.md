# Windows dependencies

Status: vendor documentation reviewed; actual Windows USB binding and native DLL execution not yet tested.

## Obtain approved dependencies

- Official USBDM downloads: https://sourceforge.net/projects/usbdm/files/
- Driver instructions: https://usbdm.sourceforge.io/USBDM_V4.12/USBDM_JS16/html/driver_page.html
- Software instructions: https://usbdm.sourceforge.io/USBDM_V4.12/USBDM_JS16/html/software_installation_page.html

The Windows software MSI and signed USB driver MSI are separate. The current listed software candidate is USBDM_4_12_1_340_Win.msi. Do not assume Windows 11 compatibility or driver approval. Use IT-approved installation if required; do not replace drivers or elevate automatically. The GUI itself requires Windows PowerShell 5.1.

## Portable runtime plan

Use the installed vendor DLL first, with its matching dependencies and process architecture. Then qualify a minimal local runtime extracted from an approved vendor distribution. Do not redistribute vendor binaries until license, provenance, dependency closure and hashes have been reviewed. Do not download individual DLLs from unofficial sites.

## API review

Reference: https://usbdm.sourceforge.io/USBDM_V4.12/USBDM_JS16/html/_u_s_b_d_m___a_p_i_8h_source.html

The published header documents Windows WINAPI, an unsigned-byte device index, unsigned integer device count, and unsigned integer memory space/count/address. HCS08 target type is 1. The version encoding uses hexadecimal major/minor/patch fields (4.12.x corresponds to 0x040Cxx). FindDevices creates a list released by ReleaseDevices; the GUI now requests that cleanup before Exit. Header review is not binary ABI validation. Confirm actual exported functions and dependency architecture on the selected library. Do not invoke Connect with an original target: internal DLL behavior is not yet audited.

## USB driver direction

Microsoft documents inbox WinUSB binding via Microsoft OS feature descriptors: https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/automatic-installation-of-winusb

The existing Pico advertises an OS string but lacks the corresponding vendor descriptor handler. A future firmware change should implement and test the compatible ID and interface GUID descriptors without changing upstream USB endpoints. Automatic binding remains subject to Windows policy and device identity authorization. Test target-free on a permitted PC first.

See [USB qualification](USB-QUALIFICATION.md). No driver or vendor DLL is currently bundled.

## Local library discovery

Place an approved matching USBDM DLL and its dependencies in `lib/x64` or `lib/x86` at the repository/package root. The GUI searches these folders and USBDM installation directories for candidate DLL names. It checks the PE machine field, displays the candidate path, and requests operator approval with SHA-256 before loading. This does not establish authenticity, export compatibility, or dependency closure. The USB driver status button uses Windows PnP inventory only. No library binaries are included. Automatic binding is still untested; the firmware now implements the OS 1.0 compatible-ID response but not extended interface properties.

## Standalone distribution gate

The combined workflow assembles a private standalone ZIP including both five-DLL runtimes, validates native initialization and enumeration without hardware, and verifies ZIP hashes. Public artifacts remain source-only plus project firmware until exact corresponding source, build provenance, license notices, and project licensing compatibility have been reviewed. Do not interpret an open-source project label or a generic source link as sufficient evidence of binary redistribution compliance. The official installer is pinned in tools/vendor-runtime-manifest.json; the runtime acquisition helper remains available for local use. Windows USB driver binding is separately qualified and no driver installation is automated.
