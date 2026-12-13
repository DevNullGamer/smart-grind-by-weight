"""Guards for the EEZ screen demo (DEBUG_EEZ_SCREEN_DEMO, chg029 step 0C).

The demo env lets the user step through every screen on the real grinder, so it must never be able to start the motor,
a grind, Auto-Tune, a Motor Test, a calibration write, an update, or write NVS, and it must never reach the main env or
a release. Pure text checks on platformio.ini, the sources and the workflows: no build, no hardware.

Rules:
 1. the flag is set only by the ...-eez-demo env, which extends the main env and sets nothing else; the old pilot env
    and the DEBUG_OTA_FAILED_SCREEN_DEMO flag are gone
 2. debug.h defaults the flag to 0 and `#error`s against the other debug flags in both directions
 3. the demo body is compiled out unless the flag is set; the hooks in the UI sources are all under the flag
 4. the flag appears only in the allowlisted files
 5. no workflow builds the demo env
 6. the demo code makes only allowlisted member calls and free calls (receiver + method); additionally no method name
    derived from the motor / grind / settings / network / UI-controller headers is called, except the one safety call
 7. mutation tests for the checks
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
MAIN_ENV = "waveshare-esp32s3-touch-amoled-164"
DEMO_ENV = f"{MAIN_ENV}-eez-demo"
FLAG = "DEBUG_EEZ_SCREEN_DEMO"
OLD_FLAG = "DEBUG_OTA_FAILED_SCREEN_DEMO"
OLD_ENV_SUFFIX = "eez-pilot"
DEMO_CPP = ROOT / "src" / "ui" / "eez_demo.cpp"

FLAG_FILES = {
    "src/config/debug.h",
    "src/ui/eez_demo.h",
    "src/ui/eez_demo.cpp",
    "src/ui/ui_manager.h",
    "src/ui/ui_manager.cpp",
    "src/ui/screens/menu_screen.h",
    "src/ui/screens/menu_screen.cpp",
    "src/ui/screens/menu_screen_settings.cpp",
    "src/ui/screens/menu_screen_wifi.cpp",
    "src/ui/screens/menu_widgets.cpp",
}

# Member calls the demo may make: receiver (last name before . or ->) -> method names
ALLOWED_MEMBER_CALLS = {
    "ui": {"switch_to_state", "show_confirmation", "show_motor_disabled_notice", "show_start_blocked_notice",
           "show_calibration_failed_notice", "get_ota_data_export_controller", "get_hardware_manager", "menu_tab_index"},
    "u": {"show_confirmation", "show_motor_disabled_notice", "show_start_blocked_notice",
          "show_calibration_failed_notice", "get_ota_data_export_controller", "switch_to_state"},
    "ui_": set(),  # only its screens, see ALLOWED_RECEIVER_SUFFIX
    "blocking": {"show", "show_with_stop", "hide"},
    "getInstance": {"hide"},  # BlockingOperationOverlay::getInstance().hide()
    "ESP": {"getFreeHeap"},
    "failed": {"set_failure_info"},
    "get_ota_data_export_controller": {"set_failure_info"},
    "get_hardware_manager": {"get_weight_sensor", "get_grinder"},
    "hardware": {"get_grinder"},
    "grinder": {"lock_out"},
    "Serial": {"printf", "println", "available", "read"},
    "scenarios": {"apply"},
}
# Screens (display API only): any method of a receiver ending in this
ALLOWED_RECEIVER_SUFFIX = "_screen"

# Free functions the demo may call besides its own helpers: these prefixes / names
ALLOWED_FREE_CALLS = {"lv_obj_add_state", "lv_color_hex", "lv_timer_create", "millis", "digitalRead", "pinMode",
                      "snprintf", "sizeof", "static_cast", "tick", "table", "announce", "go_to", "next", "back", "list",
                      "help", "poll_button", "poll_serial", "start", "eez_demo_start", "getInstance", "for", "if",
                      "switch", "while", "return",
                      # chg029 batch 5 rebuild loop: read-only heap counters, a layout pass, the loop's two lambdas
                      "heap_caps_get_free_size", "heap_caps_get_largest_free_block", "lv_obj_update_layout",
                      "log_heap", "rebuild_once"}

# (receiver, name) pairs that are derived-forbidden names but intended: lock_out is the safety call;
# set_failure_info only sets the text of the Update Failed screen; the blocking overlay is a display (its STOP
# button gets a null callback)
DERIVED_EXCEPTIONS = {("grinder", "lock_out"), ("failed", "set_failure_info"),
                      ("get_ota_data_export_controller", "set_failure_info"), ("blocking", "show"),
                      ("blocking", "show_with_stop"), ("blocking", "hide"), ("getInstance", "hide")}

# Headers whose methods are never to be called by the demo (motor, grind, calibration, settings, NVS, network, UI controllers)
FORBIDDEN_CLASS_SOURCES = [
    ("Grinder", "src/hardware/grinder.h"),
    ("GrindController", "src/controllers/grind_controller.h"),
    ("AutoTuneController", "src/controllers/autotune_controller.h"),
    ("ProfileController", "src/controllers/profile_controller.h"),
    ("WeightSensor", "src/hardware/WeightSensor.h"),
    ("UiSettings", "src/system/ui_settings.h"),
    ("StatisticsManager", "src/system/statistics_manager.h"),
    ("NvsSettingsStore", "src/system/nvs_settings_store.h"),
    ("BluetoothManager", "src/bluetooth/manager.h"),
    ("WiFiManager", "src/network/wifi_manager.h"),
    ("UpdateServer", "src/network/update_server.h"),
    ("UpdatePull", "src/network/update_pull.h"),
]
FORBIDDEN_TEXT_TOKENS = ["Preferences", "nvs_", "ui_settings", "nvs_settings_store", "LittleFS", "esp_restart",
                         "digitalWrite", "analogWrite", "ledcWrite", "rmt_", "WiFi.", "esp_ble", "ota_start",
                         "set_layout", "start_grind", "start_pulse"]
CPP_KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof", "static_cast", "reinterpret_cast", "const_cast",
                "catch", "defined", "operator", "alignof", "decltype", "new", "delete", "template", "typename", "void"}


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="ignore")


def strip_comments_and_strings(text: str) -> str:
    """Code without comments; the content of string and char literals is blanked (quotes stay)."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        two = text[i:i + 2]
        c = text[i]
        if two == "//":
            while i < n and text[i] != "\n":
                i += 1
        elif two == "/*":
            end = text.find("*/", i + 2)
            i = n if end < 0 else end + 2
        elif c in "\"'":
            quote = c
            out.append(quote)
            i += 1
            while i < n and text[i] != quote:
                i += 2 if text[i] == "\\" else 1
            out.append(quote)
            i += 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def sections_with_flag(ini_text: str, flag: str = FLAG) -> list[str]:
    found = []
    current = None
    for line in ini_text.splitlines():
        header = re.match(r"\s*\[([^\]]+)\]", line)
        if header:
            current = header.group(1)
            continue
        if current and re.search(rf"-D\s*{flag}\b", line):
            found.append(current)
    return found


