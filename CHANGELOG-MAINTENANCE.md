# NightShiftUnlocker 2.2.2 maintenance changelog

## Correctness
- Fixed project/KEXT version mismatch (`1.0` vs `2.2.1`).
- Practical minimum OS documented as Sierra 10.12.5 because `OSBundleLibraries` requires KPI 16.6.
- Replaced VM-address-as-file-offset assumption with section-aware Mach-O translation.
- Parser now resolves only `__TEXT,__text` and validates the complete 32-byte patch window.
- Added overflow-safe file-offset calculations.
- Removed unsafe pointer-end arithmetic from load-command parsing.
- Removed fixed 8 KiB load-command parsing dependency.
- Added classic FAT and conditional FAT64 x86_64 slice handling.
- Added unique-signature validation before enabling the patch.

## Safety / fail-safe behaviour
- Removed deliberate kernel panics for recoverable plugin failures.
- Keeps `BinaryModInfo.count == 0` until all patch-generation checks pass.
- Malformed Mach-O metadata, failed reads, missing symbols and non-unique signatures disable the plugin patch cleanly.

## Build hygiene
- `memcpy()` workaround replaced by direct `lmemcpy()` use.
- `lmemcpy()` loop index corrected to `size_t`.
- 64-bit and `size_t` log format specifiers corrected.
- Version is consistently `2.2.2` in Info.plist and both target build configurations.

## Not changed
- No Mojave+ compatibility claim.
- No Apple Silicon/arm64 support.
- No Lilu API modernization beyond the bundled 1.2.0-era code.
- No changes to the upstream Headers/Library binary dependencies.
