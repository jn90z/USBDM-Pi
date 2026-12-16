# Third-party notices and release requirements

The runtime is obtained from USBDM 4.12.1.340; exact binary hashes are recorded in `tools/vendor-runtime-manifest.json`. The upstream source project is https://github.com/podonoghue/usbdm and its release distribution is https://sourceforge.net/projects/usbdm/files/Version%204.12.1/Software/ . These references identify upstream projects, not verified corresponding source for each binary.

| Component | Upstream | License family to verify against exact source |
| --- | --- | --- |
| usbdm.4.dll | https://github.com/podonoghue/usbdm | GPL v2 family; inspect exact file grants |
| libusb-1.0.dll | https://github.com/libusb/libusb | LGPL 2.1 or later |
| libstdc++-6.dll, libgcc_s_*.dll | https://gcc.gnu.org/ | GPL with GCC Runtime Library Exception; exact versions and notices required |
| libwinpthread-1.dll | https://github.com/mingw-w64/mingw-w64 | Preserve exact winpthreads license and copyright notices |
| Pico SDK and TinyUSB | https://github.com/raspberrypi/pico-sdk and https://github.com/hathach/tinyusb | Preserve pinned source notices and applicable licenses |

## Publication checklist

- Identify exact source revisions and build scripts for each binary, including toolchain runtime versions and downstream changes.
- Preserve complete license texts, copyright notices, and exceptions from matching sources.
- Provide corresponding source through an applicable license-compliant distribution method; ensure recipients can obtain it for the required period. Do not substitute a generic upstream homepage for matching source.
- Confirm permission to distribute inherited USBDM-Pi files and compatibility of combined works.
- Include this file, project licensing, source provenance and notices in the release archive.
- Keep public binary publication disabled until the above are documented. Local acquisition from the vendor is not a public redistribution of vendor DLLs by this repository.

No claim of completed license compliance is made at this stage.
