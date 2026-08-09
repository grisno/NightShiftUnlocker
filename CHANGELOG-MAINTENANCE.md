# NightShiftUnlocker 2.2.3 maintenance changelog

## 2.2.3 correctness fixes
- Added an explicit 4 KiB page-boundary check for the 32-byte generated patch signature.
- Rejects signatures that cross a VM page boundary before enabling the Lilu modification.
- Mirrors the Lilu 1.2.0 strict end-of-section search limitation so the plugin does not report a patch as usable when Lilu will never search that final start position.
- Requires the resolved `__TEXT,__text` section type to be `S_REGULAR`.
- Removed FAT64 parsing because Lilu 1.2.0 does not support that format end-to-end in this plugin path.
- Added regression tests for page-boundary, final-section-position and section-type cases.
- Updated all project/KEXT version fields to `2.2.3`.

## Retained from 2.2.2
- Practical minimum OS documented as Sierra 10.12.5 because `OSBundleLibraries` requires KPI 16.6.
- VM-address-to-file-offset translation is section-aware.
- Parser resolves only file-backed `__TEXT,__text`.
- Overflow-safe file-offset calculations.
- Safe load-command boundary parsing using remaining lengths rather than pointer-end arithmetic.
- Dynamic `sizeofcmds` parsing instead of a fixed 8 KiB window.
- Unique-signature validation before enabling the patch.
- No deliberate kernel panics for recoverable plugin failures.
- `BinaryModInfo.count == 0` until all patch-generation checks pass.
- `lmemcpy()` uses `size_t`; logging uses correct 64-bit/`size_t` formats.

## Not changed
- No Mojave+ compatibility claim.
- No Apple Silicon/arm64 support.
- No Lilu API modernization beyond the bundled 1.2.0-era code.
- No changes to the upstream Headers/Library binary dependencies.
