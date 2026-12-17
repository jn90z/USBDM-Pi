# USBDM-Pi

Experimental RP2040-based USB background debug interface for Freescale/NXP HCS08 devices, with a Windows PowerShell GUI, native runtime tooling, and preservation-mode safeguards. The current read-only workflow is specifically tested in simulation for MC9S08QG8 (8 KiB flash); other MCU variants are not qualified.

**Start here: [Illustrated bench guide (PDF)](docs/USBDM-Pi_Bench_Guide.pdf)** · [Builds and downloads](https://github.com/jn90z/USBDM-Pi/actions) · [GUI reference](gui/README.md)

## Current status

- ARM firmware compilation, five host regression suites, Windows GUI self-tests, combined packaging and x86/x64 target-free native DLL initialization have passed CI ([integration build](https://github.com/jn90z/USBDM-Pi/actions/runs/49892179112)).
- Initial physical USB enumeration on one Windows workstation was reported successful: WINUSB, one probe, native DLL version 4.12.1. See [USB bench results](docs/USB-QUALIFICATION.md).
- Reconnect/capability checks, electrical signaling, MCU attachment, live security detection, flash readback and replacement programming on physical targets remain unqualified. This is not a production programmer.

## Quick start — USB only

1. Open [Actions](https://github.com/jn90z/USBDM-Pi/actions), choose a successful Pico firmware build for the desired commit, and download the `USBDM-Pi-combined-<commit>` artifact. Artifacts expire after seven days. Extract the entire ZIP; retain the directory structure.
2. Check `BUILD-INFO.txt` and `SHA256SUMS.txt`. From the extracted root, compare the output of `Get-FileHash .\firmware\usbdm-pi.uf2 -Algorithm SHA256` to the corresponding manifest entry.
3. Disconnect **all** target wiring. Hold BOOTSEL on an original RP2040 Pico while plugging in a USB data cable. Copy `firmware/usbdm-pi.uf2` to the RPI-RP2 drive; the Pico reboots automatically.
4. Run the following from the extracted root in Windows PowerShell 5.1:

```powershell
powershell.exe -NoProfile -File .\tools\Get-VendorRuntime.ps1
powershell.exe -NoProfile -STA -File .\gui\USBDM-Pi.ps1
```

The first command downloads the pinned official USBDM installer, verifies hashes and extracts matching DLLs into local `lib/x64` and `lib/x86` directories. It does not install a USB driver or require a complete USBDM installation. The ZIP does not contain vendor DLLs; approved network access is required to acquire them. See [Windows dependencies](docs/WINDOWS-DEPENDENCIES.md).

5. In the GUI select **USB driver status**, then **Detect USB probe**. Approve the expected DLL path and hash when prompted. Expect exactly one probe. The device uses vendor-specific USB, not a COM port; its inherited product string may refer to ARM-SWD even though the firmware implements HCS08 BDM.
6. Stop at USB-only testing until [hardware qualification](docs/HARDWARE-QUALIFICATION.md) is complete. A USB detection result does not establish target compatibility.

## Wiring reference — after electrical qualification

The following table is for the original RP2040 Pico and MC9S08QG8 TSSOP-16 package. It is a signal map, **not** a validated direct-wire circuit.

| Signal | Pico | MCU pin | Standard HCS08 BDM header |
| --- | --- | --- | --- |
| BKGD | GP15, physical pin 20, through a qualified interface | 2 | 1 |
| GND | GND, e.g. physical pin 18 | 4 (VSS) | 2 |
| RESET | Not connected; no reset output assigned | 1 | 4 |
| VDD | Measure only; external target supply | 3 | 6 |

Confirm package orientation and actual contact continuity with power removed. Never assume pad ordering. Measure target voltage independently; the MCU supply range is 1.8–3.6 V, and the Pico uses 3.3 V GPIO. Do not connect Pico VBUS, VSYS, 3V3 or RUN to the target. The firmware has no target voltage sensing, power switching or dedicated reset control. A suitable bidirectional interface and timing, contention and sequencing checks are mandatory before any target attachment.

## Preservation workflow

Follow the [hardware gates](docs/HARDWARE-QUALIFICATION.md) on expendable hardware before accessing any original device. Confirm the exact target variant and authorization. Use **Detect MCU security** and only proceed if a qualified connection reports UNSECURED. SECURED or UNKNOWN means stop; never erase or unsecure an original. Use **Native read (test)** for a complete 8192-byte QG8 candidate image (0xE000–0xFFFF), then repeat independently and compare bytes and SHA-256. The GUI checks live identity and security before and after reading; the preservation firmware independently checks before each flash block. These controls are not yet qualified on silicon. Replacement programming is a separate experimental vendor CLI workflow, not supported by the default preservation-mode Pico firmware. See [security detection](docs/SECURITY-DETECTION.md) and [GUI reference](gui/README.md).

## Build and development

- [BUILD.md](BUILD.md): reproducible SDK 1.5.1 build and CI coverage.
- `config.h`, `bdm.c`, `bdm-*.pio`, `pio_functions.c`: probe GPIO, BDM commands and timing.
- `usbdm.c`, `usb_descriptors.c`, `cmd_proc.c`: USB framing, descriptors and host dispatch.
- `security_qg8.h`, `tests/`: classification and simulated regression tests.
- `gui/`, `tools/`, `docs/`: Windows frontend, runtime acquisition and qualification documentation.

Keep changes reviewable and preserve existing attribution. Do not commit private data, target firmware, photographs, local paths or logs. Record hardware results locally.

## Origins and licensing

Credit to [Lorenzo Bartolini](https://github.com/lorenzobartolini00/USBDM-Pi) for the original RP2040 implementation. The upstream baseline is preserved in `archive/upstream-original` (commit `4c8757e`). Modernization adds bounded transport, preservation controls, Windows integration, tests and packaging; the integrated source snapshot `8a6ce3d` was imported with all 45 tracked file hashes verified. See [LICENSE.md](LICENSE.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Inherited code permission and exact vendor corresponding-source/redistribution review remain open; vendor DLLs are not published in combined artifacts. CI assembles and validates a local standalone ZIP without uploading it.


## GP15 Probe Output Test (USB-only)

The standard experimental CI build enables the target-free diagnostic
(`-DUSBDM_ENABLE_DIAGNOSTICS=ON`); the read-only target protections remain
enabled. To omit the diagnostic, configure CMake with
`-DUSBDM_ENABLE_DIAGNOSTICS=OFF`.

1. Disconnect **all** target wires. Connect only the Pico by USB.
2. Use the matching UF2 and PowerShell GUI from the same build. Acquire the
   pinned local runtime with `tools/Get-VendorRuntime.ps1` if needed.
3. Open **Probe Output Test**, confirm the target is physically disconnected,
   and measure GP15 (physical pin 20 on original Pico) relative to Pico GND
   with a high-impedance meter or oscilloscope. Never apply external voltage.
4. Select a mode and press **Start (10 s max)**. Stop or close to release GP15.
   Wait until release is confirmed before reconnecting any target.

| Mode | Expected unloaded output |
| --- | --- |
| High impedance | Input, internal pulls disabled |
| HIGH | Approximately 3.3 V |
| LOW | Approximately 0 V |
| 1 Hz square wave | Nominal 50% duty, 500 ms half-period |
| 1 kHz square wave | Nominal 50% duty, 500 us half-period |
| BDM SYNC | One synthetic nominal 64 us low pulse, brief high speed-up, then high impedance; use a scope with single-shot trigger |

The Pico enforces a non-renewable 10-second lease using an alarm IRQ,
independent of the GUI. Stop, USB unmount and USB suspend release the pin;
host process failure is bounded by the same deadline. No normal bulk BDM
command is dispatched while the lease is active. The legacy BDM state is
invalidated before diagnostic ownership; no memory read, write, erase,
reset, unlock or target power operation is part of this feature.
The confirmation is an operator assertion, not electrical target detection.

Private bulk wire protocol (hex, length includes itself): query `02 E0`
returns `00 50 44 01 active mode`; start `04 E1 mode A5` returns one status
byte (mode 0–5 in the table order; A5 asserts disconnected-target confirmation);
stop `02 E2` returns one status byte. Busy and invalid requests fail closed.
Query identifies diagnostic protocol version 1 before the GUI sends a start.
Electrical waveform timing, disconnect behavior and Windows hardware
compatibility remain subject to physical bench qualification; CI is not
a substitute for these measurements.

## Type and protocol hardening

Project headers use inclusion guards and explicit type dependencies. The bulk dispatcher validates actual received length and response capacity. Wire integers are decoded explicitly; legacy SET_SPEED/SET_OPTIONS preserve the prior RP2040 little-endian behavior pending host qualification. The private Windows adapter rejects all non-diagnostic requests. Project C sources receive stronger compiler diagnostics; selected interface and format warnings fail the build. CI checks byte-order round trips and builds both diagnostics configurations. These checks do not make C memory-safe or qualify physical USB/native ABI behavior. The preservation allowlist and flash-security gate remain unchanged.
