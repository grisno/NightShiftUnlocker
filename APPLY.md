# Apply NightShiftUnlocker 2.2.3

Extract this archive over the root of the existing `grisno/NightShiftUnlocker` repository.

The overlay replaces:

- `NightShiftUnlocker/kern_start.cpp`
- `NightShiftUnlocker/Info.plist`
- `NightShiftUnlocker.xcodeproj/project.pbxproj`
- `README.md`

It adds maintenance notes and validation tools, but does not replace the original Lilu headers, static library, workspace or license.

After extraction, run:

```bash
python3 tools/source_sanity_check.py
python3 tests/test_reference_logic.py
```

A real release build still needs macOS/Xcode and the legacy KEXT SDK/toolchain.
