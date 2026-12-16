# USB qualification — original RP2040 Pico

This procedure tests the programmer only. Disconnect all target wires, including BKGD, before connecting USB. Do not use an original target to qualify the transport.

## Descriptor audit (source review)

| Field | Current source value |
| --- | --- |
| VID/PID | 16D0:0567 (upstream compatibility identity) |
| Class | Vendor specific |
| Bulk OUT | 0x01 |
| Bulk IN | 0x82 |
| EP0 maximum packet | 32 bytes |
| Bulk packet size | SDK CFG_TUD_VENDOR_EPSIZE |
| CDC interface | Disabled |
| Product string | USBDM ARM-SWD for OpenSDAv2.1 (inconsistent with HCS08 implementation) |
| Serial string | Fixed, not unique between devices |
| MS OS string | Index 0xEE; vendor code 0x30 |
| Power attributes | Self-powered, 500 mA declared |

The firmware implements the Microsoft OS 1.0 compatible-ID request (0x30, index 4), advertising WINUSB. Host regression tests pass; a physical bench test on one workstation subsequently observed a working WINUSB driver binding (see result below). Automatic binding on other workstations remains unverified. Do not infer driver compatibility from VID/PID alone. Preserve the upstream identity and endpoint addresses during baseline testing; review authorization to use the assigned USB identity before distribution. Do not install arbitrary drivers or replace a working driver on a managed computer.

## Install an experimental build

1. Open https://github.com/jn90z/USBDM-Pi/actions and choose a successful run for the intended commit.
2. Download and unzip the combined artifact. Compare `Get-FileHash .\firmware\usbdm-pi.uf2 -Algorithm SHA256` against SHA256SUMS.txt.
3. With all target wires removed, hold BOOTSEL while plugging in a USB data cable. Release BOOTSEL when RPI-RP2 appears.
4. Copy usbdm-pi.uf2 to the RPI-RP2 drive. The Pico should reboot.
5. Check Windows Device Manager for new devices and hardware IDs. This is not a COM-port device.

PowerShell inventory (read-only):

```powershell
Get-PnpDevice -PresentOnly | Where-Object InstanceId -like '*VID_16D0&PID_0567*' |
    Format-List Status,Class,FriendlyName,InstanceId
```

From the extracted package root, acquire the approved DLL runtime with `powershell.exe -NoProfile -File .\tools\Get-VendorRuntime.ps1` (see [Windows dependencies](WINDOWS-DEPENDENCIES.md)). Launch `powershell.exe -NoProfile -STA -File .\gui\USBDM-Pi.ps1` from the combined package. Click USB driver status first; this requires no vendor DLL. If approved local runtime DLLs are present, click Detect USB probe. Do not open any target utilities. Record Windows version, device status, driver provider/version, and enumeration results. Do not click program, erase, unlock or connect to target. If Windows shows a driver error, ask IT for an approved USBDM driver installation; do not bypass administrative policy.

## First physical USB bench result (2026-12-16)

Tested combined build: `237ce0cce31cc2ddcdd4f6d5790ea160cc2bc445` (historical CI run 49822846474).

Operator-reported results on a Windows PowerShell 5.1 workstation, using the combined package and locally acquired vendor runtime:

| Check | Observed result |
| --- | --- |
| Pinned runtime download, extraction and DLL hash verification | Passed |
| Interactive GUI launch | Passed |
| Native enumeration | 1 probe |
| Native DLL version | 0x40C01 (4.12.1) |
| Windows device name | USBDM ARM-SWD for OpenSDAv2.1 |
| Windows device status / class | OK / USBDevice |
| Driver service | WINUSB |

The operator reported successful local runtime acquisition without a full vendor installation or administrative intervention. The bench session was at the USB-only stage; no target operation was reported. No customer data, private paths, or raw logs are retained here.

**Status: initial physical USB enumeration passed on one workstation; Gate 1 is not fully closed.** Reconnect/re-enumeration consistency, actual hardware ID, firmware hash confirmation, and target-free probe capability/version requests remain to be recorded. Driver installation history and Windows build were not independently established. A DLL version is not a Pico firmware version. No BDM electrical, target attachment, security, flash-read or programming test has passed yet.

## Pass criteria

- BOOTSEL installation completes and device re-enumerates consistently.
- Windows reports the expected VID/PID and a usable driver.
- USBDM host utility can list the device and query version/capabilities without a target.
- Repeated disconnect/reconnect does not leave stale responses or crash the host.
- No target is attached throughout this phase.

If a check fails, record the exact status/error and build commit. Return to BOOTSEL to replace experimental firmware. USB enumeration is not proof of BDM timing, voltage compatibility, target security behavior or reliable firmware readback.