def class_body(text: str, name: str) -> str:
    match = re.search(rf"\b(?:class|struct)\s+{name}\b[^;{{]*\{{", text)
    if not match:
        return ""
    depth = 1
    i = match.end()
    while i < len(text) and depth:
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        i += 1
    return text[match.end():i]


def method_names(body: str) -> set[str]:
    """Over-approximation: every identifier directly followed by '(' in a class body, minus keywords."""
    body = strip_comments_and_strings(body)
    return {m for m in re.findall(r"\b([A-Za-z_]\w*)\s*\(", body) if m not in CPP_KEYWORDS}


def forbidden_method_names() -> set[str]:
    names: set[str] = set()
    for cls, rel in FORBIDDEN_CLASS_SOURCES:
        body = class_body(read(rel), cls)
        assert body, f"class {cls} not found in {rel}"
        names |= method_names(body)
    for header in (ROOT / "src" / "ui" / "controllers").glob("*.h"):
        text = read(header.relative_to(ROOT).as_posix())
        for cls in re.findall(r"\bclass\s+(\w+UIController|\w+Controller)\b\s*(?:final\s*)?[:{]", text):
            names |= method_names(class_body(text, cls))
    # Names the screens also have (show, hide, update_progress, ...) are display API: they are only allowed on screen
    # receivers, which the receiver check enforces
    return names


