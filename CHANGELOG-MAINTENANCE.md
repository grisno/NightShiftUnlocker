# NightShiftUnlocker 2.2.4 maintenance changelog

## 2.2.4 end-to-end Lilu 1.2.0 fixes
- Restricted classic universal-binary handling to `FAT_CIGAM`, matching the format path actually handled by Lilu 1.2.0 `UserPatcher::findSectionBounds()`.
- `FAT_MAGIC` is now rejected instead of producing a false "patch enabled" state that the later Lilu user patcher cannot consume.
- Signature uniqueness scanning now mirrors Lilu 1.2.0's strict `start < end` range exactly; the final section start that Lilu never searches is no longer counted as a duplicate.
- Added VM bounds validation for `__TEXT,__text` against its segment.
- Added VM/file mapping coherence validation between section and segment offsets.
- Added full 4 KiB page validation for the exact page Lilu snapshots from the file before registering a patch reference.
- Full-page validation correctly allows a Lilu page to begin before `__text` when that page is still inside and file-backed by `__TEXT`.
- Load-command parsing now mirrors the public `MachInfo::HeaderSize` ceiling used by Lilu 1.2.0 symbol resolution instead of advertising a larger parser window.
- Expanded reference-model coverage from 13 to 20 tests.
- Added a reproducible host-side Clang syntax check with lightweight compatibility stubs inside `tools/compile_stubs`.
- Updated all project/KEXT version fields to `2.2.4`.

## Retained from 2.2.3
- 32-byte signature must not cross a 4 KiB page boundary.
- Lilu final-section-start limitation is enforced for the target symbol.
- `__TEXT,__text` must be `S_REGULAR`.
- FAT64 is rejected.
- Practical minimum OS remains Sierra 10.12.5 because `OSBundleLibraries` requires KPI 16.6.
- VM-address-to-file-offset translation is section-aware and overflow-checked.
- No deliberate kernel panics for recoverable plugin failures.
- `BinaryModInfo.count == 0` until all patch-generation checks pass.
- `lmemcpy()` uses `size_t`; logging uses correct 64-bit/`size_t` formats.

## Not changed
- No Mojave+ compatibility claim.
- No Apple Silicon/arm64 support.
- No Lilu API modernization beyond the bundled 1.2.0-era code.
- No changes to the upstream Headers/Library binary dependencies.
