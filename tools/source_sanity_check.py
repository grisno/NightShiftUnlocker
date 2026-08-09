#!/usr/bin/env python3
from pathlib import Path
import plistlib
import re
import sys

root = Path(__file__).resolve().parents[1]
src = (root / "NightShiftUnlocker" / "kern_start.cpp").read_text(encoding="utf-8")
pbx = (root / "NightShiftUnlocker.xcodeproj" / "project.pbxproj").read_text(encoding="utf-8")
readme = (root / "README.md").read_text(encoding="utf-8")
with (root / "NightShiftUnlocker" / "Info.plist").open("rb") as fh:
    plist = plistlib.load(fh)

raw_memcpy = re.search(r"(?<!l)memcpy\s*\(", src) is not None
checks = [
    ("bundle short version 2.2.2", plist.get("CFBundleShortVersionString") == "2.2.2"),
    ("bundle version 2.2.2", plist.get("CFBundleVersion") == "2.2.2"),
    ("Lilu dependency remains 1.2.0", plist.get("OSBundleLibraries", {}).get("as.vit9696.Lilu") == "1.2.0"),
    ("KPI dependency floor remains 16.6", all(v == "16.6" for k, v in plist.get("OSBundleLibraries", {}).items() if k.startswith("com.apple.kpi."))),
    ("two target MODULE_VERSION settings are 2.2.2", pbx.count("MODULE_VERSION = 2.2.2;") == 2),
    ("two target CURRENT_PROJECT_VERSION settings are 2.2.2", pbx.count("CURRENT_PROJECT_VERSION = 2.2.2;") == 2),
    ("no deliberate panic calls", "panic(" not in src),
    ("no raw memcpy calls", not raw_memcpy),
    ("size_t logging is present", "%zu" in src),
    ("64-bit address logging is present", "%llX" in src),
    ("safe 64-bit addition helper is used", "safeAddU64" in src),
    ("parser resolves __TEXT,__text", '"__TEXT"' in src and '"__text"' in src and "resolveTextLocation" in src),
    ("zero-fill section is rejected", "S_ZEROFILL" in src),
    ("dynamic sizeofcmds parser is used", "commandsSize32 = header->sizeofcmds" in src),
    ("unique signature validation is required", "countPatternOccurrences" in src and "occurrences != 1" in src),
    ("patch remains fail-safe until validation", "modAA.count = 0;" in src and "modAA.count = numModsAA;" in src),
    ("FAT64 support is conditional", "FAT_MAGIC_64" in src and "fat_arch_64" in src),
    ("High Sierra ceiling is preserved", "KernelVersion::HighSierra" in src),
    ("documented practical minimum is Sierra 10.12.5", "10.12.5" in readme),
]

failed = False
for name, ok in checks:
    print(f"[{'PASS' if ok else 'FAIL'}] {name}")
    failed |= not ok

sys.exit(1 if failed else 0)
