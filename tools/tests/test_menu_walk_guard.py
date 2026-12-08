"""Guards for the debug-only menu walk harness (DEBUG_MENU_WALK, chg006 item 23).

The flag must only ever be set by the ...-menu-walk env, so the main/release image can never contain the harness.
Pure text checks on platformio.ini, the sources and the release workflow: no build, no hardware.
"""

import re
import sys
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))
import test_eez_generated_guard as gen  # noqa: E402
import test_eez_menu_guard as menu_guard  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent.parent
MAIN_ENV = "waveshare-esp32s3-touch-amoled-164"
WALK_ENV = f"{MAIN_ENV}-menu-walk"
FLAG = "DEBUG_MENU_WALK"


def sections_with_flag(ini_text: str) -> list[str]:
    """Names of the [section]s of a platformio.ini text that mention the DEBUG_MENU_WALK flag."""
    found = []
    current = None
    for line in ini_text.splitlines():
        header = re.match(r"\s*\[([^\]]+)\]", line)
        if header:
            current = header.group(1)
            continue
        if current and re.search(rf"-D\s*{FLAG}\b", line):
            found.append(current)
    return found


def test_flag_is_only_in_the_menu_walk_env():
    ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
    assert sections_with_flag(ini) == [f"env:{WALK_ENV}"]


def test_guard_detects_the_flag_in_the_main_env():
    # Negative check on a temp copy: adding the flag to the main env section must be caught
    ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
    broken = ini.replace(f"[env:{MAIN_ENV}]\n", f"[env:{MAIN_ENV}]\nbuild_flags = -D{FLAG}=1\n", 1)
    assert broken != ini
    assert f"env:{MAIN_ENV}" in sections_with_flag(broken)


def test_walk_env_extends_the_main_env_and_sets_only_the_flag():
    ini = (ROOT / "platformio.ini").read_text(encoding="utf-8")
    body = ini.split(f"[env:{WALK_ENV}]", 1)[1].split("\n[", 1)[0]
    assert f"extends = env:{MAIN_ENV}" in body
    assert f"-D{FLAG}=1" in body


def test_flag_is_defined_off_by_default_with_an_error_guard():
    debug_h = (ROOT / "src" / "config" / "debug.h").read_text(encoding="utf-8")
    assert re.search(rf"#ifndef {FLAG}\s+#define {FLAG} 0", debug_h)
    assert re.search(rf"#if {FLAG} &&.*\s+#error", debug_h)


def test_harness_sources_are_compiled_out_unless_the_flag_is_set():
    cpp = (ROOT / "src" / "ui" / "menu_walk_debug.cpp").read_text(encoding="utf-8")
    assert f"#if {FLAG}" in cpp
    assert cpp.rstrip().endswith(f"#endif  // {FLAG}")
    ui_manager = (ROOT / "src" / "ui" / "ui_manager.cpp").read_text(encoding="utf-8")
    assert re.search(rf"#if {FLAG}\s+menu_walk_start\(", ui_manager)


def test_flag_is_not_used_outside_the_harness_files():
    allowed = {
        "src/config/debug.h",
        "src/ui/menu_walk_debug.h",
        "src/ui/menu_walk_debug.cpp",
        "src/ui/ui_manager.cpp",
    }
    offenders = []
    for path in (ROOT / "src").rglob("*"):
        if path.suffix not in {".h", ".cpp", ".hpp", ".c"}:
            continue
        rel = path.relative_to(ROOT).as_posix()
        if rel not in allowed and FLAG in path.read_text(encoding="utf-8", errors="ignore"):
            offenders.append(rel)
    assert offenders == []


def test_release_workflow_does_not_build_the_walk_env():
    workflows = ROOT / ".github" / "workflows"
    if not workflows.exists():
        return
    for wf in workflows.glob("*.yml"):
        text = wf.read_text(encoding="utf-8", errors="ignore")
        assert "menu-walk" not in text, wf.name
        assert FLAG not in text, wf.name


# --------------------------------------------------------------------------- MenuNav and named slots (chg029-M1)

# Rows the walk never taps: Scale tares, WiFi opens the BLE provisioning window, the other three start a tool
WALK_SKIPPED_ROWS = {
    "menu_main_row_scale", "menu_main_row_wifi", "menu_main_row_calibrate", "menu_main_row_autotune",
    "menu_main_row_motor_test",
}
ROW_PAGE = re.compile(r"\{\s*&objects\.(menu_main_row_\w+)\s*,\s*MenuPage::(\w+)")


def _code(path):
    return gen._strip_comments((ROOT / path).read_text(encoding="utf-8"))


def test_walk_has_no_lv_menu_and_reaches_every_page_row_by_named_slot():
    walk = _code("src/ui/menu_walk_debug.cpp")
    assert not re.search(r"\blv_menu_\w+|LV_DEPRECATIONS_IGNORE|get_tabview", walk)
    walked = {row for row, _page in ROW_PAGE.findall(walk)}
    rows = {
        ident
        for ident, (page, node) in menu_guard.project_widgets(gen._project()).items()
        if page == "menu_main" and menu_guard.MAIN_ROW_ID.match(ident) and node["type"] == "LVGLContainerWidget"
    }
    assert rows, "no menu_main_row_* in the project"
    assert walked == rows - WALK_SKIPPED_ROWS
    assert "objects.menu_frame_back_btn" in walk


def test_walk_rows_open_the_pages_the_main_list_opens():
    walk_pairs = set(ROW_PAGE.findall(_code("src/ui/menu_walk_debug.cpp")))
    screen_pairs = set(ROW_PAGE.findall(_code("src/ui/screens/menu_screen.cpp")))
    assert walk_pairs and walk_pairs <= screen_pairs


def test_row_page_pattern_catches_a_wrong_page():
    good = "{&objects.menu_main_row_info, MenuPage::INFO, \"Info\"},"
    bad = "{&objects.menu_main_row_info, MenuPage::DATA, \"Info\"},"
    assert set(ROW_PAGE.findall(good)) != set(ROW_PAGE.findall(bad))


# --------------------------------------------------------------------------- every safe table row is walked (chg029-M2)

# Rows the walk deliberately never drives: the GaggiMate link starts the BLE stack, the TX power drives the radio (M3),
# the board override changes which pins the next boot uses
WALK_SKIPPED_SETTINGS = {
    "ToggleSetting": {"JGBW_LINK"},
    "SliderSetting": {"BLE_TX_POWER"},
    "RadioSetting": {"BOARD_OVERRIDE"},
}


def test_walk_drives_every_table_row_except_the_documented_unsafe_ones():
    walk = _code("src/ui/menu_walk_debug.cpp")
    header = (ROOT / "src" / "system" / "menu_setting_table.h").read_text(encoding="utf-8")
    for enum_name, skipped in WALK_SKIPPED_SETTINGS.items():
        enumerators = set(menu_guard.enum_names(header, enum_name))
        driven = set(re.findall(rf"\b{enum_name}::(\w+)", walk))
        assert skipped <= enumerators, (enum_name, skipped - enumerators)
        assert not (driven & skipped), f"the walk drives a row it must not touch: {driven & skipped}"
        assert enumerators - skipped <= driven, f"{enum_name}: the walk misses {sorted(enumerators - skipped - driven)}"
