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
OTA_SCREEN_CPP = ROOT / "src" / "ui" / "screens" / "ota_update_failed_screen.cpp"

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


def _page_children():
    data = json.loads(PROJECT.read_text(encoding="utf-8"))
    pages = data["userPages"]
    assert len(pages) == 1, [p["name"] for p in pages]
    screens = pages[0]["components"]
    assert len(screens) == 1 and screens[0]["type"] == "LVGLScreenWidget", screens
    return [(c["type"], c.get("identifier")) for c in screens[0]["children"]]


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
    theme = theme_colors()
    data = json.loads(PROJECT.read_text(encoding="utf-8"))
    for entry in data["colors"]:
        name = entry.get("name", "")
        if not name.startswith("THEME_COLOR_"):
            continue
        assert name in theme, f"{name} is not in theme.h"
        values = {int(h, 16) for h in re.findall(r"#([0-9a-fA-F]{6})\b", json.dumps(entry))}
        assert values, f"{name}: no colour value found in the project entry"
        assert values == {theme[name]}, f"{name}: project {sorted(hex(v) for v in values)} != theme.h {hex(theme[name])}"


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

def test_ota_failed_screen_adopts_the_panel():
    code = _strip_comments(OTA_SCREEN_CPP.read_text(encoding="utf-8"))
    assert re.search(r"\bcreate_screen_ota_update_failed\s*\(", code)
    assert "create_screens" not in code
    assert "objects.ota_failed_panel" in code
    assert re.search(r"lv_obj_set_parent\(\s*screen\s*,\s*lv_screen_active\(\)\s*\)", code)


# --------------------------------------------------------------------------- (6) page structure

def test_page_screen_has_only_the_panel_as_child():
    assert _page_children() == [("LVGLContainerWidget", "ota_failed_panel")]