def screen_method_names() -> set[str]:
    names: set[str] = set()
    for header in (ROOT / "src" / "ui" / "screens").glob("*.h"):
        text = read(header.relative_to(ROOT).as_posix())
        for cls in re.findall(r"\bclass\s+(\w+)\b\s*(?:final\s*)?[:{]", text):
            names |= method_names(class_body(text, cls))
    return names


def screen_persisting_methods() -> set[str]:
    """Names of screen methods whose body writes settings (Preferences put*, ui_settings.set_*, the NVS facade):
    display code must not call them from the demo, even though screens are otherwise allowed receivers."""
    names: set[str] = set()
    pattern = re.compile(r"(?:->|\.)\s*put[A-Z]\w*\s*\(|\bPreferences\b|ui_settings\s*\.\s*set_|nvs_settings_store")
    for source in (ROOT / "src" / "ui" / "screens").glob("*.cpp"):
        code = strip_comments_and_strings(source.read_text(encoding="utf-8", errors="ignore"))
        for m in re.finditer(r"\b\w+::(\w+)\s*\([^;{}]*\)\s*(?:const\s*)?(?:override\s*)?\{", code):
            depth = 1
            i = m.end()
            while i < len(code) and depth:
                depth += {"{": 1, "}": -1}.get(code[i], 0)
                i += 1
            if pattern.search(code[m.end():i]):
                names.add(m.group(1))
    return names


def member_calls(code: str) -> list[tuple[str, str]]:
    """(receiver, method) of every `recv.method(` / `recv->method(` in already stripped code."""
    calls = []
    for m in re.finditer(r"(?:\.|->)\s*([A-Za-z_]\w*)\s*\(", code):
        before = code[:m.start()].rstrip()
        r = re.search(r"([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*(?:\(\s*\))?\s*$", before)
        calls.append((r.group(1) if r else "", m.group(1)))
    return calls


def free_calls(code: str) -> set[str]:
    """Names called without a receiver (not after . -> or ::), excluding declarations of EezDemo's own members."""
    names = set()
    for m in re.finditer(r"(?<![\w.>:~])([A-Za-z_]\w*)\s*\(", code):
        names.add(m.group(1))
    return names


def member_call_violations(code: str, persisting: set[str] | None = None) -> list[str]:
    persisting = screen_persisting_methods() if persisting is None else persisting
    bad = []
    for receiver, name in member_calls(code):
        if receiver.endswith(ALLOWED_RECEIVER_SUFFIX) and name not in persisting:
            continue
        if name in ALLOWED_MEMBER_CALLS.get(receiver, set()):
            continue
        bad.append(f"{receiver}.{name}")
    return bad


def derived_violations(code: str, forbidden: set[str], screens: set[str]) -> list[str]:
    bad = []
    for receiver, name in member_calls(code):
        if (receiver, name) in DERIVED_EXCEPTIONS:
            continue
        if name in forbidden and not (receiver.endswith(ALLOWED_RECEIVER_SUFFIX) and name in screens):
            bad.append(f"{receiver}.{name}")
    return bad


