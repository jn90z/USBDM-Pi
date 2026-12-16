# Baseline build and qualification

Upstream snapshot: 4c8757eb80b35a5737a123274d3010f714a6abfb. The original upstream snapshot is retained in archive/upstream-original; main is the integration baseline. No project-wide license was found; obtain permission before distributing modified firmware or binaries. Individual third-party notices do not establish a license for the entire project.

## Local build

Use Pico SDK 1.5.1, the version used by current CI. Install CMake, Ninja, Git and an ARM embedded GCC toolchain. In PowerShell:

```powershell
git clone --branch 1.5.1 --recursive https://github.com/raspberrypi/pico-sdk.git
$env:PICO_SDK_PATH = (Resolve-Path ./pico-sdk).Path
git clone --branch main https://github.com/jn90z/USBDM-Pi.git
cd USBDM-Pi
cmake -S . -B build -G Ninja -DPICO_BOARD=pico
cmake --build build
```

Record SDK revision, compiler version and any diagnostics locally. Expected output is build/usbdm-pi.uf2 if successful. Do not connect a target for initial USB enumeration. CI has passed ARM compilation; a local build must be checked independently.

## Qualification

Follow [USB qualification](docs/USB-QUALIFICATION.md), [hardware gates](docs/HARDWARE-QUALIFICATION.md), and the [illustrated bench guide](docs/USBDM-Pi_Bench_Guide.pdf). CI verifies software behavior, not actual electrical signaling or target access.

## Transport hardening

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

Host-side regression suites cover transport, dispatcher, preservation, security classification and WinUSB descriptors and have passed CI. Physical USB/BDM cases in the table remain to be qualified independently. The receive watchdog does not yet bound every TX FIFO operation, prove target presence, or detect every invalid sampled bit. USB TX backpressure, partial-frame expiration, physical signaling, security handling and reset sequencing still require review. Use only expendable test hardware until qualification is complete.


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

The SDK 1.5.1 CI build passed compilation and UF2/ELF existence checks. Subsequent builds must pass independently. The workflow now uploads experimental UF2, ELF and SHA256SUMS.txt files on success, retained for seven days. Download the artifact from the successful run for the exact commit being tested. Verify the UF2 checksum before use (PowerShell: Get-FileHash .\usbdm-pi.uf2 -Algorithm SHA256). The combined artifact also includes the GUI, documentation and pinned runtime acquisition tools. Install using BOOTSEL with no target wires attached. This is a diagnostic build, not a validated programmer release.
