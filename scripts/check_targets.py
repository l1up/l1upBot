#!/usr/bin/env python3
"""Checks that the per-version targets in targets/ haven't drifted apart.

Every GD version has its own mod.json (Geode needs one per version), but apart from the
Geode and GD versions they must be the same: settings, dependencies, id and version.
Run it after editing any mod.json:  python3 scripts/check_targets.py
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TARGETS = ROOT / "targets"
PER_VERSION_KEYS = {"geode", "gd"}
GEODE_MAJOR = {"2.2081": "5", "2.2091": "6"}

errors = []
mods = {}

for folder in sorted(p for p in TARGETS.iterdir() if p.is_dir()):
    mod_path = folder / "mod.json"
    if not mod_path.exists():
        errors.append(f"{folder.name}: no mod.json")
        continue
    mods[folder.name] = json.loads(mod_path.read_text(encoding="utf-8"))

if len(mods) < 2:
    errors.append("expected at least two targets")

for name, mod in mods.items():
    gd = mod.get("gd", {})
    if not gd or any(v != name for v in gd.values()):
        errors.append(f"{name}: every 'gd' entry must be {name}, found {gd}")

    geode = mod.get("geode", "")
    expected = GEODE_MAJOR.get(name)
    if expected and not geode.lstrip("v").startswith(expected + "."):
        errors.append(f"{name}: 'geode' is {geode}, but GD {name} uses Geode {expected}.x")

    # sprites are listed relative to the folder with the mod.json
    for sprite in mod.get("resources", {}).get("sprites", []):
        if not any((TARGETS / name).glob(sprite)):
            errors.append(f"{name}: sprite '{sprite}' matches no file")

    workflow = ROOT / ".github" / "workflows" / f"build-{name}.yml"
    if not workflow.exists():
        errors.append(f"{name}: missing {workflow.relative_to(ROOT)}")
    else:
        found = re.search(r"^\s*sdk:\s*(\S+)", workflow.read_text(encoding="utf-8"), re.M)
        if not found or found.group(1).lstrip("v") != geode.lstrip("v"):
            errors.append(
                f"{name}: {workflow.name} builds with sdk {found.group(1) if found else '(none)'}, "
                f"but mod.json says geode {geode}"
            )

names = list(mods)
if names:
    first = names[0]
    base = {k: v for k, v in mods[first].items() if k not in PER_VERSION_KEYS}
    for other in names[1:]:
        rest = {k: v for k, v in mods[other].items() if k not in PER_VERSION_KEYS}
        for key in sorted(set(base) | set(rest)):
            if base.get(key) != rest.get(key):
                errors.append(f"'{key}' is different in targets/{first}/mod.json and targets/{other}/mod.json")

if errors:
    print("Targets are out of sync:")
    for e in errors:
        print("  -", e)
    sys.exit(1)

print(f"OK: {', '.join(names)} only differ in {', '.join(sorted(PER_VERSION_KEYS))}")
