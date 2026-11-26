"""Text guard (chg020 step 6a): GLink code on the BLE side never touches LVGL, UI, controllers or Preferences,
and (since step 6b) grindControl / grindResult are dispatched: stop on the BLE task, start through the mailbox,
result get from the snapshot."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BT = ROOT / "src/bluetooth"
GLINK_FILES = ["glink_gate", "glink_mailbox", "ble_screen", "glink_snapshot", "ble_vocab", "ble_frame", "ble_json",
               "ble_disconnect", "ble_lead_in", "ble_forced_mode", "ble_result",
               "jgbw_messages", "jgbw_decide", "jgbw_session", "jgbw_mailbox", "jgbw_snapshot", "jgbw_gate"]
HEADER_ONLY = {"ble_forced_mode"}  # no .cpp of their own
FORBIDDEN = re.compile(
    r"lvgl|\blv_\w+|\.\./ui/|ui_manager|UIManager|ui_settings|UiSettings|Preferences|"
    r"ProfileController|profile_controller|GrindController|grind_controller|portal_ui_controller|glink_controller|jgbw_controller"
)


def _code(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def test_new_glink_files_have_no_ui_or_storage_access():
    scanned = 0
    code_lines = 0
    for name in GLINK_FILES:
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
    assert scanned == 2 * len(GLINK_FILES) - len(HEADER_ONLY), scanned  # every listed file, header and source
    assert code_lines > 500, code_lines


def test_manager_glink_code_has_no_ui_or_storage_access():
    code = _code((BT / "manager.cpp").read_text(encoding="utf-8"))
    for pat in (r"lvgl", r"\blv_\w+", r"\.\./ui/", r"ui_manager", r"UIManager", r"ProfileController",
                r"UiSettings", r"glink_controller"):
        assert not re.search(pat, code), pat
    for line in code.splitlines():
        if re.search(r"glink|Glink|GLink", line):
            assert not re.search(r"Preferences|grind_controller|GrindController", line), line


def test_grind_control_and_result_are_dispatched_since_6b():
    code = _code((BT / "manager.cpp").read_text(encoding="utf-8"))
    # stop runs on this task (portal_stop_now only, nothing else of the grind side) ...
    assert "GlinkObject::GRIND_CONTROL && request.op == GlinkOp::STOP" in code
    assert code.count("portal_stop_now()") == 2  # the GLink stop and the jaapp-gbw stop (test_jgbw_ble_guard.py)
    # ... grindResult get is served from the snapshot, start goes through the mailbox like select and update
    assert "GlinkObject::GRIND_RESULT" in code and "glink_serve_result_get(" in code
    assert code.count("glink_command_gate.submit(request)") == 1  # the final branch: profile select/update and start
