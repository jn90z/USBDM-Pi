# USBDM-Pi Windows GUI

Version 0.3.0-dev — experimental Windows PowerShell 5.1 WinForms frontend. The native preservation path targets MC9S08QG8 (8 KiB, 0xE000–0xFFFF). Start with the [project README](../README.md) and [illustrated bench guide](../docs/USBDM-Pi_Bench_Guide.pdf).

## Setup

Extract the combined CI artifact; do not move the GUI out of its package. With all target wires disconnected, flash the included Pico UF2 using BOOTSEL as described in the main README. From the package root:

```powershell
powershell.exe -NoProfile -File .\tools\Get-VendorRuntime.ps1
powershell.exe -NoProfile -STA -File .\gui\USBDM-Pi.ps1
```

The acquisition script verifies the pinned official installer and extracts the local DLL runtime for x86 and x64. It does not install drivers. The GUI also searches approved installed libraries; match the DLL architecture to the PowerShell process and approve the displayed path/hash. See [Windows dependencies](../docs/WINDOWS-DEPENDENCIES.md).

Click **USB driver status** and **Detect USB probe** with no target attached. Confirm exactly one probe. Device enumeration does not identify the MCU or prove BDM compatibility. Complete [USB qualification](../docs/USB-QUALIFICATION.md), then [electrical and expendable-device qualification](../docs/HARDWARE-QUALIFICATION.md).

## Native preservation actions (experimental)

After qualification, verify authorization, exact MCU variant, contact map, external target power and safe interface. No Pico VDD supply, voltage sensing or reset control is implemented. Debug attachment can interrupt execution.

- **Detect MCU security** attempts a normal attach and makes two independent identity/FOPT/FPROT observations. It distinguishes SECURED, UNSECURED and UNKNOWN. The family ID alone does not distinguish QG8 from QG4.
- **Native read (test)** requires one probe, matching approved library, operator power/wiring confirmation and acknowledgement of the experimental warning. It requires live unsecured results before and after reading, reads 128-byte blocks, stops at the first error, rejects uniform images and non-unsecured image security bytes, and saves a candidate BIN only after a full successful read.
- **Validate / hash** and **Compare two reads** check completeness and normalized bytes for supported BIN or Motorola S-record files. Repeat independent reads and compare SHA-256 with a known reference on expendable hardware before relying on a backup. Matching files alone do not establish successful live readout.

If attachment fails or the state is secured/unknown, stop. The native adapter does not automatically reset, recover, erase, unlock or write target memory. Some targets require a special-mode reset to attach; this version intentionally does not attempt recovery. See [security preflight](../docs/SECURITY-DETECTION.md).

## Separate vendor utility workflows

**Open read utility** launches a separately installed USBDM Memory Dump application; the local DLL extraction does not install it. Tool settings and the exact probe/target workflow require separate qualification. Do not assume this external utility has the native preservation safeguards.

**Program replacement** and **Verify replacement** invoke separately installed vendor CLI tools. Programming requests mass erase, program and verify and is destructive. Never use these controls on an original device. Only use on authorized, physically isolated replacement hardware with a separately qualified programming probe and workflow; default Pico preservation firmware does not support writes. Review calibration and application behavior before any production use. Nonzero process exit is a failure.

## Testing and privacy

```powershell
powershell.exe -NoProfile -File .\gui\USBDM-Pi.ps1 -SelfTest
```

The synthetic self-test exercises file normalization, all 256 FOPT values, identity and transport errors. Windows CI syntax/self-tests and x86/x64 target-free native runtime initialization have passed. Interactive GUI launch and physical USB enumeration were reported successful on one workstation; no physical target attach, security read, dump or replacement programming has been qualified.

Store firmware images, logs and local configuration privately outside the checkout. Temporary converted S-record cleanup is not secure deletion. Do not commit personal or target-specific material.

## References

- [NXP MC9S08QG8 datasheet](https://www.nxp.com/docs/en/data-sheet/MC9S08QG8.pdf)
- [USBDM API header](https://usbdm.sourceforge.io/USBDM_V4.12/USBDM_JS16/html/_u_s_b_d_m___a_p_i_8h_source.html)
- [USBDM flash programmer CLI](https://usbdm.sourceforge.io/USBDM_V4.12/USBDM_FlashProgrammers/html/index.html)
- [Official USBDM downloads](https://sourceforge.net/projects/usbdm/files/)
