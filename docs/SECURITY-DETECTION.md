# MC9S08QG8 security preflight

Reference: [NXP MC9S08QG8/QG4 datasheet Rev. 5](https://www.nxp.com/docs/en/data-sheet/MC9S08QG8.pdf), sections 4.6, 4.7.2, 4.7.4, 5.8.6 and Tables 4-3, 4-4, 4-9.

## Required read-only observations

Use the background memory read operation, not an erase, blank-check or unlock operation. First qualify the electrical interface and transport on expendable hardware.

- SDIDH (0x1806) and SDIDL (0x1807): combine the low nibble of SDIDH and SDIDL; expected 12-bit family identifier 0x009. The upper nibble is indeterminate. Do not use this ID alone to distinguish flash capacity.
- FOPT (0x1821): live security bits 1:0. Reserved bits 5:2 should read zero.
- FPROT (0x1824): live block protection; bit 0 set indicates no block protection. This is distinct from readout security.
- NVOPT (0xFFBF) and NVPROT (0xFFBD): nonvolatile values, meaningful only after read access is established.

Repeat independent identity and live-register reads. A valid identity and consistent FOPT are prerequisites to interpreting security. Return UNKNOWN on transport errors, invalid identity, inconsistent readings or invalid reserved bits. A valid FOPT low two bits equal to 2 indicates unsecured; other values indicate secured. Never infer security or blank flash from uniform dump contents.

## Host workflow and reporting

Display identity, raw FOPT, raw FPROT, security state (SECURED / UNSECURED / UNKNOWN), and transport error separately. Stop before backup if secured or unknown. Do not invoke any automatic recovery, erase, unlock, blank-check, or security modification. If unsecured, independently confirm the target variant, then perform two full flash reads, compare bytes and SHA-256; reject uniform or inconsistent images for manual investigation. Recheck live identity and security after readback. Keep all images and logs local.

## Acceptance tests

| Observation | Expected result |
| --- | --- |
| Valid repeated identity, FOPT 0x02 or 0xC2 | Unsecured |
| Valid repeated identity, FOPT low bits 00, 01, 11 | Secured, stop |
| All-zero or all-one identity | Unknown, stop |
| FOPT reserved bits nonzero | Unknown, stop |
| Timeout or mismatched repeated values | Unknown, stop |
| Secured flash reads as zeros | Never label blank or save as valid firmware |
| FPROT bit 0 clear | Report block protection independently |

The firmware now enforces the QG8-specific preflight before each flash block in preservation mode. The pure classifier, integrated memory handler and command dispatcher have passed simulated regression suites in CI. The [PowerShell GUI](../gui/README.md) has a dedicated security detection action and pre/post-read checks, with target-free native DLL initialization validated in CI and initial physical USB enumeration reported on one workstation. These results do not establish physical target communication or security detection on silicon. Complete [hardware qualification](HARDWARE-QUALIFICATION.md) before original-device access.
