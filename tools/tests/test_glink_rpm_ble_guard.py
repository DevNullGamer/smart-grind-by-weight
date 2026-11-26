"""Text guard (chg026 step 3): the rpm store, profile controller and NVS are reached only on the UI task.
Nothing in src/bluetooth/ may call into grind_rpm, ProfileController, UiSettings or Preferences for rpm."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BT = ROOT / "src/bluetooth"
FORBIDDEN = re.compile(
    r"grind_rpm|GrindRpm|ProfileController|profile_controller|UiSettings|ui_settings|Preferences|"
    r"nvs_|kGrindRpm|put_int|get_int"
)


def _code(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


# Files named like these are the link code proper; the rpm store may not appear in them at all. The neutral ble_*
# modules (chg006 step 4) and the jgbw_* layer count as link code, so a rename cannot silently drop a file from the check.
LINK_PREFIXES = ("glink_", "ble_", "jgbw_")
LINK_FILES = ("manager.cpp", "manager.h")


def test_bluetooth_sources_do_not_reach_rpm_storage():
    files = sorted(BT.glob("*.cpp")) + sorted(BT.glob("*.h"))
    assert files
    link_files = 0
    code_lines = 0
    rpm_lines = 0
    for path in files:
        code = _code(path.read_text(encoding="utf-8"))
        hits = FORBIDDEN.findall(code)
        code_lines += sum(1 for line in code.splitlines() if line.strip())
        # lines mentioning rpm must not carry any forbidden call either
        for line in code.splitlines():
            if re.search(r"rpm", line, re.I):
                rpm_lines += 1
                assert not FORBIDDEN.search(line), f"{path.name}: {line.strip()}"
        if path.name in LINK_FILES or path.name.startswith(LINK_PREFIXES):
            link_files += 1
            assert not [h for h in hits if h in ("grind_rpm", "GrindRpm", "kGrindRpm")], f"{path.name}: {hits}"
    # a guard that scans nothing must fail, not pass
    assert link_files >= 20, link_files
    assert code_lines > 1000, code_lines
    assert rpm_lines > 0
    assert (BT / "ble_vocab.h") in files and (BT / "ble_frame.h") in files
