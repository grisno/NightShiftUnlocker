NightShiftUnlocker 2.2.2 maintenance update
===========================================

### Introduction
A maintained legacy update of NightShiftUnlocker, a Lilu plugin that dynamically unlocks Night Shift on unsupported Intel Macs without permanently modifying the CoreBrightness binary.

### Supported legacy range
This maintenance branch targets **macOS Sierra 10.12.5 through macOS High Sierra 10.13.x** with the bundled/targeted **Lilu 1.2.0-era API**.

Night Shift itself appeared in macOS 10.12.4, but this project declares Apple KPI dependencies at version `16.6`. Those dependencies make **10.12.5 the practical minimum for this build**. The project intentionally keeps `KernelVersion::HighSierra` as its maximum supported kernel version.

This is **not** a Mojave-or-newer port and it remains **x86_64 only**.

### Version 2.2.2 maintenance fixes
- Unifies `CFBundleShortVersionString`, `CFBundleVersion`, `CURRENT_PROJECT_VERSION` and `MODULE_VERSION` at `2.2.2`.
- Recoverable failures no longer deliberately call `panic()`.
- Keeps the binary modification disabled until patch generation and validation complete successfully.
- Uses the local kernel-safe `lmemcpy()` implementation and a `size_t` loop index.
- Corrects `IOLog()` formatting for `size_t` and 64-bit addresses.
- Hardens vnode/VFS/allocation error handling.
- Replaces hard-coded process path lengths with `sizeof(path) - 1`.
- Resolves the x86_64 slice in thin, classic FAT and—when supported by the SDK—FAT64 Mach-O images.
- Resolves the symbol specifically inside `__TEXT,__text` instead of treating a virtual address as a raw file offset.
- Reads the Mach-O load-command table using the declared `sizeofcmds` rather than relying on a fixed 8 KiB parser window.
- Validates every load-command and section boundary before dereferencing it.
- Uses overflow-checked 64-bit file-offset arithmetic.
- Requires the full 32-byte patch signature window to remain inside file-backed `__TEXT,__text`.
- Verifies that the generated 32-byte signature occurs **exactly once** in `__TEXT,__text` before enabling the Lilu patch.
- Keeps failures fail-safe: zero or multiple matches disable the patch instead of risking a wrong patch.

### Build
The repository still requires the original macOS/Xcode KEXT toolchain and the Lilu-era headers/static library already present in the upstream project.

The source in this update has been syntax-checked on Linux against a lightweight compatibility stub with Clang C++14 and strict warnings. That is useful for catching C++ syntax/regression errors, but it is **not a substitute for a real KEXT build with Apple's SDK and the bundled Lilu 1.2.0-era dependencies**.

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