def ui_calls_in_demo(code: str) -> list[str]:
    """Free calls that are neither allowlisted helpers nor members of EezDemo's own definitions."""
    own = set(re.findall(r"\bEezDemo::(\w+)\s*\(", code)) | set(re.findall(r"\bvoid\s+(\w+)\s*\(", code)) | \
        set(re.findall(r"\bconst\s+EezDemo::Scenario\*\s+EezDemo::(\w+)", code))
    own |= {"ready", "edit", "grind", "purge", "ota", "overlay", "calibration", "autotune_console", "menu",
            "clean_slate", "apply"}
    return sorted(n for n in free_calls(code) if n not in ALLOWED_FREE_CALLS and n not in own and n not in CPP_KEYWORDS)


# --- 1. env and flag -------------------------------------------------------------------------------------------------

def test_flag_is_only_in_the_demo_env():
    ini = read("platformio.ini")
    assert sections_with_flag(ini) == [f"env:{DEMO_ENV}"]


def test_demo_env_extends_main_env_and_sets_only_the_flag():
    ini = read("platformio.ini")
    body = ini.split(f"[env:{DEMO_ENV}]", 1)[1].split("\n[", 1)[0]
    assert f"extends = env:{MAIN_ENV}" in body
    assert f"-D{FLAG}=1" in body
    defines = re.findall(r"-D\s*(\w+)", body)
    assert defines == [FLAG], defines  # in particular no DEADMAN, no MOCK, no WIFI_DEV flag


def test_pilot_env_and_flag_are_gone():
    ini = read("platformio.ini")
    assert OLD_ENV_SUFFIX not in ini
    paths = [p for base in ("src", "docs", ".github", "include") for p in (ROOT / base).rglob("*")]
    paths += list((ROOT / "tools").glob("*.py")) + list((ROOT / "tools" / "tests").glob("*.py"))
    paths += [ROOT / "CLAUDE.md"]
    offenders = []
    for path in paths:
        if not path.is_file() or path.suffix in {".bin", ".png", ".jpg", ".gz", ".pyc"}:
            continue
        if path.name == Path(__file__).name:
            continue
        text = path.read_text(encoding="utf-8", errors="ignore")
        if OLD_FLAG in text or f"-{OLD_ENV_SUFFIX}" in text:
            offenders.append(path.relative_to(ROOT).as_posix())
    assert offenders == []


def test_guard_detects_the_flag_in_the_main_env():
    ini = read("platformio.ini")
    broken = ini.replace(f"[env:{MAIN_ENV}]\n", f"[env:{MAIN_ENV}]\nbuild_flags = -D{FLAG}=1\n", 1)
    assert broken != ini
    assert f"env:{MAIN_ENV}" in sections_with_flag(broken)


# --- 2. debug.h ------------------------------------------------------------------------------------------------------

def test_flag_defaults_to_zero_with_error_guards_both_ways():
    debug_h = read("src/config/debug.h")
    assert re.search(rf"#ifndef {FLAG}\s+#define {FLAG} 0", debug_h)
    demo_err = re.search(rf"#if {FLAG} &&(.*)\s+#error", debug_h)
    assert demo_err
    for other in ("DEBUG_RMT_PULSE_SELFTEST", "DEBUG_GRINDER_DEADMAN_TEST", "DEBUG_GRINDER_DEADMAN_AUTORUN",
                  "DEBUG_BLE_ENABLE_STRESS", "DEBUG_WIFI_HEAP_SPIKE", "DEBUG_WIFI_DEV_CREDS", "DEBUG_MENU_WALK"):
        assert other in demo_err.group(1), other
    walk_err = re.search(r"#if DEBUG_MENU_WALK &&(.*)\s+#error", debug_h)
    assert walk_err and FLAG in walk_err.group(1)
    # the demo flag is defined before the menu walk's #error uses it (an undefined macro would read as 0)
    assert debug_h.index(f"#define {FLAG} 0") < debug_h.index("#if DEBUG_MENU_WALK &&")


