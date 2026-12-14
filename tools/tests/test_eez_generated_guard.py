"""Guard for the EEZ Studio generated UI code (chg028).

Host only, no Studio needed: reads eez/ui.eez-project, src/ui/generated/ and a few sources as text.
The generated files are never edited by hand; these checks keep them within the project's LVGL 9.6
rules (see docs/DESIGN-NOTES.md "EEZ Studio pilot (chg028)"). The LVGL pin and LV_DISABLE_API_MAPPING
are guarded by test_lvgl_pin.py.
"""

import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GENERATED = ROOT / "src" / "ui" / "generated"
PROJECT = ROOT / "eez" / "ui.eez-project"
EXPORT_PY = ROOT / "tools" / "eez" / "export.py"
UI_SRC = ROOT / "src" / "ui"
THEME_H = ROOT / "src" / "config" / "theme.h"
HARDWARE_H = ROOT / "src" / "config" / "hardware.h"

# Registry of project pages (chg029 4.6): page name -> identifier prefix. Every widget identifier on a page starts with
# "<prefix>_", the page's root container is "<prefix>_panel". A new page must be registered here first.
PAGE_PREFIXES = {
    "ota_update_failed": "ota_failed",
    "confirm": "confirm",
    "purge_confirm": "purge_confirm",
    "ota_progress": "ota_progress",
    "blocking_overlay": "blocking_overlay",
    "grind_arc": "grind_arc",
    "edit": "edit",
    "calibration": "calibration",
    "autotune": "autotune",
    "ready_profile": "ready_profile",
}

# chg029-M: the Menu pages. Not in the project until their batch lands; page_structure_problems tolerates a registered
# page that is absent, but a page present in the project and missing from the registry still fails.
MENU_PAGE_PREFIXES = {
    name: name
    for name in (
        "menu_frame", "menu_main", "menu_info", "menu_bluetooth", "menu_wifi", "menu_display",
        "menu_grind", "menu_board", "menu_scale", "menu_data", "menu_stats", "menu_diag",
    )
}
PAGE_PREFIXES.update(MENU_PAGE_PREFIXES)
# Non-menu pages adopted into a parent other than the active screen
TARGET_PARENT_PAGES = {"ready_profile"}

# Converted screens must not build widgets in C++ (layout has one source of truth: the project). Allowlist of
# (source file name -> create calls that stay hand-written as a documented fix-up).
WIDGET_CREATE_ALLOWLIST = {
    # a timer, not a widget: the overlay runs show_and_execute()'s operation 100 ms after it is shown
    "blocking_overlay.cpp": {"lv_timer_create"},
    # chg029 Batch 5: ReadyScreen keeps its tabview, the tab bar structure and the MENU page; only the profile pages
    # come from the project (test_ready_screen_builds_only_the_tabs_in_cpp pins this list)
    "ready_screen.cpp": {"lv_obj_create", "lv_tabview_create", "lv_label_create"},
}
WIDGET_CREATE = re.compile(r"\blv_\w+_create\s*\(")
# Hand-written builder helpers (they wrap lv_*_create) are forbidden in converted screens as well
HELPER_HEADERS = (UI_SRC / "ui_helpers.h", UI_SRC / "screens" / "menu_widgets.h")
HELPER_DECL = re.compile(r"^[ \t]*[\w:<>]+[ \t\*&]+\*?[ \t]*(create_\w+)[ \t]*\(", re.M)

FLAG_CALL = re.compile(r"\blv_obj_(add|remove|clear)_flag\b")
V8_NAME = re.compile(r"\blv_(scr|img)_\w+")
FORBIDDEN_CALLS = re.compile(r"\b(ui_init|create_screens|loadScreen)\s*\(")
COLOR_HEX = re.compile(r"lv_color_hex\(\s*0x([0-9a-fA-F]{1,6})\s*\)")
FONT_USE = re.compile(r"\blv_font_montserrat_(\d+)\b")


def _strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def _generated_c_files(directory=GENERATED):
    return sorted(p for p in directory.iterdir() if p.suffix in (".c", ".h"))


def _generated_code(directory=GENERATED):
    return {p.name: _strip_comments(p.read_text(encoding="utf-8")) for p in _generated_c_files(directory)}


def flag_or_v8_offenders(code_by_file):
    return [
        f"{name}: {m.group(0)}"
        for name, code in code_by_file.items()
        for m in list(FLAG_CALL.finditer(code)) + list(V8_NAME.finditer(code))
    ]


def forbidden_call_offenders(src_root, skip):
    out = []
    for p in sorted(src_root.rglob("*")):
        if p.suffix not in (".c", ".cpp", ".h", ".hpp") or skip in p.parents:
            continue
        for m in FORBIDDEN_CALLS.finditer(_strip_comments(p.read_text(encoding="utf-8", errors="ignore"))):
            out.append(f"{p.relative_to(src_root)}: {m.group(0)}")
    return out


def theme_colors():
    text = (ROOT / "src" / "config" / "theme.h").read_text(encoding="utf-8")
    found = {
        m.group(1): int(m.group(2), 16)
        for m in re.finditer(r"^[ \t]*#define[ \t]+(THEME_COLOR_\w+)[ \t]+0x([0-9a-fA-F]+)", text, re.M)
    }
    assert found, "no THEME_COLOR_* in theme.h"
    return found


def generated_colors(code_by_file):
    return {int(h, 16) for code in code_by_file.values() for h in COLOR_HEX.findall(code)}


def used_fonts(code_by_file):
    """Font sizes referenced by generated code, ignoring the `fonts[]` lookup table (each entry sits in an #if guard)."""
    sizes = set()
    for code in code_by_file.values():
        code = re.sub(r"ext_font_desc_t\s+fonts\[\]\s*=\s*\{.*?\};", "", code, flags=re.S)
        sizes.update(int(n) for n in FONT_USE.findall(code))
    return sizes


def enabled_fonts():
    text = _strip_comments((ROOT / "include" / "lv_conf.h").read_text(encoding="utf-8"))
    return {int(m.group(1)) for m in re.finditer(r"^[ \t]*#define[ \t]+LV_FONT_MONTSERRAT_(\d+)[ \t]+1\b", text, re.M)}


def _export_module():
    sys.path.insert(0, str(EXPORT_PY.parent))
    try:
        import export
    finally:
        sys.path.remove(str(EXPORT_PY.parent))
    return export


def _project():
    return json.loads(PROJECT.read_text(encoding="utf-8"))


def _page_children(data=None):
    """{page name: [(type, identifier) of the screen widget's children]}; asserts one screen widget per page."""
    pages = (data or _project())["userPages"]
    out = {}
    for page in pages:
        screens = page["components"]
        assert len(screens) == 1 and screens[0]["type"] == "LVGLScreenWidget", (page["name"], screens)
        assert page["name"] not in out, f"duplicate page {page['name']}"
        out[page["name"]] = [(c["type"], c.get("identifier")) for c in screens[0]["children"]]
    return out


