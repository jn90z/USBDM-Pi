# USBDM-Pi

RP2040-based USB background debug interface for Freescale/NXP HCS08 targets. This independently maintained repository consolidates the programmer firmware, Windows GUI, native runtime tooling and qualification tests.

## Origins and acknowledgments

Credit to [Lorenzo Bartolini](https://github.com/lorenzobartolini00/USBDM-Pi) for the original RP2040 USBDM implementation. The subsequent modernization adds bounded USB/BDM transport, preservation enforcement, native Windows integration, automated tests and portable packaging. The development snapshot was consolidated in [NXP-MC9S08QG8-firmware-re](https://github.com/jn90z/NXP-MC9S08QG8-firmware-re), then imported back into this upstream fork from commit [`8a6ce3d`](https://github.com/jn90z/NXP-MC9S08QG8-firmware-re/commit/8a6ce3d951d22c605da761727e001459b1440714), with all 45 tracked file hashes and the complete Git tree verified. The original upstream commit is retained as the parent of the import and in `archive/upstream-original`. Original provenance and licensing notices remain intact.

## Status

Experimental preservation firmware. The previous repository passed five host regression suites, ARM compilation, Windows self-tests and combined packaging. Both architectures passed target-free native API qualification using five vendor DLLs each. [Previous native qualification](https://github.com/jn90z/USBDM-Pi/actions/runs/49738532871). [Historical tested build](https://github.com/jn90z/NXP-MC9S08QG8-firmware-re/actions/runs/49822846474); current fork CI: [Actions](https://github.com/jn90z/USBDM-Pi/actions). An initial physical USB bench test of commit `237ce0c` on 2026-12-16 reported WINUSB device status OK and one native probe using DLL 0x40C01. See the [bench result and remaining USB checks](docs/USB-QUALIFICATION.md#first-physical-usb-bench-result-2026-12-16). Reconnect/capability checks, BDM electrical qualification and target communication remain pending. Do not connect irreplaceable targets. The USB protocol is vendor-specific, not a serial COM port.

## Repository layout

| File | Responsibility |
| --- | --- |
| main.c | Initialization, USB polling and LED status |
| config.h | GPIO, clock and USB configuration |
| bdm.c | HCS08 command encoding and transport state |
| bdm-data.pio | Timing-critical data transfers |
| bdm-sync.pio | Timing synchronization |
| pio_functions.c | PIO setup, FIFO operations and timing helpers |
| cmd_proc.c | Host command dispatch |
| usbdm.c | USB request reception and response transmission |
| usb_descriptors.c | USB descriptors |
| tusb_config.h | TinyUSB configuration |
| CMakeLists.txt | Firmware build |
| security_qg8.h | Pure QG8 family identity and security classifier |
| tests/ | Host-side USB, classifier, preservation gate and dispatcher regression suites |
| BUILD.md | Build instructions and qualification gates |
| docs/ | USB, security and hardware qualification procedures |
| gui/ | Windows PowerShell 5.1 programmer and user guide |

## Hardware

Original configuration assigns BKGD to GP15 (physical pin 20 on the original Pico). Target voltage, electrical interface, power sequencing and reset behavior must be qualified independently. Do not directly connect unknown-voltage signals. Initial USB enumeration should be performed without a target connected.

## Build

See [BUILD.md](BUILD.md) for the pinned baseline SDK and local build commands. Load a successfully built UF2 through BOOTSEL only after reviewing the build diagnostics.

## Combined experimental package

The Pico build workflow now includes Windows GUI validation and a packaging job that depends on both successful builds. Download the combined artifact from a successful workflow run after checking the commit and package SHA256SUMS.txt. It includes the UF2, PowerShell script, documentation and build provenance; the combined artifact includes pinned runtime acquisition tools. A separate CI job assembles and validates the DLL-bundled ZIP without publicly publishing vendor DLLs until the distribution gate is resolved. Windows driver binding is separate. Artifacts expire after seven days. This is not a production release.

## Preservation mode

The default firmware restricts host commands and memory addresses. The QG8 flash-read handler performs two independent identity/FOPT/FPROT observations before each flash block. Secured or unknown states reject flash reads. These controls are tested in host simulations, not yet on silicon. The probe has no target supply control; VDD-off is acknowledged as a no-op.

## Qualification sequence

1. [USB-only qualification](docs/USB-QUALIFICATION.md)
2. [Electrical and expendable-target qualification](docs/HARDWARE-QUALIFICATION.md)
3. [Security detection and backup acceptance](docs/SECURITY-DETECTION.md)

The [PowerShell GUI](gui/README.md) is now maintained in this repository alongside the firmware. It includes experimental security reporting. Its hardware-free Windows self-tests pass; native DLL initialization and target-free enumeration passed on both x86 and x64 in the previous repository. Interactive GUI launch and physical USB enumeration have now been observed on one workstation; target operation remains unverified.

Run from the repository root with `powershell.exe -NoProfile -STA -File .\gui\USBDM-Pi.ps1`. The hardware-free self-test uses `powershell.exe -NoProfile -File .\gui\USBDM-Pi.ps1 -SelfTest`. Both firmware and Windows CI workflows are maintained here.

## Development and documentation

This fork's `main` is the active integration baseline for future development and an eventual upstream pull request. The original upstream history is retained; the companion NXP-MC9S08QG8-firmware-re repository retains the detailed development history and historical build records. Do not delete it before preserving that history. No upstream pull request has been opened. Explain timing assumptions, units, ownership, buffer limits, error propagation and hardware side effects in comments; use Doxygen-style interfaces where appropriate. Retain existing copyright notices and attribution. Keep each functional change reviewable and report test coverage honestly.

Never commit customer firmware, board images, private paths or logs. Do not erase or unsecure original devices. Validate programming separately on expendable replacement hardware.

## Licensing

See [LICENSE.md](LICENSE.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Existing copyright notices remain in effect. The standalone vendor-DLL package is assembled for validation; public distribution is gated on corresponding-source and inherited-code permission review.