# --- 3. compiled out, hooks ------------------------------------------------------------------------------------------

def test_demo_body_is_compiled_out_unless_the_flag_is_set():
    cpp = read("src/ui/eez_demo.cpp")
    assert re.search(rf"^#if {FLAG}\s*$", cpp, re.M)
    assert cpp.rstrip().endswith(f"#endif  // {FLAG}")
    header = read("src/ui/eez_demo.h")
    assert f"#if {FLAG}" in header and "eez_demo_start" in header


def test_ui_manager_hooks_are_under_the_flag():
    cpp = read("src/ui/ui_manager.cpp")
    # no controller event is registered in the demo
    assert re.search(rf"#if {FLAG}\s*(?://[^\n]*\s*)+#else\s+register_controller_events\(\);\s+#endif", cpp)
    # update() returns before any controller runs
    assert re.search(rf"if \(!initialized\) return;\s+#if {FLAG}[\s\S]*?\breturn;\s+#endif", cpp)
    assert re.search(rf"#if {FLAG}\s+eez_demo_start\(this\);\s+#endif", cpp)


def test_menu_binds_navigation_only_in_the_demo():
    widgets = read("src/ui/screens/menu_widgets.cpp")
    bind = widgets.split("void bind_event(", 1)[1]
    assert re.search(rf"#if {FLAG}[\s\S]*?\breturn;\s+#endif", bind.split("}", 1)[0] + "}")
    settings = read("src/ui/screens/menu_screen_settings.cpp")
    assert re.search(rf"static void setting_radio_callback\([^)]*\)\s*\{{\s*#if {FLAG}\s+return;", settings)
    wifi = read("src/ui/screens/menu_screen_wifi.cpp")
    assert re.search(rf"#if !{FLAG}\s+[^\n]*\s*WiFiManager::set_provisioning_window\(want_open\);\s+#endif", wifi) or \
        re.search(rf"#if !{FLAG}[\s\S]*?set_provisioning_window\(want_open\);\s+#endif", wifi)
    assert re.search(rf"#if {FLAG}[\s\S]*?if \(want_open\) update_wifi_page\(\);[\s\S]*?#else[\s\S]*?reload_wifi_page\(\);",
                     wifi)


def test_debug_menu_hooks_exist_only_under_the_flag():
    header = read("src/ui/screens/menu_screen.h")
    assert re.search(rf"#if {FLAG}[\s\S]*?debug_open_page[\s\S]*?debug_scroll_step[\s\S]*?#endif", header)
    cpp = read("src/ui/screens/menu_screen.cpp")
    assert re.search(rf"#if {FLAG}\s+void MenuScreen::debug_open_page", cpp)
    assert "debug_open_page" not in re.sub(rf"#if {FLAG}[\s\S]*?\n#endif", "", cpp)


# --- 4. flag only in the allowlisted files ---------------------------------------------------------------------------

def test_flag_is_not_used_outside_the_demo_files():
    offenders = []
    for path in (ROOT / "src").rglob("*"):
        if path.suffix not in {".h", ".cpp", ".hpp", ".c"}:
            continue
        rel = path.relative_to(ROOT).as_posix()
        if rel not in FLAG_FILES and FLAG in path.read_text(encoding="utf-8", errors="ignore"):
            offenders.append(rel)
    assert offenders == []


def test_flag_is_not_defined_by_any_header_other_than_debug_h():
    for path in (ROOT / "src").rglob("*.h"):
        text = path.read_text(encoding="utf-8", errors="ignore")
        if path.as_posix().endswith("src/config/debug.h"):
            continue
        assert not re.search(rf"#\s*define\s+{FLAG}\b", text), path


# --- 5. workflows ----------------------------------------------------------------------------------------------------