def _walk_identifiers(node):
    """Every widget identifier below `node` (the screen widget's children and all their descendants)."""
    found = []
    if isinstance(node, dict):
        if node.get("type", "").startswith("LVGL") and node.get("identifier"):
            found.append(node["identifier"])
        for value in node.values():
            found.extend(_walk_identifiers(value))
    elif isinstance(node, list):
        for item in node:
            found.extend(_walk_identifiers(item))
    return found


def page_structure_problems(data=None):
    data = data or _project()
    problems = []
    seen = {}
    for page in data["userPages"]:
        name = page["name"]
        prefix = PAGE_PREFIXES.get(name)
        if prefix is None:
            problems.append(f"page {name!r} is not in PAGE_PREFIXES")
            continue
        screens = page["components"]
        if len(screens) != 1 or screens[0]["type"] != "LVGLScreenWidget":
            problems.append(f"page {name!r}: expected exactly one screen widget")
            continue
        children = [(c["type"], c.get("identifier")) for c in screens[0]["children"]]
        if children != [("LVGLContainerWidget", f"{prefix}_panel")]:
            problems.append(f"page {name!r}: screen must hold only the container {prefix}_panel, found {children}")
        for ident in _walk_identifiers(screens[0]["children"]):
            if not re.fullmatch(r"[a-z][a-z0-9_]*", ident):
                problems.append(f"{ident!r} is not a lowercase C identifier")
            if not ident.startswith(prefix + "_"):
                problems.append(f"{ident!r} (page {name!r}) lacks the prefix {prefix}_")
            if ident in seen:
                problems.append(f"identifier {ident!r} used on pages {seen[ident]!r} and {name!r}")
            seen[ident] = name
        if name in seen:
            problems.append(f"page name {name!r} collides with a widget identifier on page {seen[name]!r}")
    return problems


def root_panel_problems(data=None):
    """Studio defaults (border, padding, bg opacity) must be overridden explicitly on every page's root panel."""
    required = ("border_width", "bg_opa", "pad_left", "pad_top", "pad_right", "pad_bottom")
    problems = []
    for page in (data or _project())["userPages"]:
        for screen in page["components"]:
            for panel in screen.get("children", []):
                main = panel.get("localStyles", {}).get("definition", {}).get("MAIN", {}).get("DEFAULT", {})
                missing = [key for key in required if key not in main]
                if missing:
                    problems.append(f"{panel.get('identifier')}: root panel does not set {missing}")
    return problems


def converted_screen_files(page_names):
    """{page name: [source files under src/ui (not generated) that call create_screen_<page>()]}."""
    out = {name: [] for name in page_names}
    for path in sorted(UI_SRC.rglob("*")):
        if path.suffix not in (".c", ".cpp") or GENERATED in path.parents:
            continue
        code = _strip_comments(path.read_text(encoding="utf-8", errors="ignore"))
        for name in page_names:
            if re.search(rf"\bcreate_screen_{name}\s*\(", code):
                out[name].append(path)
    return out


def adopt_problems(page_names, files_by_page):
    problems = []
    for name in page_names:
        files = files_by_page[name]
        if len(files) != 1:
            problems.append(f"page {name!r}: expected one source calling create_screen_{name}(), found {[f.name for f in files]}")
            continue
        code = _strip_comments(files[0].read_text(encoding="utf-8"))
        prefix = PAGE_PREFIXES[name]
        if "create_screens" in code:
            problems.append(f"{files[0].name}: calls create_screens")
        # menu pages and the Ready profile page (adopted into a tab) must use the target-parent form
        # adopt_eez_panel(screen, panel, parent); other pages may use either
        needs_parent = name in MENU_PAGE_PREFIXES or name in TARGET_PARENT_PAGES
        parent_arg = r"(,\s*[^,()]+(\([^()]*\))?[^,()]*)" if needs_parent else r"(,\s*[^,()]+(\([^()]*\))?[^,()]*)?"
        if not re.search(
            rf"\badopt_eez_panel\(\s*objects\.{name}\s*,\s*objects\.{prefix}_panel\s*{parent_arg}\)",
            code,
        ):
            problems.append(
                f"{files[0].name}: must call adopt_eez_panel(objects.{name}, objects.{prefix}_panel[, parent])"
            )
    return problems


def builder_helper_names(headers=HELPER_HEADERS):
    """create_* helper functions declared in the given headers (the hand-written widget builders)."""
    names = set()
    for header in headers:
        names.update(HELPER_DECL.findall(_strip_comments(header.read_text(encoding="utf-8"))))
    return names


def widget_construction_problems(files, helper_names=None):
    helpers = builder_helper_names() if helper_names is None else helper_names
    helper_call = re.compile(r"\b(" + "|".join(sorted(map(re.escape, helpers))) + r")\s*\(") if helpers else None
    problems = []
    for path in files:
        allowed = WIDGET_CREATE_ALLOWLIST.get(path.name, set())
        code = _strip_comments(path.read_text(encoding="utf-8"))
        matches = list(WIDGET_CREATE.finditer(code)) + (list(helper_call.finditer(code)) if helper_call else [])
        for match in matches:
            if match.group(0).split("(")[0].strip() not in allowed:
                problems.append(f"{path.name}: {match.group(0)} (build it in the project, or allowlist a fix-up)")
    return problems


def define_value(path, name):
    match = re.search(rf"^[ \t]*#define[ \t]+{name}[ \t]+(\d+)\b", path.read_text(encoding="utf-8"), re.M)
    assert match, f"{name} not found in {path.name}"
    return int(match.group(1))


# --------------------------------------------------------------------------- (1) manifest

def test_export_check_passes():
    proc = subprocess.run([sys.executable, str(EXPORT_PY), "--check"], capture_output=True, text=True, cwd=ROOT)
    assert proc.returncode == 0, proc.stdout + proc.stderr


def test_export_check_detects_edited_file(tmp_path):
    sys.path.insert(0, str(EXPORT_PY.parent))
    try:
        import export
    finally:
        sys.path.remove(str(EXPORT_PY.parent))
    copy = tmp_path / "generated"
    copy.mkdir()
    for p in GENERATED.iterdir():
        if p.is_file():
            (copy / p.name).write_bytes(p.read_bytes())
    assert export.check_manifest(copy, PROJECT) == []
    victim = copy / "screens.c"
    victim.write_bytes(victim.read_bytes() + b"\n// hand edit\n")
    assert any("screens.c" in problem for problem in export.check_manifest(copy, PROJECT))


