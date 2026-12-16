# Baseline build and qualification

Upstream snapshot: 4c8757eb80b35a5737a123274d3010f714a6abfb. Main and archive/upstream-original remain untouched. No project-wide license was found; obtain permission before distributing modified firmware or binaries. Individual third-party notices do not establish a license for the entire project.

## Local build

Start with Pico SDK 1.5.1 as a legacy compatibility candidate, not a verified supported version. Install CMake, Ninja, Git and an ARM embedded GCC toolchain. In PowerShell:

```powershell
git clone --branch 1.5.1 --recursive https://github.com/raspberrypi/pico-sdk.git
$env:PICO_SDK_PATH = (Resolve-Path ./pico-sdk).Path
git clone --branch feature/modernization https://github.com/jn90z/USBDM-Pi.git
cd USBDM-Pi
cmake -S . -B build -G Ninja -DPICO_BOARD=pico
cmake --build build
```

Record SDK revision, compiler version and any diagnostics locally. Expected output is build/usbdm-pi.uf2 if successful. Do not connect a target for initial USB enumeration. No build has been executed yet.

## Initial source audit

- CMakeLists.txt: redundant source declarations and direct SDK tools include; assess against baseline build before removing.
- main.c: custom TinyUSB device stack; USB stdio may conflict, but pio_functions.c references stdio_usb_init. Treat these as coupled changes.
- bdm.c: local state-machine variable shadows static sm in at least two initialization paths. Can select the wrong state machine.
- pio_functions.c: wait_end_operation polls RX FIFO indefinitely. Missing target response can hang communication.
- usbdm.c: reads first byte without checking zero-byte transfer; saves last byte from command buffer before copying current packet; unchecked offset and length before memcpy. Review framing and bounds before connecting hardware.
- cmd_proc.c: default reported external power is not proof of measured target voltage. Audit status reporting, target command support and all write/reset paths.
- config.h: GP15 is BKGD; hardware capability does not advertise voltage control. Do not assume GPIO voltage compatibility or RESET control.

## Gates

1. Reproduce original build locally.
2. Establish license/permission before modified firmware distribution.
3. Fix build and USB compatibility with reproducible tests.
4. Add packet parser tests and timeout handling; review PIO state ownership.
5. USB-only enumeration with no target.
6. Verify electrical interface and timing on sacrificial target.
7. Compare independent readbacks; validate security/error handling.
8. Only after qualification consider original targets.

No customer data, firmware dumps, PCB details or private paths may enter this repository.


## Transport hardening changes (development branch)

The receive watchdog is initially 100 ms per PIO operation. A timeout or invalid synchronization invalidates the cached target clock, stops the state machine, clears its FIFOs and releases BKGD. The command dispatcher returns a transport error rather than reporting placeholder data as a successful read. Block operations stop at the first detected transport failure. This is not a transactional write: bytes written before a failure cannot be rolled back.

### Required regression tests

| Test | Expected behavior |
| --- | --- |
| USB enumeration with no target | Device enumerates; no automatic target write |
| Zero-byte USB read | No dispatch |
| Unexpected continuation / oversized frame | Illegal-parameters response |
| Short memory-write payload | No target dispatch |
| Missing target synchronization response | Bounded failure; BKGD released |
| Invalid sync measurement | No invalid divider calculation |
| Timeout during block transfer | Error-only response, no successful partial dump |
| Valid zero-byte target data | Not confused with a detected timeout |
| Reconnect after timeout | Fresh synchronization required |

All these are expected behaviors, not passed tests. The receive watchdog does not yet bound every TX FIFO operation, prove target presence, or detect every invalid sampled bit. USB TX backpressure, partial-frame expiration, physical signaling, security handling and reset sequencing still require review. Use only expendable test hardware until qualification is complete.


## USB response lifecycle

The vendor transport keeps a single outstanding application response. It copies the response out of the command buffer, advances the write offset by the number of bytes accepted by TinyUSB and services the remaining bytes during subsequent main-loop iterations. A disconnect discards application-level pending data; this is not a guarantee of host receipt. USB packet boundaries and completion behavior must still be tested against the actual USBDM driver.

An incomplete request expires after 1000 ms of inactivity. The next incoming packet is parsed from a fresh state. This value is an initial engineering default, not a protocol specification.

Additional regression cases:
- TX buffer unavailable: retain the response without dispatching another request.
- Partial TX acceptance: preserve byte order and resume at the correct offset.
- Disconnect during a pending reply: clear the application queue.
- Abandoned fragmented request: discard it before accepting a new frame.
- Multi-packet and endpoint-size-aligned replies: verify against the real host driver.

## Experimental build artifacts

The initial SDK 1.5.1 CI build at f1c968a passed compilation and UF2/ELF existence checks. Subsequent builds must pass independently. The workflow now uploads experimental UF2, ELF and SHA256SUMS.txt files on success, retained for seven days. Download the artifact from the successful run for the exact commit being tested. Verify the UF2 checksum before use (PowerShell: Get-FileHash .\usbdm-pi.uf2 -Algorithm SHA256). Install using BOOTSEL with no target wires attached. This is a diagnostic build, not a validated programmer release.
