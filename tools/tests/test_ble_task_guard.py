"""Text guard: the jaapp-gbw and neutral link code on the Bluetooth side never touches LVGL, UI, controllers or Preferences.
The manager-side rules (stop, dispatch, no UI access) are pinned by test_jgbw_ble_guard.py."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BT = ROOT / "src/bluetooth"
LINK_FILES = ["ble_screen", "ble_vocab", "ble_frame", "ble_json", "ble_disconnect", "ble_tx_power", "ble_lead_in",
              "ble_forced_mode", "ble_result", "jgbw_messages", "jgbw_decide", "jgbw_session", "jgbw_mailbox",
              "jgbw_snapshot", "jgbw_gate"]
HEADER_ONLY = {"ble_forced_mode"}  # no .cpp of their own
FORBIDDEN = re.compile(
    r"lvgl|\blv_\w+|\.\./ui/|ui_manager|UIManager|ui_settings|UiSettings|Preferences|"
    r"ProfileController|profile_controller|GrindController|grind_controller|portal_ui_controller|jgbw_controller"
)


def _code(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def test_link_files_have_no_ui_or_storage_access():
    scanned = 0
    code_lines = 0
    for name in LINK_FILES:
        for ext in ("h", "cpp"):
            path = BT / f"{name}.{ext}"
            if not path.exists():
                assert name in HEADER_ONLY and ext == "cpp", f"{path.name} is missing"  # a rename must update this list
                continue
            code = _code(path.read_text(encoding="utf-8"))
            hits = FORBIDDEN.findall(code)
            assert not hits, f"{name}.{ext}: {hits}"
            scanned += 1
            code_lines += sum(1 for line in code.splitlines() if line.strip())
    # a guard that scans nothing must fail, not pass
    assert scanned == 2 * len(LINK_FILES) - len(HEADER_ONLY), scanned  # every listed file, header and source
    assert code_lines > 500, code_lines