# --------------------------------------------------------------------------- (2) forbidden API

def test_generated_code_has_no_flag_calls_or_v8_names():
    assert flag_or_v8_offenders(_generated_code()) == []


def test_flag_and_v8_scan_catches_mutations():
    code = {"x.c": "lv_obj_add_flag(o, 1); lv_scr_load(s); lv_img_create(p); lv_obj_set_hidden(o, true);"}
    hits = flag_or_v8_offenders(code)
    assert len(hits) == 3, hits


def test_generated_entry_points_are_not_called_outside_generated():
    assert forbidden_call_offenders(ROOT / "src", GENERATED) == []


def test_forbidden_call_scan_catches_mutation_and_ignores_comments(tmp_path):
    src = tmp_path / "src"
    (src / "generated").mkdir(parents=True)
    (src / "generated" / "ok.c").write_text("void f(){ create_screens(); }\n")
    (src / "a.cpp").write_text("// ui_init( is not called\n/* loadScreen( */\nvoid g(){ create_screen_x(); }\n")
    assert forbidden_call_offenders(src, src / "generated") == []
    (src / "b.cpp").write_text("void h(){ create_screens (); }\n")
    assert forbidden_call_offenders(src, src / "generated") == ["b.cpp: create_screens ("]


# --------------------------------------------------------------------------- (3) colours

def test_generated_colors_are_theme_colors():
    allowed = set(theme_colors().values())
    used = generated_colors(_generated_code())
    assert used, "no lv_color_hex found; guard would pass vacuously"
    assert used <= allowed, f"not in theme.h: {sorted(hex(c) for c in used - allowed)}"


def test_project_theme_colors_equal_theme_h():
    """The project's colour list holds exactly the THEME_COLOR_* of theme.h (names and values, both directions)."""
    theme = theme_colors()
    data = _project()
    names = [entry["name"] for entry in data["colors"]]
    assert len(set(names)) == len(names), "duplicate colour names"
    assert set(names) == set(theme), (
        f"missing {sorted(set(theme) - set(names))}, extra {sorted(set(names) - set(theme))}; run tools/eez/export.py --sync-colors"
    )
    assert data["themes"], "no theme to hold colour values"
    for project_theme in data["themes"]:
        values = project_theme["colors"]
        assert len(values) == len(names), f"theme {project_theme.get('name')}: {len(values)} values for {len(names)} colours"
        for name, value in zip(names, values):
            assert int(value.lstrip("#"), 16) == theme[name], f"{name}: project {value} != theme.h {hex(theme[name])}"


def test_project_colors_are_in_sync_with_theme_h(tmp_path):
    export = _export_module()
    copy = tmp_path / "ui.eez-project"
    copy.write_bytes(PROJECT.read_bytes())
    assert export.sync_colors(copy, THEME_H) is False, "colours drifted from theme.h; run tools/eez/export.py --sync-colors"


def test_colour_check_catches_mutation():
    allowed = set(theme_colors().values())
    assert not generated_colors({"x.c": "lv_color_hex(0x123456)"}) <= allowed


# --------------------------------------------------------------------------- (4) fonts

def test_generated_fonts_are_enabled_in_lv_conf():
    used = used_fonts(_generated_code())
    assert used, "no montserrat font used; guard would pass vacuously"
    missing = used - enabled_fonts()
    assert not missing, f"enable LV_FONT_MONTSERRAT_{sorted(missing)} in include/lv_conf.h"


def test_font_check_ignores_lookup_table_and_catches_mutation():
    table = "ext_font_desc_t fonts[] = {\n#if LV_FONT_MONTSERRAT_8\n { \"M8\", &lv_font_montserrat_8 },\n#endif\n};\n"
    assert used_fonts({"s.c": table}) == set()
    assert used_fonts({"s.c": table + "f(&lv_font_montserrat_99);"}) == {99}
    assert 99 not in enabled_fonts()


# --------------------------------------------------------------------------- (5) adopt pattern

def test_converted_screens_adopt_the_panel():
    names = list(_page_children())
    assert names, "no pages in the project"
    assert adopt_problems(names, converted_screen_files(names)) == []


def test_converted_screens_build_no_widgets_in_cpp():
    names = list(_page_children())
    files = {p for found in converted_screen_files(names).values() for p in found}
    assert files, "no converted screen found; guard would pass vacuously"
    assert widget_construction_problems(sorted(files)) == []


def test_adopt_helper_exists():
    assert re.search(r"\badopt_eez_panel\s*\(", (UI_SRC / "ui_helpers.h").read_text(encoding="utf-8"))
    assert re.search(r"\badopt_eez_panel\s*\(", (UI_SRC / "ui_helpers.cpp").read_text(encoding="utf-8"))


# --------------------------------------------------------------------------- (6) page structure

def test_every_page_has_only_its_panel_as_child():
    assert page_structure_problems() == []


def test_page_registry_covers_ota_failed_page():
    assert _page_children()["ota_update_failed"] == [("LVGLContainerWidget", "ota_failed_panel")]


def test_root_panels_override_studio_defaults():
    assert root_panel_problems() == []


PURGE_CONFIRM_BUTTON_AREA_PX = 120  # bottom strip the purge panel must leave free for the grinding controller's buttons


def test_purge_confirm_panel_height_leaves_the_button_area_free():
    panel = _project_page("purge_confirm")["components"][0]["children"][0]
    expected = define_value(HARDWARE_H, "HW_DISPLAY_HEIGHT_PX") - PURGE_CONFIRM_BUTTON_AREA_PX
    assert (panel["height"], panel["heightUnit"]) == (expected, "px")


def _project_page(name):
    return next(page for page in _project()["userPages"] if page["name"] == name)


def test_project_display_size_equals_hardware():
    general = _project()["settings"]["general"]
    assert general["displayWidth"] == define_value(HARDWARE_H, "HW_DISPLAY_WIDTH_PX")
    assert general["displayHeight"] == define_value(HARDWARE_H, "HW_DISPLAY_HEIGHT_PX")


# --------------------------------------------------------------------------- (7) chg029-M framework

def _fake_source(tmp_path, body):
    path = tmp_path / "x_screen.cpp"
    path.write_text(body, encoding="utf-8")
    return path


def test_menu_prefixes_are_registered():
    assert len(MENU_PAGE_PREFIXES) == 12
    for name, prefix in MENU_PAGE_PREFIXES.items():
        assert PAGE_PREFIXES[name] == prefix == name


def _page(name, prefix, children=None):
    panel = {"type": "LVGLContainerWidget", "identifier": f"{prefix}_panel", "children": children or []}
    return {"name": name, "components": [{"type": "LVGLScreenWidget", "children": [panel]}]}


