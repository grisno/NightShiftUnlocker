# Apply NightShiftUnlocker 2.2.4

Extract this archive over the root of the existing `grisno/NightShiftUnlocker` repository.

The overlay replaces:

- `NightShiftUnlocker/kern_start.cpp`
- `NightShiftUnlocker/Info.plist`
- `NightShiftUnlocker.xcodeproj/project.pbxproj`
- `README.md`

It adds maintenance notes, reference-model tests and reproducible host-side syntax-check tooling, but does not replace the original Lilu headers, static library, workspace or license.

After extraction, run:

```bash
python3 tools/source_sanity_check.py
python3 tests/test_reference_logic.py
bash tools/compile_sanity.sh
```

A real release build still needs macOS/Xcode and the legacy KEXT SDK/toolchain.