def test_workflows_do_not_build_the_demo_env():
    workflows = ROOT / ".github" / "workflows"
    if not workflows.exists():
        return
    for wf in workflows.glob("*.yml"):
        text = wf.read_text(encoding="utf-8", errors="ignore")
        assert "eez-demo" not in text, wf.name
        assert FLAG not in text, wf.name


# --- 6. the demo code cannot reach the motor, a grind, settings or NVS ------------------------------------------------

def demo_code() -> str:
    return strip_comments_and_strings(DEMO_CPP.read_text(encoding="utf-8"))


def test_demo_makes_only_allowlisted_member_calls():
    assert member_call_violations(demo_code()) == []


def test_screens_that_store_settings_are_known():
    # canary: GrindingScreen::set_layout stores the layout in NVS and must stay off limits for the demo
    assert "set_layout" in screen_persisting_methods()
    assert not any(n in demo_code() for n in screen_persisting_methods())


def test_demo_calls_no_method_derived_from_the_motor_grind_settings_headers():
    forbidden = forbidden_method_names()
    # the derivation really saw the dangerous API (canaries: renamed or moved code makes this fail loudly)
    for canary in ("lock_out", "start_grind", "start_pulse_rmt", "begin_grind", "handle_grind_button"):
        assert canary in forbidden, canary
    assert derived_violations(demo_code(), forbidden, screen_method_names()) == []


def test_demo_uses_no_forbidden_token():
    code = demo_code()
    hits = [t for t in FORBIDDEN_TEXT_TOKENS if re.search(rf"(?<![\w]){re.escape(t)}", code)]
    assert hits == []


def test_demo_calls_only_allowlisted_free_functions():
    assert ui_calls_in_demo(demo_code()) == []


def test_demo_locks_the_grinder_out_and_never_unlocks_it():
    code = demo_code()
    assert "lock_out()" in code
    assert "unlock" not in code


def test_demo_reads_no_serial_command_that_does_more_than_navigate():
    cpp = DEMO_CPP.read_text(encoding="utf-8")
    block = cpp.split("void EezDemo::poll_serial()", 1)[1].split("\n}\n", 1)[0]
    cases = set(re.findall(r"case '(.)':", block))
    assert cases == {"n", "p", "r", "l", "h", "?"}


# --- 7. mutation tests -----------------------------------------------------------------------------------------------

def test_mutation_member_call_checks_catch_a_motor_call():
    for evil in ("grinder->start();", "ui.grind_controller->start_grind(18.0f, 0, mode);",
                 "ui.grinding_screen.set_layout(layout);", "ui.menu_controller_->handle_reset();",
                 "hardware->get_grinder()->start_pulse(100);"):
        mutated = demo_code() + "\nvoid evil() { " + evil + " }\n"
        assert member_call_violations(mutated), evil


def test_mutation_derived_check_catches_forbidden_names_on_any_receiver():
    forbidden = forbidden_method_names()
    screens = screen_method_names()
    mutated = demo_code() + "\nvoid evil() { sensor->tare(); }\n"
    assert derived_violations(mutated, forbidden, screens), "tare"
    mutated = demo_code() + "\nvoid evil() { ui.grind_controller->start_grind(1, 2, m); }\n"
    assert derived_violations(mutated, forbidden, screens)


def test_mutation_token_and_free_call_checks():
    code = demo_code() + "\nvoid evil() { Preferences p; digitalWrite(16, HIGH); esp_restart(); }\n"
    assert [t for t in FORBIDDEN_TEXT_TOKENS if re.search(rf"(?<![\w]){re.escape(t)}", code)]
    assert "digitalWrite" in ui_calls_in_demo(code)


def test_mutation_comments_and_strings_do_not_hide_or_fake_calls():
    code = strip_comments_and_strings('x(); // grinder->start();\n/* ui.start_grind(); */ const char* s = "->start(";')
    assert member_calls(code) == []
    assert member_calls(strip_comments_and_strings("grinder->start();")) == [("grinder", "start")]