def test_absent_menu_pages_are_tolerated_but_unregistered_pages_fail():
    assert page_structure_problems({"userPages": []}) == []
    assert page_structure_problems({"userPages": [_page("menu_info", "menu_info")]}) == []
    problems = page_structure_problems({"userPages": [_page("menu_unknown", "menu_unknown")]})
    assert any("not in PAGE_PREFIXES" in p for p in problems)


def test_adopt_guard_accepts_both_forms_and_rejects_mismatch(tmp_path):
    two = _fake_source(tmp_path, "void f(){ create_screen_confirm(); adopt_eez_panel(objects.confirm, objects.confirm_panel); }")
    assert adopt_problems(["confirm"], {"confirm": [two]}) == []
    three = _fake_source(
        tmp_path, "void f(){ create_screen_confirm(); adopt_eez_panel(objects.confirm, objects.confirm_panel, host_); }"
    )
    assert adopt_problems(["confirm"], {"confirm": [three]}) == []
    three_call = _fake_source(
        tmp_path, "void f(){ create_screen_confirm(); adopt_eez_panel(objects.confirm, objects.confirm_panel, content()); }"
    )
    assert adopt_problems(["confirm"], {"confirm": [three_call]}) == []
    wrong = _fake_source(tmp_path, "void f(){ create_screen_confirm(); adopt_eez_panel(objects.confirm, objects.other_panel); }")
    assert adopt_problems(["confirm"], {"confirm": [wrong]})


def test_menu_pages_need_the_three_arg_adopt_form(tmp_path):
    two = _fake_source(tmp_path, "void f(){ create_screen_menu_info(); adopt_eez_panel(objects.menu_info, objects.menu_info_panel); }")
    assert adopt_problems(["menu_info"], {"menu_info": [two]})
    three = _fake_source(
        tmp_path, "void f(){ create_screen_menu_info(); adopt_eez_panel(objects.menu_info, objects.menu_info_panel, host_); }"
    )
    assert adopt_problems(["menu_info"], {"menu_info": [three]}) == []


def test_adopt_helper_has_target_parent_variant_and_null_safe_second_call():
    header = (UI_SRC / "ui_helpers.h").read_text(encoding="utf-8")
    source = (UI_SRC / "ui_helpers.cpp").read_text(encoding="utf-8")
    assert re.search(r"adopt_eez_panel\(lv_obj_t\*& screen_slot, lv_obj_t\*& panel_slot, lv_obj_t\* parent\)", header)
    assert re.search(r"adopt_eez_panel\(lv_obj_t\*& screen_slot, lv_obj_t\*& panel_slot\)", header)
    body = source[source.index("adopt_eez_panel(lv_obj_t*& screen_slot, lv_obj_t*& panel_slot, lv_obj_t* parent)"):]
    assert "if (!panel || !parent) return nullptr;" in body, "a second call (slots already null) must be a safe no-op"


def test_builder_helpers_are_listed_from_headers():
    names = builder_helper_names()
    assert names == {"create_button"}, "the only hand-written widget builder left (chg029 Batch 6 removed the menu ones)"
    assert "create_profile_label" not in names, "removed in chg029 Batch 5 (ReadyScreen uses the ready_profile page)"
    assert "create_dual_button_row" not in names, "removed in chg029 Batch 4 (no caller left)"


def test_helper_builders_are_forbidden_in_converted_screens(tmp_path):
    clean = _fake_source(tmp_path, "void f(){ set_label_text_if_changed(l, \"x\"); create_screen_confirm(); }")
    assert widget_construction_problems([clean]) == []
    for call in ("create_button(p, \"x\")", "lv_label_create(p)"):
        dirty = _fake_source(tmp_path, f"void f(){{ {call}; }}")
        assert widget_construction_problems([dirty]), call
    # a name from the helper list (here a stand-in for a future builder) is caught too
    stand_in = _fake_source(tmp_path, "void f(){ create_row(p, \"t\"); }")
    assert widget_construction_problems([stand_in], helper_names={"create_row"})
    commented = _fake_source(tmp_path, "// create_button(p, 1);\nvoid f(){}")
    assert widget_construction_problems([commented]) == []


# --------------------------------------------------------------------------- (8) chg029 Batch 2: arc family

# 56 and 60 pt fonts cannot come out of Studio's headless export (probe P1, decision F-B): the label carries a stand-in
# size in the project, its identifier ends in _font56 / _font60, and the owning screen sets the real font after adopt.
CUSTOM_FONT_ID = re.compile(r"_font(56|60)$")
# The arc recipe of OTAScreen and GrindingScreenArc (theme.h): 200 px, 12 px track (TRACK) and indicator (PRIMARY)
ARC_PAGES = ("ota_progress", "grind_arc")
ARC_WIDTH_PX = 12
# Style calls the three screens of this batch may make after adopt (unplanned drift fails). Run-time text and
# visibility calls are not style calls and are not listed.
POST_ADOPT_STYLE_CALLS = {
    "ota_screen.cpp": {"lv_obj_remove_style", "lv_obj_set_style_text_font"},
    "grinding_screen_arc.cpp": {"lv_obj_remove_style", "lv_obj_set_style_text_font"},
    "blocking_overlay.cpp": set(),
    # chg029 Batch 3: the 60 pt weight (F-B); set_step() sets the top row's pad_hor and the noise status colour at run time
    "edit_screen.cpp": {"lv_obj_set_style_text_font"},
    "calibration_screen.cpp": {"lv_obj_set_style_text_font", "lv_obj_set_style_pad_hor", "lv_obj_set_style_text_color"},
    # chg029 Batch 4: the 56 pt result, and the run-time result layout (apply_result_layout, show_failure_screen)
    "autotune_screen.cpp": {"lv_obj_set_style_text_font", "lv_obj_set_style_text_color", "lv_obj_align"},
}
STYLE_CALL = re.compile(r"\b(lv_obj_(?:remove_style|add_style|set_style_\w+)|lv_obj_set_size|lv_obj_align|lv_obj_center)\s*\(")


def _widgets(node):
    """Every widget dict (type LVGL*) below `node`, depth first."""
    found = []
    if isinstance(node, dict):
        if str(node.get("type", "")).startswith("LVGL"):
            found.append(node)
        for value in node.values():
            found.extend(_widgets(value))
    elif isinstance(node, list):
        for item in node:
            found.extend(_widgets(item))
    return found


def _page_widgets(name, data=None):
    page = next(p for p in (data or _project())["userPages"] if p["name"] == name)
    return {w["identifier"]: w for w in _widgets(page["components"][0]["children"]) if w.get("identifier")}


