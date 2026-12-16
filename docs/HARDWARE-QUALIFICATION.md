# Hardware qualification gates

Status: Gate 1 partially completed (initial physical USB enumeration passed); Gates 2–5 NOT RUN. Successful CI and initial USB detection do not qualify electrical signaling. Use the exact firmware commit and record every result locally.

See the [illustrated bench guide](USBDM-Pi_Bench_Guide.pdf) for the Pico/MCU signal map and printable continuity worksheet. It is not a circuit design or certification.

## Gate 1 — no target

Complete [USB qualification](USB-QUALIFICATION.md). Verify enumeration and host version/capability requests. Do not issue target commands yet.

## Gate 2 — electrical review

Use the NXP QG8 data sheet and RP2040 electrical specifications to establish allowed voltages, interface topology, power sequencing and BKGD timing. Identify the actual target package and pinout from manufacturer documentation; never assume pad order. With power removed, confirm continuity and ground. Review the target-referenced pull-up and level translation or buffering requirements. The Pico does not provide controlled target power or voltage sensing. Do not connect an unknown-voltage signal or assume a direct GPIO connection is acceptable.

## Gate 3 — waveform qualification

Use an isolated test fixture and expendable hardware, not an original assembly. Verify the interface design first. Capture idle, SYNC and data transitions with an oscilloscope; use a logic analyzer for decoding where useful. Compare voltage levels, low pulse widths, turnaround, release, sample timing and any active-high speed-up pulses against the manufacturer's BDM specification. Check for contention and back-powering under all intended power states. The current PIO program retains active-high signaling, so these checks are mandatory. Confirm that timeout and disconnect leave the interface released. Do not proceed if any measurement is out of specification or ambiguous.

## Gate 4 — expendable MCU security

Use independently characterized unsecured and secured sacrificial devices. Verify correct family identity, two consistent live FOPT/FPROT observations, and expected security classification. Test disconnection and invalid responses: the result must be unknown, not unsecured. Confirm no flash read is attempted for secured or unknown results, and no memory write, erase, unlock or reset is requested by the host workflow. See [security preflight](SECURITY-DETECTION.md).

## Gate 5 — backup qualification

On an expendable unsecured QG8 with a known reference image, compare two independent readbacks with the reference. Verify byte count, byte equality and SHA-256. Repeat security checks after reading. A uniform or inconsistent result is a failure. No original device may be attached until the preceding gates pass and the exact interface and software configuration are approved.

## Local record

Record date, operator, Pico model, firmware commit and hash, host OS, driver and DLL versions, fixture revision, target marking, voltage measurements, waveform captures, test outcome and deviations. Keep customer details and images out of this repository.
