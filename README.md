NightShiftUnlocker 2.2.3 maintenance update
===========================================

### Introduction
A maintained legacy update of NightShiftUnlocker, a Lilu plugin that dynamically unlocks Night Shift on unsupported Intel Macs without permanently modifying the CoreBrightness binary.

### Supported legacy range
This maintenance branch targets **macOS Sierra 10.12.5 through macOS High Sierra 10.13.x** with the bundled/targeted **Lilu 1.2.0-era API**.

Night Shift itself appeared in macOS 10.12.4, but this project declares Apple KPI dependencies at version `16.6`. Those dependencies make **10.12.5 the practical minimum for this build**. The project intentionally keeps `KernelVersion::HighSierra` as its maximum supported kernel version.

This is **not** a Mojave-or-newer port and it remains **x86_64 only**.

### Version 2.2.3 maintenance fixes
- Unifies `CFBundleShortVersionString`, `CFBundleVersion`, `CURRENT_PROJECT_VERSION` and `MODULE_VERSION` at `2.2.3`.
- Keeps recoverable failures fail-safe instead of deliberately calling `panic()`.
- Keeps the binary modification disabled until patch generation and validation complete successfully.
- Uses the local kernel-safe `lmemcpy()` implementation and a `size_t` loop index.
- Corrects `IOLog()` formatting for `size_t` and 64-bit addresses.
- Hardens vnode/VFS/allocation error handling.
- Replaces hard-coded process path lengths with `sizeof(path) - 1`.
- Supports the x86_64 slice in thin and classic FAT Mach-O images. FAT64 is intentionally rejected because the bundled Lilu 1.2.0 path does not support it end-to-end.
- Resolves the symbol specifically inside `__TEXT,__text` instead of treating a virtual address as a raw file offset.
- Requires `__TEXT,__text` to be an `S_REGULAR` file-backed section.
- Reads the Mach-O load-command table using the declared `sizeofcmds` rather than relying on a fixed parser window.
- Validates every load-command and section boundary before dereferencing it.
- Uses overflow-checked 64-bit file-offset arithmetic.
- Requires the complete 32-byte patch signature to stay inside one 4 KiB x86_64 page, matching Lilu 1.2.0's page-oriented patching path.
- Rejects a signature placed at the exact final legal start of `__text`, because Lilu 1.2.0's strict search loop does not inspect that final position.
- Verifies that the generated 32-byte signature occurs **exactly once** in `__TEXT,__text` before enabling the Lilu patch.
- Keeps failures fail-safe: unsupported layouts, zero matches or multiple matches disable the patch instead of risking a wrong patch.

### Validation included
Run:

```bash
python3 tools/source_sanity_check.py
python3 tests/test_reference_logic.py
```

The reference-model tests cover overflow, classic FAT offsets, section bounds, `S_REGULAR`, pattern uniqueness, chunk-boundary scanning, Lilu's final-section-position limitation and 4 KiB page crossing.

### Build
The repository still requires the original macOS/Xcode KEXT toolchain and the Lilu-era headers/static library already present in the upstream project.

A host-side Clang syntax check with compatibility stubs can catch C++ regressions, but it is **not a substitute for a real KEXT build with Apple's SDK and the bundled Lilu 1.2.0-era dependencies**.

Recommended final validation on macOS:

```text
Xcode 8.3.x / compatible legacy SDK
        +
project bundled Lilu-era Headers/Library
        ↓
Debug build
        ↓
Release build
        ↓
kext dependency/load validation
        ↓
test on Sierra 10.12.5+ / High Sierra 10.13.x
```

### Applying this package
This ZIP is an overlay for `grisno/NightShiftUnlocker` master. Extract it at the repository root and replace the files with the same paths.

Files intentionally changed:

```text
NightShiftUnlocker/kern_start.cpp
NightShiftUnlocker/Info.plist
NightShiftUnlocker.xcodeproj/project.pbxproj
README.md
```

The existing `NightShiftUnlocker/Headers`, `NightShiftUnlocker/Library`, Xcode workspace and license remain unchanged.

### Original credits
NightShiftUnlocker was originally created by FireWolf and uses Lilu by vit9696. The original project is BSD 3-Clause licensed.