def custom_font_problems(data=None, files_by_page=None):
    """Every *_font56/_font60 widget needs `member = objects.<id>;` and `lv_obj_set_style_text_font(member, &lv_font_montserrat_NN, ..)`
    in the single source that adopts its page; the project holds only a stand-in size (an enabled font)."""
    data = data or _project()
    names = [p["name"] for p in data["userPages"]]
    files_by_page = files_by_page or converted_screen_files(names)
    problems = []
    for name in names:
        for ident, widget in _page_widgets(name, data).items():
            match = CUSTOM_FONT_ID.search(ident)
            if not match:
                continue
            size = match.group(1)
            files = files_by_page.get(name, [])
            if len(files) != 1:
                problems.append(f"{ident}: expected one source adopting page {name!r}")
                continue
            code = _strip_comments(files[0].read_text(encoding="utf-8"))
            member = re.search(rf"\b(\w+)\s*=\s*objects\.{ident}\s*;", code)
            if not member:
                problems.append(f"{files[0].name}: never copies objects.{ident} into a member")
            elif not re.search(
                rf"\blv_obj_set_style_text_font\(\s*{member.group(1)}\s*,\s*&lv_font_montserrat_{size}\s*,", code
            ):
                problems.append(f"{files[0].name}: {member.group(1)} ({ident}) needs lv_obj_set_style_text_font(.., &lv_font_montserrat_{size}, ..)")
            font = widget.get("localStyles", {}).get("definition", {}).get("MAIN", {}).get("DEFAULT", {}).get("text_font")
            if font not in ("MONTSERRAT_32", "MONTSERRAT_36"):
                problems.append(f"{ident}: project stand-in font {font!r} is not an enabled size")
    return problems


def test_custom_fonts_are_set_in_cpp_and_never_generated():
    assert custom_font_problems() == []
    assert not used_fonts(_generated_code()) & {56, 60}, "56/60 pt must stay in C++ (probe P1)"
    assert any(CUSTOM_FONT_ID.search(i) for page in ARC_PAGES for i in _page_widgets(page)), "no *_font56 label; guard vacuous"


def test_custom_font_guard_catches_mutations(tmp_path):
    data = {"userPages": [{"name": "x", "components": [{"type": "LVGLScreenWidget", "children": [
        {"type": "LVGLContainerWidget", "identifier": "x_panel", "children": [
            {"type": "LVGLLabelWidget", "identifier": "x_value_font56",
             "localStyles": {"definition": {"MAIN": {"DEFAULT": {"text_font": "MONTSERRAT_36"}}}}}]}]}]}]}
    good = _fake_source(tmp_path, "void f(){ w = objects.x_value_font56; lv_obj_set_style_text_font(w, &lv_font_montserrat_56, 0); }")
    assert custom_font_problems(data, {"x": [good]}) == []
    wrong_size = _fake_source(tmp_path, "void f(){ w = objects.x_value_font56; lv_obj_set_style_text_font(w, &lv_font_montserrat_36, 0); }")
    assert custom_font_problems(data, {"x": [wrong_size]})
    missing = _fake_source(tmp_path, "void f(){ w = objects.x_value_font56; }")
    assert custom_font_problems(data, {"x": [missing]})
    other = _fake_source(tmp_path, "void f(){ w = objects.x_other; lv_obj_set_style_text_font(w, &lv_font_montserrat_56, 0); }")
    assert custom_font_problems(data, {"x": [other]})


def _theme_arc_style():
    style = next(s for s in _project()["lvglStyles"]["styles"] if s["name"] == "progress_arc")
    return style["definition"]["definition"]


def test_progress_arc_style_equals_theme_and_has_no_knob():
    definition = _theme_arc_style()
    theme = theme_colors()
    assert set(definition) == {"MAIN", "INDICATOR"}, "the knob is removed in C++; the shared style must not style it"
    assert int(definition["MAIN"]["DEFAULT"]["arc_color"].lstrip("#"), 16) == theme["THEME_COLOR_TRACK"]
    assert int(definition["INDICATOR"]["DEFAULT"]["arc_color"].lstrip("#"), 16) == theme["THEME_COLOR_PRIMARY"]
    assert definition["MAIN"]["DEFAULT"]["arc_width"] == definition["INDICATOR"]["DEFAULT"]["arc_width"] == ARC_WIDTH_PX


def test_progress_arcs_follow_the_recipe():
    diameter = define_value(THEME_H, "THEME_PROGRESS_ARC_DIAMETER_PX")
    for page in ARC_PAGES:
        arcs = [w for w in _page_widgets(page).values() if w["type"] == "LVGLArcWidget"]
        assert len(arcs) == 1, page
        arc = arcs[0]
        assert arc["useStyle"] == "progress_arc"
        assert (arc["width"], arc["height"], arc["widthUnit"], arc["heightUnit"]) == (diameter, diameter, "px", "px")
        assert (arc["rangeMin"], arc["rangeMax"], arc["value"]) == (0, 100, 0)
        assert not arc.get("clickableFlag") and "CLICKABLE" not in arc["widgetFlags"].split("|")
        assert not arc.get("useAngle")
        assert "KNOB" not in arc.get("localStyles", {}).get("definition", {})


def test_progress_arc_knob_is_removed_in_cpp_after_adopt():
    for name, fixups in POST_ADOPT_STYLE_CALLS.items():
        code = _strip_comments(next(UI_SRC.rglob(name)).read_text(encoding="utf-8"))
        calls = {m.group(1) for m in STYLE_CALL.finditer(code)}
        assert calls <= fixups, f"{name}: unplanned style calls {sorted(calls - fixups)} (layout belongs in the project)"
        if "lv_obj_remove_style" in fixups:
            assert re.search(r"lv_obj_remove_style\(\s*progress_arc\s*,\s*nullptr\s*,\s*LV_PART_KNOB\s*\)", code), name


def test_ota_progress_panel_is_inert_and_outside_the_layout():
    panel = _page_widgets("ota_progress")["ota_progress_panel"]
    assert not panel["clickableFlag"] and "CLICKABLE" not in panel["widgetFlags"].split("|")
    assert "IGNORE_LAYOUT" in panel["widgetFlags"].split("|")
    assert (panel["width"], panel["widthUnit"], panel["height"], panel["heightUnit"]) == (100, "%", 100, "%")
    code = _strip_comments((UI_SRC / "screens" / "ota_screen.cpp").read_text(encoding="utf-8"))
    assert "lv_obj_align" not in code and "lv_obj_set_size" not in code, "size and alignment come from the project"


def test_grind_arc_click_contract_with_the_controller():
    widgets = _page_widgets("grind_arc")
    panel = widgets["grind_arc_panel"]
    assert panel["clickableFlag"] is True, "GrindingUIController attaches the layout-toggle click to this panel"
    assert (panel["width"], panel["widthUnit"], panel["height"], panel["heightUnit"]) == (100, "%", 80, "%")
    direct = [c for c in panel["children"] if str(c.get("type", "")).startswith("LVGL")]
    assert [c["identifier"] for c in direct] == ["grind_arc_profile", "grind_arc_target", "grind_arc_arc"]
    for child in direct:
        assert not child.get("clickableFlag") and "CLICKABLE" not in child["widgetFlags"].split("|"), child["identifier"]
    assert "get_arc_screen_obj" in (UI_SRC / "screens" / "grinding_screen.h").read_text(encoding="utf-8")


def test_blocking_overlay_allowlist_is_limited_to_the_timer(tmp_path):
    assert WIDGET_CREATE_ALLOWLIST["blocking_overlay.cpp"] == {"lv_timer_create"}
    overlay_dir = tmp_path / "fake"
    overlay_dir.mkdir()
    ok = overlay_dir / "blocking_overlay.cpp"
    ok.write_text("void f(){ t = lv_timer_create(cb, 100, nullptr); }", encoding="utf-8")
    assert widget_construction_problems([ok], set()) == []
    for call in ("lv_obj_create(p)", "lv_label_create(p)", "lv_button_create(p)"):
        ok.write_text(f"void f(){{ lv_timer_create(cb, 100, nullptr); x = {call}; }}", encoding="utf-8")
        problems = widget_construction_problems([ok], set())
        assert len(problems) == 1 and call.split("(")[0] in problems[0], (call, problems)


def test_blocking_overlay_matches_the_theme():
    widgets = _page_widgets("blocking_overlay")
    panel = widgets["blocking_overlay_panel"]
    main = panel["localStyles"]["definition"]["MAIN"]["DEFAULT"]
    assert define_value(THEME_H, "THEME_OPACITY_OVERLAY") == 204  # LV_OPA_80
    assert main["bg_opa"] == "LV_OPA_80", "THEME_OPACITY_OVERLAY (204) is LV_OPA_80"
    assert int(main["bg_color"].lstrip("#"), 16) == theme_colors()["THEME_COLOR_BACKGROUND"]
    stop = widgets["blocking_overlay_stop_button"]
    assert stop["hiddenFlag"] is True, "STOP is hidden unless show_with_stop() is used"
    assert (stop["width"], stop["height"]) == (200, 70)
    assert int(stop["localStyles"]["definition"]["MAIN"]["DEFAULT"]["bg_color"].lstrip("#"), 16) == theme_colors()["THEME_COLOR_ERROR"]
    # the STOP button is a child of the overlay panel, not of the content container (reachable while the overlay swallows touches)
    assert stop in panel["children"]
    code = _strip_comments((UI_SRC / "components" / "blocking_overlay.cpp").read_text(encoding="utf-8"))
    assert re.search(r"lv_obj_add_event_cb\(\s*stop_button\s*,\s*stop_button_cb\s*,\s*LV_EVENT_CLICKED", code)
    assert "lv_obj_move_to_index(overlay, -1)" in code


# --------------------------------------------------------------------------- (9) chg029 Batch 3: Edit and Calibration

BATCH3_SYMBOLS = {"ok": "\uf00c", "close": "\uf00d", "plus": "\uf067", "minus": "\uf068"}  # LV_SYMBOL_OK/CLOSE/PLUS/MINUS


def _local(widget):
    return widget.get("localStyles", {}).get("definition", {}).get("MAIN", {}).get("DEFAULT", {})


def _hex(value):
    return int(value.lstrip("#"), 16)


def test_edit_and_calibration_buttons_follow_the_old_dual_row_recipe():
    theme = theme_colors()
    expected = {
        "edit": (("save_btn", "SUCCESS", 80, "ok"), ("cancel_btn", "NEUTRAL", 80, "close"),
                 ("minus_btn", "PRIMARY", 100, "minus"), ("plus_btn", "PRIMARY", 100, "plus")),
        "calibration": (("ok_button", "SUCCESS", 80, "ok"), ("cancel_button", "NEUTRAL", 80, "close"),
                        ("minus_btn", "PRIMARY", 100, "minus"), ("plus_btn", "PRIMARY", 100, "plus")),
    }
    for page, buttons in expected.items():
        widgets = _page_widgets(page)
        for name, colour, height, symbol in buttons:
            button = widgets[f"{page}_{name}"]
            style = _local(button)
            assert button["useStyle"] == "dialog_button" and button["height"] == height, (page, name)
            assert _hex(style["bg_color"]) == theme[f"THEME_COLOR_{colour}"], (page, name)
            assert style["text_font"] == "MONTSERRAT_32" and style["flex_grow"] == 1, (page, name)
            assert [c["text"] for c in button["children"]] == [BATCH3_SYMBOLS[symbol]], (page, name)
        for row in (f"{page}_top_row", f"{page}_bottom_row"):
            assert widgets[row]["useStyle"] == "dialog_row", row


def test_edit_label_block_follows_the_profile_label_recipe():
    widgets = _page_widgets("edit")
    theme = theme_colors()
    block = widgets["edit_profile_block"]
    assert [c["identifier"] for c in block["children"]] == ["edit_profile", "edit_weight_font60", "edit_grind"]
    grind = widgets["edit_grind"]
    assert grind["hiddenFlag"] is True and grind["longMode"] == "CLIP" and (grind["width"], grind["widthUnit"]) == (100, "%")
    assert _local(grind)["text_font"] == "MONTSERRAT_24" and _local(grind)["text_align"] == "CENTER"
    assert _hex(_local(widgets["edit_profile"])["text_color"]) == theme["THEME_COLOR_SECONDARY"]
    assert _hex(_local(widgets["edit_weight_font60"])["text_color"]) == theme["THEME_COLOR_TEXT_PRIMARY"]
    assert _hex(_local(grind)["text_color"]) == theme["THEME_COLOR_TEXT_SECONDARY"]
    assert _local(widgets["edit_panel"])["flex_main_place"] == "SPACE_BETWEEN"


def test_calibration_absolute_positions_equal_the_old_lv_obj_align_calls():
    widgets = _page_widgets("calibration")
    centre_offsets = {"title": -90, "instruction": -20, "weight_font56": 55, "noise_status": 60, "noise_metric": 105}
    for name, y in centre_offsets.items():
        label = widgets[f"calibration_{name}"]
        assert (label["left"], label["top"]) == (0, y), name
        assert _local(label)["align"] == "CENTER", name
    assert _local(widgets["calibration_bottom_row"])["align"] == "BOTTOM_MID"
    assert not _local(widgets["calibration_panel"]).get("layout"), "the old screen had no layout: children are positioned absolutely"
    for hidden in ("noise_status", "noise_metric", "minus_btn", "plus_btn"):
        assert widgets[f"calibration_{hidden}"]["hiddenFlag"] is True, hidden
    for shown in ("title", "instruction", "weight_font56", "ok_button", "cancel_button"):
        assert not widgets[f"calibration_{shown}"].get("hiddenFlag"), shown


def test_calibration_has_no_dead_weight_input_and_no_child_index_lookup():
    header = (UI_SRC / "screens" / "calibration_screen.h").read_text(encoding="utf-8")
    code = (UI_SRC / "screens" / "calibration_screen.cpp").read_text(encoding="utf-8")
    assert "weight_input" not in header + code
    assert "lv_obj_get_child(" not in code, "button captions are named slots (ok_label / cancel_label)"
    assert not any("textarea" in i for i in _page_widgets("calibration"))


# --------------------------------------------------------------------------- (10) chg029 Batch 4: AutoTune

AUTOTUNE_TITLE_TOP_PX = 20      # lv_obj_align(title_label, TOP_MID, 0, 20)
AUTOTUNE_TITLE_LINE_PX = 40     # line_height of lv_font_montserrat_36 (lvgl src/font/lv_font_montserrat_36.c); one line "Pulse Tune"
AUTOTUNE_CONSOLE_GAP_PX = 15    # lv_obj_align_to(console, title, OUT_BOTTOM_MID, 0, 15)
AUTOTUNE_RESULT_SLOTS = {"message_label": "autotune_message", "final_latency_label": "autotune_final_latency_font56",
                         "previous_latency_label": "autotune_previous_latency"}


def autotune_layout_calls(code):
    """{member: (align, x, y)} of the lv_obj_align calls inside AutoTuneScreen::apply_result_layout()."""
    body = code.split("void AutoTuneScreen::apply_result_layout()", 1)[1].split("\n}\n", 1)[0]
    return {m.group(1): (m.group(2), int(m.group(3)), int(m.group(4)))
            for m in re.finditer(r"lv_obj_align\(\s*(\w+)\s*,\s*LV_ALIGN_(\w+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*\)", body)}


def test_autotune_result_positions_equal_apply_result_layout():
    code = _strip_comments((UI_SRC / "screens" / "autotune_screen.cpp").read_text(encoding="utf-8"))
    calls = autotune_layout_calls(code)
    assert set(calls) == set(AUTOTUNE_RESULT_SLOTS), calls
    widgets = _page_widgets("autotune")
    for member, ident in AUTOTUNE_RESULT_SLOTS.items():
        align, x, y = calls[member]
        widget = widgets[ident]
        assert (_local(widget)["align"], widget["left"], widget["top"]) == (align, x, y), (ident, "differs from apply_result_layout()")


def test_autotune_console_sits_at_the_title_bottom_edge():
    widgets = _page_widgets("autotune")
    title = widgets["autotune_title"]
    assert (title["top"], _local(title)["align"]) == (AUTOTUNE_TITLE_TOP_PX, "TOP_MID")
    console = widgets["autotune_console"]
    assert (console["left"], console["top"]) == (0, title["top"] + AUTOTUNE_TITLE_LINE_PX + AUTOTUNE_CONSOLE_GAP_PX)
    assert (console["width"], console["height"], console["widthUnit"], console["heightUnit"]) == (280, 340, "px", "px")
    assert "SCROLLABLE" not in console["widgetFlags"].split("|") and console["flagScrollbarMode"] == "off"


def test_autotune_console_textarea_recipe():
    widgets = _page_widgets("autotune")
    theme = theme_colors()
    text = widgets["autotune_console_text"]
    style = _local(text)
    assert text["type"] == "LVGLTextareaWidget" and (text["width"], text["height"]) == (280, 340)
    assert text["maxTextLength"] == 0, "0 = unlimited: the console grows with the run (Studio's default would cut at 128)"
    assert not text["oneLineMode"] and not text["passwordMode"] and text["text"] == ""
    assert "EVENT_BUBBLE" in text["widgetFlags"].split("|")
    assert style["text_font"] == "MONTSERRAT_24" and style["border_width"] == 1
    assert _hex(style["text_color"]) == theme["THEME_COLOR_TEXT_PRIMARY"]
    assert _hex(style["bg_color"]) == theme["THEME_COLOR_BACKGROUND"]
    assert _hex(style["border_color"]) == theme["THEME_COLOR_TRACK"]
    assert all(style[f"pad_{side}"] == 8 for side in ("left", "top", "right", "bottom"))
    code = _strip_comments((UI_SRC / "screens" / "autotune_screen.cpp").read_text(encoding="utf-8"))
    assert "lv_textarea_set_cursor_click_pos(console_textarea, false)" in code, "Studio has no cursor click property"
    assert "lv_obj_scroll_to_y(console_textarea, LV_COORD_MAX" in code


def test_autotune_result_labels_and_buttons_follow_the_old_recipe():
    widgets = _page_widgets("autotune")
    theme = theme_colors()
    message, final, previous = (widgets[i] for i in AUTOTUNE_RESULT_SLOTS.values())
    assert (message["width"], message["widthUnit"], message["longMode"]) == (280, "px", "WRAP")
    assert _hex(_local(message)["text_color"]) == theme["THEME_COLOR_TEXT_PRIMARY"]
    assert _hex(_local(previous)["text_color"]) == theme["THEME_COLOR_MUTED"]
    assert _hex(_local(final)["text_color"]) == theme["THEME_COLOR_SUCCESS"], "success colour; the failure colour is set at run time"
    for label in (message, previous):
        assert _local(label)["text_font"] == "MONTSERRAT_24" and _local(label)["text_align"] == "CENTER"
    result = widgets["autotune_result"]
    assert (result["width"], result["widthUnit"], result["heightUnit"]) == (280, "px", "content")
    assert _local(result)["align"] == "CENTER" and "SCROLLABLE" not in result["widgetFlags"].split("|")
    for name, colour in (("cancel_button", "MUTED"), ("ok_button", "SUCCESS")):
        button = widgets[f"autotune_{name}"]
        assert button["useStyle"] == "dialog_button" and button["height"] == 80
        assert _hex(_local(button)["bg_color"]) == theme[f"THEME_COLOR_{colour}"], name
        assert _local(button)["text_font"] == "MONTSERRAT_32" and _local(button)["flex_grow"] == 1
    row = widgets["autotune_button_row"]
    assert row["useStyle"] == "dialog_row" and (row["width"], row["widthUnit"], row["top"]) == (280, "px", -10)
    assert _local(row)["align"] == "BOTTOM_MID" and "SCROLLABLE" not in row["widgetFlags"].split("|")
    panel = widgets["autotune_panel"]
    assert "SCROLLABLE" not in panel["widgetFlags"].split("|") and panel["flagScrollbarMode"] == "off"
    assert [c["identifier"] for c in panel["children"]] == ["autotune_title", "autotune_console", "autotune_result", "autotune_button_row"]


def test_autotune_has_no_widget_construction_left():
    code = _strip_comments((UI_SRC / "screens" / "autotune_screen.cpp").read_text(encoding="utf-8"))
    assert "lv_textarea_create" not in code and "create_dual_button_row" not in code
    assert "lv_obj_align_to" not in code, "the console position is absolute in the project"


# --------------------------------------------------------------------------- (11) chg029 Batch 5: Ready profile page

READY_PROFILE_SLOTS = {"name_label": "ready_profile_name", "weight_label": "ready_profile_weight_font60",
                       "grind_label": "ready_profile_grind"}


def _ready_profile_function(code):
    """Body of ReadyScreen::create_profile_page()."""
    return code.split("void ReadyScreen::create_profile_page(", 1)[1].split("\n}\n", 1)[0]


def _ready_code():
    return _strip_comments((UI_SRC / "screens" / "ready_screen.cpp").read_text(encoding="utf-8"))


def test_ready_profile_page_follows_the_old_profile_label_recipe():
    widgets = _page_widgets("ready_profile")
    theme = theme_colors()
    panel = widgets["ready_profile_panel"]
    main = _local(panel)
    assert (panel["width"], panel["widthUnit"], panel["heightUnit"]) == (100, "%", "content")
    assert main["layout"] == "FLEX" and main["flex_flow"] == "COLUMN"
    assert (main["flex_main_place"], main["flex_cross_place"], main["flex_track_place"]) == ("START", "CENTER", "CENTER")
    assert main["bg_opa"] == "LV_OPA_TRANSP" and main["border_width"] == 0
    assert all(main[key] == 0 for key in ("pad_left", "pad_top", "pad_right", "pad_bottom", "pad_row", "pad_column"))
    assert [c["identifier"] for c in panel["children"]] == list(READY_PROFILE_SLOTS.values())
    name, weight, grind = (widgets[i] for i in READY_PROFILE_SLOTS.values())
    assert (_local(name)["text_font"], _hex(_local(name)["text_color"])) == ("MONTSERRAT_32", theme["THEME_COLOR_SECONDARY"])
    assert _hex(_local(weight)["text_color"]) == theme["THEME_COLOR_TEXT_PRIMARY"]
    assert (_local(grind)["text_font"], _local(grind)["text_align"]) == ("MONTSERRAT_24", "CENTER")
    assert _hex(_local(grind)["text_color"]) == theme["THEME_COLOR_TEXT_SECONDARY"]
    assert grind["hiddenFlag"] is True and grind["longMode"] == "CLIP" and (grind["width"], grind["widthUnit"]) == (100, "%")
    # the long-press handler is attached to the weight label and the name is tapped too: both are clickable
    for label in (name, weight):
        assert label["clickableFlag"] is True and "CLICKABLE" in label["widgetFlags"].split("|")
    assert not grind.get("clickableFlag") and "CLICKABLE" not in grind["widgetFlags"].split("|")


def test_ready_profile_page_equals_the_edit_profile_block():
    """The Edit screen's profile block is the same recipe; both must stay in step (the two screens show one profile)."""
    ready, edit = _page_widgets("ready_profile"), _page_widgets("edit")
    pairs = (("ready_profile_panel", "edit_profile_block"), ("ready_profile_name", "edit_profile"),
             ("ready_profile_weight_font60", "edit_weight_font60"), ("ready_profile_grind", "edit_grind"))
    for ready_id, edit_id in pairs:
        assert _local(ready[ready_id]) == _local(edit[edit_id]), (ready_id, edit_id)


def test_ready_screen_instantiates_the_page_once_per_tab_and_copies_slots_at_once():
    code = _ready_code()
    assert len(re.findall(r"\bcreate_screen_ready_profile\s*\(", code)) == 1
    body = _ready_profile_function(code)
    assert body.index("create_screen_ready_profile(") < body.index("adopt_eez_panel(")
    assert re.search(r"adopt_eez_panel\(\s*objects\.ready_profile\s*,\s*objects\.ready_profile_panel\s*,\s*parent\s*\)", body)
    copies = {m.group(1): m.group(2) for m in re.finditer(r"lv_obj_t\*\s+(\w+)\s*=\s*objects\.(ready_profile_\w+)\s*;", body)}
    assert copies == READY_PROFILE_SLOTS, copies
    # `objects` is overwritten by the next tab's call: nothing may read it outside this function after the copies
    outside = code.replace(body, "")
    assert "objects.ready_profile" not in outside
    last_copy = max(body.index(f"= objects.{ident};") for ident in READY_PROFILE_SLOTS.values())
    assert "objects.ready_profile" not in body[last_copy + 40:], "read a slot after the copies"
    assert re.search(r"weight_labels\[profile_index\]\s*=\s*weight_label\s*;", body)
    assert re.search(r"grind_labels\[profile_index\]\s*=\s*grind_label\s*;", body)


def test_ready_screen_builds_only_the_tabs_in_cpp():
    assert WIDGET_CREATE_ALLOWLIST["ready_screen.cpp"] == {"lv_obj_create", "lv_tabview_create", "lv_label_create"}
    code = _ready_code()
    assert "create_profile_label" not in code
    # exactly the three constructions that remain in C++ (the screen, the tabview, one info label per tab), no more
    for create in sorted(WIDGET_CREATE_ALLOWLIST["ready_screen.cpp"]):
        assert len(re.findall(rf"\b{create}\s*\(", code)) == 1, f"{create} must appear exactly once in ready_screen.cpp"
    body = _ready_profile_function(code)
    assert not WIDGET_CREATE.search(body), "the profile page is built by the project, not in create_profile_page()"
    style_calls = {m.group(1) for m in STYLE_CALL.finditer(body)}
    # the 60 pt font (F-B) and the tab's own flex layout (the tab is a LVGL tabview page, not part of the project)
    assert style_calls == {"lv_obj_set_style_text_font", "lv_obj_set_style_pad_gap"}, f"fix-ups: {sorted(style_calls)}"
    assert re.search(r"lv_obj_set_style_text_font\(\s*weight_label\s*,\s*&lv_font_montserrat_60\s*,", body)
    # tab labels stay in create(), the grind line toggle stays hand-written
    assert 'tab_names[USER_PROFILE_COUNT] = {"Single", "Double", "Custom", "Profile"}' in code
    assert "lv_obj_is_hidden(label) == show_line" in code


def test_ready_profile_page_leaves_clickability_to_the_project():
    body = _ready_profile_function(_ready_code())
    assert "lv_obj_set_clickable" not in body, "the name and weight labels are clickable in the project"
