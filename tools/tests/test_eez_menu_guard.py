"""Guard for the Menu under EEZ control (chg029 addendum M, plan-menu.md "Design").

Host only. The rules are pure functions over text and project JSON, tested against small fixtures (including
mutation tests); the real-tree checks switch on once the menu pages and `menu_bindings.cpp` exist and skip with a
reason until then. The page/prefix framework itself (PAGE_PREFIXES, adopt pattern, widget-construction ban) lives in
test_eez_generated_guard.py; this file reuses it for the menu pages.

Rules (numbers as in plan-menu.md):
 1. every enumerator of ToggleSetting/SliderSetting/RadioSetting has a `case` in toggle_slot/slider_slot/radio_slot
    that returns `objects.<id>`; no `default` (-Wswitch stays a backstop). An enumerator whose page is not an
    EEZ page yet is listed in PENDING_BINDINGS and returns `nullptr` (remove it from the list when its page converts)
 2. the identifier exists in the project with the right type and name (`<page>_sw_|_sl_|_rg_<enum_lower>`; toggle and
    slider have a `_label` slot, and slider_label_slot() returns exactly that one; radio: container whose children are
    exactly `count` buttons named `<id>_opt<i>`)
 3. Studio static text of table-bound labels equals the table text ("edit the table, not Studio")
 4. reverse: functional-looking identifiers (`_sw_ _sl_ _rg_ _btn _row_`) are referenced as `objects.<id>` in C++
 5. every `objects.menu_*` reference in C++ exists in the project
 6. `kMainRows[]` has exactly one entry per `menu_main_row_*` row
 7. converted menu page files build no widgets (lv_*_create, create_* helpers); after M1 no lv_menu_ /
    LV_DEPRECATIONS_IGNORE in them; each create_screen_menu_* is called once
 8. the generic page rules (registry, one panel per page, prefixes, root panel overrides, adopt call) hold for the
    menu pages
 9. mutation tests for each rule (below)

Maintenance: the helper-builder ban reads the `create_*` declarations of gen.HELPER_HEADERS; a new builder header, or
a static/inline helper in a .cpp that wraps lv_*_create, must be added there (or built in the project instead).
"""

import copy
import json
import re
import sys
from pathlib import Path

import pytest

TESTS_DIR = Path(__file__).resolve().parent
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))
import test_eez_generated_guard as gen  # noqa: E402

ROOT = gen.ROOT
UI_SRC = gen.UI_SRC
TABLE_H = ROOT / "src" / "system" / "menu_setting_table.h"
TABLE_CPP = ROOT / "src" / "system" / "menu_setting_table.cpp"
BINDINGS_CPP = UI_SRC / "screens" / "menu_bindings.cpp"
MENU_NAV_H = UI_SRC / "screens" / "menu_nav.h"
MENU_SCREEN_CPP = UI_SRC / "screens" / "menu_screen.cpp"
# The K1 fallback (lv_menu kept as host) is declared with this comment in menu_screen.cpp; otherwise menu_frame needs MenuNav
K1_MARKER = "// EEZ-MENU-K1"

MENU_PREFIXES = gen.MENU_PAGE_PREFIXES

# kind -> (enum, binding function, identifier infix, widget type, table array)
KINDS = {
    "toggle": ("ToggleSetting", "toggle_slot", "sw", "LVGLSwitchWidget", "kToggleDefs"),
    "slider": ("SliderSetting", "slider_slot", "sl", "LVGLSliderWidget", "kSliderDefs"),
    "radio": ("RadioSetting", "radio_slot", "rg", "LVGLContainerWidget", "kRadioDefs"),
}

# Enumerators whose page is not an EEZ page yet (their case returns `nullptr`; a hand-built page creates the widget).
# Empty since M3 (Bluetooth and Logs & Data were the last): every table row sits on an EEZ page. The mechanism stays
# (fixture tests below) for a row added before its page converts; an entry must be removed in the batch that converts it.
PENDING_BINDINGS = {
    "toggle": set(),
    "slider": set(),
    "radio": set(),
}
NULLPTR = "nullptr"
LABEL_SLOT_FUNC = "slider_label_slot"

FUNCTIONAL_ID = re.compile(r"_(sw|sl|rg)_|_btn(_|$)|_row_")
# Sub-widgets of a functional widget (text slots, radio options) are reached through it; rules 2/3 check their existence
SUBWIDGET_ID = re.compile(r"(_rg_\w+_opt\d+)(_\w+)?$|(_label|_text|_icon|_chevron)$")
OBJECTS_REF = re.compile(r"\bobjects\.(menu_\w+)")
MAIN_ROW_ID = re.compile(r"menu_main_row_\w+$")


# --------------------------------------------------------------------------- text helpers

def strip_comments(text):
    return gen._strip_comments(text)


def enum_names(header_text, enum_name):
    """Enumerators of `enum class <enum_name>` without COUNT, in order."""
    code = strip_comments(header_text)
    match = re.search(rf"enum\s+class\s+{enum_name}\b[^{{]*\{{(.*?)\}}", code, re.S)
    assert match, f"enum {enum_name} not found"
    names = []
    for item in match.group(1).split(","):
        item = item.strip()
        if not item:
            continue
        name = re.match(r"\w+", item).group(0)
        if name != "COUNT":
            names.append(name)
    return names


def _matching_brace(text, open_index):
    """Index of the `}` closing the `{` at open_index (string literals skipped)."""
    depth = 0
    i = open_index
    while i < len(text):
        ch = text[i]
        if ch == '"':
            i += 1
            while i < len(text) and text[i] != '"':
                i += 2 if text[i] == "\\" else 1
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    raise AssertionError("unbalanced braces")


def function_body(code, name):
    match = re.search(rf"\b{name}\s*\([^)]*\)\s*(?:const\s*)?(?:noexcept\s*)?\{{", code)
    if not match:
        return None
    start = match.end() - 1
    return code[start + 1:_matching_brace(code, start)]


def binding_cases(binding_text, func, enum_name=None):
    """(`{enumerator: identifier or None}`, has_default) from the switch inside `func`; (None, False, []) if absent;
    the third item lists cases of another enum type than `enum_name`."""
    body = function_body(strip_comments(binding_text), func)
    if body is None:
        return None, False, []
    has_default = bool(re.search(r"\bdefault\s*:", body))
    labels = list(re.finditer(r"\bcase\s+(\w+)::(\w+)\s*:", body))
    cases = {}
    wrong_type = []
    for index, label in enumerate(labels):
        end = labels[index + 1].start() if index + 1 < len(labels) else len(body)
        segment = body[label.end():end]
        ret = re.match(r"\s*\{?\s*return\s+(?:objects\.(\w+)|(nullptr))\s*;", segment)
        cases[label.group(2)] = (ret.group(1) or NULLPTR) if ret else None
        if enum_name and label.group(1) != enum_name:
            wrong_type.append(f"{label.group(1)}::{label.group(2)}")
    return cases, has_default, wrong_type


def _top_level_groups(text):
    """Inner text of each depth-1 `{...}` group of an initialiser list body."""
    groups = []
    i = 0
    while i < len(text):
        if text[i] == "{":
            end = _matching_brace(text, i)
            groups.append(text[i + 1:end])
            i = end
        i += 1
    return groups


def table_texts(table_cpp_text, kind):
    """Per enumerator: toggle/slider -> row label string; radio -> ([option labels], count)."""
    array = KINDS[kind][4]
    code = strip_comments(table_cpp_text)
    match = re.search(rf"\b{array}\s*\[[^\]]*\]\s*=\s*\{{", code)
    assert match, f"{array} not found"
    start = match.end() - 1
    entries = _top_level_groups(code[start + 1:_matching_brace(code, start)])
    out = []
    for entry in entries:
        if kind == "radio":
            inner = _top_level_groups(entry)[0]
            labels = re.findall(r'"((?:\\.|[^"\\])*)"', inner)
            count = int(re.search(r"\}\s*,\s*(\d+)", entry).group(1))
            out.append((labels, count))
        else:
            out.append(re.search(r'"((?:\\.|[^"\\])*)"', entry).group(1))
    return out


# --------------------------------------------------------------------------- project helpers

def project_widgets(data):
    """{identifier: (page name, widget node)} for every named widget below the page roots (all pages)."""
    found = {}

    def walk(node, page):
        for child in node.get("children", []):
            ident = child.get("identifier")
            if ident:
                found[ident] = (page, child)
            walk(child, page)

    for page in data["userPages"]:
        for screen in page["components"]:
            walk(screen, page["name"])
    return found


def menu_page_names(data):
    return [p["name"] for p in data["userPages"] if p["name"] in MENU_PREFIXES]


def _label_text(node):
    return node.get("text") if node.get("textType", "literal") == "literal" else None


# --------------------------------------------------------------------------- rules 1-3

def binding_problems(enums_h, binding_text, table_cpp_text, data, pending=None):
    pending = pending or {}
    problems = []
    widgets = project_widgets(data)
    for kind, (enum_name, func, infix, widget_type, _) in KINDS.items():
        enumerators = enum_names(enums_h, enum_name)
        texts = table_texts(table_cpp_text, kind)
        if len(texts) != len(enumerators):
            problems.append(f"{kind}: table has {len(texts)} entries for {len(enumerators)} enumerators")
            continue
        cases, has_default, wrong_type = binding_cases(binding_text, func, enum_name)
        if cases is None:
            problems.append(f"{func}() not found in menu_bindings.cpp")
            continue
        for foreign in wrong_type:
            problems.append(f"{func}(): case {foreign} is not of type {enum_name}")
        if has_default:
            problems.append(f"{func}(): `default:` hides a missing case from -Wswitch")
        for extra in sorted(set(cases) - set(enumerators) - {"COUNT"}):
            problems.append(f"{func}(): case {extra} is not an enumerator of {enum_name}")
        for stale in sorted(pending.get(kind, set()) - set(enumerators)):
            problems.append(f"PENDING_BINDINGS lists {stale}, which is not an enumerator of {enum_name}")
        label_cases = None
        if kind == "slider":
            label_cases, label_default, label_wrong = binding_cases(binding_text, LABEL_SLOT_FUNC, enum_name)
            if label_cases is None:
                problems.append(f"{LABEL_SLOT_FUNC}() not found in menu_bindings.cpp")
            else:
                if label_default:
                    problems.append(f"{LABEL_SLOT_FUNC}(): `default:` hides a missing case from -Wswitch")
                problems.extend(f"{LABEL_SLOT_FUNC}(): case {foreign} is not of type {enum_name}" for foreign in label_wrong)
        for name, text in zip(enumerators, texts):
            ident = cases.get(name)
            if name not in cases:
                problems.append(f"{func}(): no case for {enum_name}::{name}")
                continue
            if name in pending.get(kind, set()):
                if ident != NULLPTR:
                    problems.append(f"{func}(): {enum_name}::{name} is pending (hand-built page) but does not `return nullptr;`")
                if label_cases is not None and label_cases.get(name) != NULLPTR:
                    problems.append(f"{LABEL_SLOT_FUNC}(): pending {enum_name}::{name} must `return nullptr;`")
                continue
            if ident is None:
                problems.append(f"{func}(): case {name} does not `return objects.<id>;`")
                continue
            if ident == NULLPTR:
                problems.append(f"{func}(): case {name} returns nullptr but is not in PENDING_BINDINGS")
                continue
            problems.extend(_widget_problems(kind, name, ident, text, infix, widget_type, widgets))
            if label_cases is not None and label_cases.get(name) != f"{ident}_label":
                problems.append(f"{LABEL_SLOT_FUNC}(): case {name} must `return objects.{ident}_label;`")
    return problems


def _widget_problems(kind, enumerator, ident, text, infix, widget_type, widgets):
    problems = []
    if ident not in widgets:
        return [f"{enumerator}: objects.{ident} is not in the project"]
    page, node = widgets[ident]
    if node["type"] != widget_type:
        problems.append(f"{ident}: is {node['type']}, {kind} needs {widget_type}")
    if page not in MENU_PREFIXES:
        problems.append(f"{ident}: sits on page {page!r}, not a menu page")
    elif ident != f"{MENU_PREFIXES[page]}_{infix}_{enumerator.lower()}":
        problems.append(f"{ident}: expected name {MENU_PREFIXES[page]}_{infix}_{enumerator.lower()}")
    label = widgets.get(f"{ident}_label")
    if kind != "radio" and (label is None or label[1]["type"] != "LVGLLabelWidget"):
        problems.append(f"{ident}: missing label slot {ident}_label")
    if kind == "radio":
        option_labels, count = text
        buttons = [c for c in node.get("children", []) if c["type"] == "LVGLButtonWidget"]
        if len(buttons) != count:
            problems.append(f"{ident}: {len(buttons)} button children, table has {count} options")
        if len(node.get("children", [])) != len(buttons):
            problems.append(f"{ident}: every child of a radio group must be an option button (attach_radio_group reads children 0..n-1)")
        for index, button in enumerate(buttons):
            if button.get("identifier") != f"{ident}_opt{index}":
                problems.append(f"{ident}: option {index} must be named {ident}_opt{index}")
            texts = [_label_text(c) for c in button.get("children", []) if c["type"] == "LVGLLabelWidget"]
            if index < len(option_labels) and texts[:1] != [option_labels[index]]:
                problems.append(f"{ident}_opt{index}: text {texts[:1]} != table {option_labels[index]!r}")
    elif label is not None and _label_text(label[1]) != text:
        problems.append(f"{ident}_label: Studio text {_label_text(label[1])!r} != table {text!r} (edit the table)")
    return problems


# --------------------------------------------------------------------------- rules 4-6

def _is_subwidget(ident, widgets):
    """A text slot or radio option whose parent identifier (suffix stripped) exists in the project."""
    match = SUBWIDGET_ID.search(ident)
    if not match:
        return False
    if match.group(3):  # `<id>_label` etc.
        parent = ident[:match.start(3)]
    elif match.group(2):  # `<rg>_opt<i>_<name>`: child of the option button
        parent = ident[:match.end(1)]
    else:  # `<rg>_opt<i>`: child of the radio group
        parent = re.sub(r"_opt\d+$", "", ident)
    return parent in widgets


def orphan_problems(data, cpp_texts):
    """Functional identifiers without an `objects.<id>` reference in C++."""
    referenced = set()
    for text in cpp_texts:
        referenced.update(OBJECTS_REF.findall(strip_comments(text)))
    problems = []
    widgets = project_widgets(data)
    for ident in sorted(widgets):
        if widgets[ident][0] not in MENU_PREFIXES:  # the other converted screens (Edit, Calibration, ...) have their own getters
            continue
        if not FUNCTIONAL_ID.search(ident) or _is_subwidget(ident, widgets):
            continue
        if ident not in referenced:
            problems.append(f"{ident}: functional widget never referenced as objects.{ident} in C++")
    return problems


def reference_problems(data, cpp_texts):
    known = set(project_widgets(data)) | {p["name"] for p in data["userPages"]}
    known |= {f"{prefix}_panel" for prefix in MENU_PREFIXES.values()}
    problems = []
    for text in cpp_texts:
        for ref in sorted(set(OBJECTS_REF.findall(strip_comments(text)))):
            if ref not in known:
                problems.append(f"objects.{ref} is not in the project")
    return problems


def main_rows_problems(data, rows_source_text):
    code = strip_comments(rows_source_text)
    match = re.search(r"\bkMainRows\s*\[[^\]]*\]\s*=\s*\{", code)
    if not match:
        return ["kMainRows[] not found"]
    start = match.end() - 1
    body = code[start + 1:_matching_brace(code, start)]
    listed = re.findall(r"\bobjects\.(menu_main_row_\w+)", body)
    rows = sorted(
        ident
        for ident, (page, node) in project_widgets(data).items()
        if page == "menu_main" and MAIN_ROW_ID.match(ident) and node["type"] in ("LVGLButtonWidget", "LVGLContainerWidget")
    )
    problems = []
    for ident in sorted(set(rows) - set(listed)):
        problems.append(f"{ident}: row has no entry in kMainRows[]")
    for ident in sorted(set(listed) - set(rows)):
        problems.append(f"kMainRows[] lists {ident}, which is not a row of the project")
    for ident in sorted({i for i in listed if listed.count(i) > 1}):
        problems.append(f"kMainRows[] lists {ident} more than once")
    return problems


# --------------------------------------------------------------------------- rule 7

MENU_API = re.compile(r"\blv_menu_\w+|\bLV_DEPRECATIONS_IGNORE\w*")


def menu_file_problems(files, helper_names=None, nav_replaced=False):
    problems = gen.widget_construction_problems(files, helper_names)
    if nav_replaced:
        for path in files:
            for match in MENU_API.finditer(strip_comments(path.read_text(encoding="utf-8"))):
                problems.append(f"{path.name}: {match.group(0)} (lv_menu is replaced by MenuNav)")
    return problems


def create_call_problems(sources, pages):
    """`create_screen_<page>()` must be called exactly once across `sources` ({name: text}) for each present page."""
    problems = []
    for page in pages:
        count = sum(len(re.findall(rf"\bcreate_screen_{page}\s*\(", strip_comments(t))) for t in sources.values())
        if count != 1:
            problems.append(f"create_screen_{page}() is called {count} times, expected once")
    return problems


# --------------------------------------------------------------------------- fixtures

ENUMS_H = """
enum class ToggleSetting : unsigned char {
    ALPHA,   // first
    BETA_ONE,
    COUNT
};
enum class SliderSetting : unsigned char { LEVEL, COUNT };
enum class RadioSetting : unsigned char { MODE, COUNT };
"""

TABLE_FIXTURE_CPP = """
const ToggleSettingDef kToggleDefs[TOGGLE_SETTING_COUNT] = {
    {"Alpha", &UiSettings::a, &UiSettings::set_a, "on", "off", ToggleAfter::NONE},
    {"Beta", &UiSettings::b, &UiSettings::set_b, "on", "off", ToggleAfter::NONE},
};
const SliderSettingDef kSliderDefs[SLIDER_SETTING_COUNT] = {
    {"Level", THEME_COLOR_ACCENT, 0, 100, load, clamp, label, store, nullptr, SliderAfter::NONE, "Level set to"},
};
const RadioSettingDef kRadioDefs[RADIO_SETTING_COUNT] = {
    {{"Weight", "Time", nullptr}, 2, 0, 135, 100},
};
"""

BINDING_FIXTURE_CPP = """
lv_obj_t* toggle_slot(ToggleSetting id) {
    switch (id) {
        case ToggleSetting::ALPHA: return objects.menu_grind_sw_alpha;
        case ToggleSetting::BETA_ONE: return objects.menu_grind_sw_beta_one;
        case ToggleSetting::COUNT: break;
    }
    return nullptr;
}
lv_obj_t* slider_slot(SliderSetting id) {
    switch (id) {
        case SliderSetting::LEVEL: return objects.menu_display_sl_level;
        case SliderSetting::COUNT: break;
    }
    return nullptr;
}
lv_obj_t* slider_label_slot(SliderSetting id) {
    switch (id) {
        case SliderSetting::LEVEL: return objects.menu_display_sl_level_label;
        case SliderSetting::COUNT: break;
    }
    return nullptr;
}
lv_obj_t* radio_slot(RadioSetting id) {
    switch (id) {
        case RadioSetting::MODE: return objects.menu_grind_rg_mode;
        case RadioSetting::COUNT: break;
    }
    return nullptr;
}
"""


def _w(wtype, ident=None, children=None, text=None):
    node = {"type": wtype, "children": children or []}
    if ident:
        node["identifier"] = ident
    if text is not None:
        node["text"] = text
        node["textType"] = "literal"
    return node


def _page(name, content):
    panel = _w("LVGLContainerWidget", f"{name}_panel", content)
    panel["localStyles"] = {"definition": {"MAIN": {"DEFAULT": {
        k: 0 for k in ("border_width", "bg_opa", "pad_left", "pad_top", "pad_right", "pad_bottom")}}}}
    return {"name": name, "components": [{"type": "LVGLScreenWidget", "children": [panel]}]}


def project_fixture():
    grind = [
        _w("LVGLSwitchWidget", "menu_grind_sw_alpha"),
        _w("LVGLLabelWidget", "menu_grind_sw_alpha_label", text="Alpha"),
        _w("LVGLSwitchWidget", "menu_grind_sw_beta_one"),
        _w("LVGLLabelWidget", "menu_grind_sw_beta_one_label", text="Beta"),
        _w("LVGLContainerWidget", "menu_grind_rg_mode", [
            _w("LVGLButtonWidget", "menu_grind_rg_mode_opt0",
               [_w("LVGLLabelWidget", "menu_grind_rg_mode_opt0_text", text="Weight")]),
            _w("LVGLButtonWidget", "menu_grind_rg_mode_opt1",
               [_w("LVGLLabelWidget", "menu_grind_rg_mode_opt1_text", text="Time")]),
        ]),
    ]
    display = [
        _w("LVGLSliderWidget", "menu_display_sl_level"),
        _w("LVGLLabelWidget", "menu_display_sl_level_label", text="Level"),
    ]
    main = [
        _w("LVGLButtonWidget", "menu_main_row_info", [_w("LVGLLabelWidget", "menu_main_row_info_text", text="Info")]),
        _w("LVGLButtonWidget", "menu_main_row_wifi", [_w("LVGLLabelWidget", "menu_main_row_wifi_text", text="WiFi")]),
    ]
    return {"userPages": [_page("menu_grind", grind), _page("menu_display", display), _page("menu_main", main)]}


ROWS_FIXTURE = "static const Row kMainRows[] = {\n  {objects.menu_main_row_info, MenuPage::INFO},\n  {objects.menu_main_row_wifi, MenuPage::WIFI},\n};\n"
CPP_FIXTURE = [BINDING_FIXTURE_CPP, ROWS_FIXTURE]
HELPERS = {"create_button", "create_toggle_row", "create_menu_item"}


def _problems(binding=BINDING_FIXTURE_CPP, table=TABLE_FIXTURE_CPP, data=None, pending=None):
    return binding_problems(ENUMS_H, binding, table, data or project_fixture(), pending)


# --------------------------------------------------------------------------- fixture tests: parsers

def test_enum_parser_drops_count_and_comments():
    assert enum_names(ENUMS_H, "ToggleSetting") == ["ALPHA", "BETA_ONE"]
    assert enum_names(ENUMS_H, "RadioSetting") == ["MODE"]


def test_table_parser_reads_labels_and_radio_options():
    assert table_texts(TABLE_FIXTURE_CPP, "toggle") == ["Alpha", "Beta"]
    assert table_texts(TABLE_FIXTURE_CPP, "slider") == ["Level"]
    assert table_texts(TABLE_FIXTURE_CPP, "radio") == [(["Weight", "Time"], 2)]


def test_real_table_parses_and_matches_enums():
    """The parser works on the real table now, so rules 1-3 start from a trusted input."""
    header = TABLE_H.read_text(encoding="utf-8")
    table = TABLE_CPP.read_text(encoding="utf-8")
    for kind, (enum_name, *_rest) in KINDS.items():
        assert len(table_texts(table, kind)) == len(enum_names(header, enum_name)) > 0, kind
    assert all(1 <= count <= 3 and len(labels) == count for labels, count in table_texts(table, "radio"))


# --------------------------------------------------------------------------- rules 1-3 fixtures + mutations

def test_fixture_is_clean():
    assert _problems() == []


def test_rule1_missing_case_is_caught():
    broken = BINDING_FIXTURE_CPP.replace("        case ToggleSetting::BETA_ONE: return objects.menu_grind_sw_beta_one;\n", "")
    assert any("no case for ToggleSetting::BETA_ONE" in p for p in _problems(binding=broken))


def test_rule1_default_label_is_caught():
    broken = BINDING_FIXTURE_CPP.replace("case SliderSetting::COUNT: break;", "default: break;")
    assert any("default" in p for p in _problems(binding=broken))


def test_rule1_case_without_return_and_unknown_case_are_caught():
    broken = BINDING_FIXTURE_CPP.replace("case RadioSetting::MODE: return objects.menu_grind_rg_mode;",
                                         "case RadioSetting::MODE: break;")
    assert any("does not `return objects" in p for p in _problems(binding=broken))
    extra = BINDING_FIXTURE_CPP.replace("case SliderSetting::COUNT: break;",
                                        "case SliderSetting::COUNT: break;\n        case SliderSetting::GHOST: return objects.menu_display_sl_ghost;")
    assert any("GHOST" in p for p in _problems(binding=extra))


def test_rule1_missing_function_is_caught():
    assert any("radio_slot() not found" in p for p in _problems(binding="lv_obj_t* toggle_slot(ToggleSetting id){}"))


def test_rule1_commented_out_case_does_not_count():
    broken = BINDING_FIXTURE_CPP.replace("case SliderSetting::LEVEL: return objects.menu_display_sl_level;",
                                         "// case SliderSetting::LEVEL: return objects.menu_display_sl_level;")
    assert any("no case for SliderSetting::LEVEL" in p for p in _problems(binding=broken))


def test_rule2_identifier_not_in_project_is_caught():
    broken = BINDING_FIXTURE_CPP.replace("menu_display_sl_level;", "menu_display_sl_missing;")
    assert any("not in the project" in p for p in _problems(binding=broken))


def test_rule2_wrong_widget_type_and_wrong_name_are_caught():
    data = project_fixture()
    project_widgets(data)["menu_display_sl_level"][1]["type"] = "LVGLSwitchWidget"
    assert any("needs LVGLSliderWidget" in p for p in _problems(data=data))
    renamed = BINDING_FIXTURE_CPP.replace("menu_grind_sw_alpha;", "menu_grind_sw_beta_one;")
    assert any("expected name menu_grind_sw_alpha" in p for p in _problems(binding=renamed))


def test_rule2_missing_label_slot_is_caught():
    data = project_fixture()
    page = data["userPages"][1]["components"][0]["children"][0]
    page["children"] = [c for c in page["children"] if c.get("identifier") != "menu_display_sl_level_label"]
    assert any("missing label slot" in p for p in _problems(data=data))


def test_rule2_radio_button_count_and_names_are_caught():
    data = project_fixture()
    group = project_widgets(data)["menu_grind_rg_mode"][1]
    group["children"].pop()
    assert any("1 button children, table has 2" in p for p in _problems(data=data))
    data = project_fixture()
    project_widgets(data)["menu_grind_rg_mode"][1]["children"][1]["identifier"] = "menu_grind_rg_mode_second"
    assert any("must be named menu_grind_rg_mode_opt1" in p for p in _problems(data=data))


def test_rule2_non_menu_page_is_caught():
    data = project_fixture()
    data["userPages"][1]["name"] = "ota_update_failed"
    assert any("not a menu page" in p for p in _problems(data=data))


def test_rule3_toggle_slider_and_radio_text_must_equal_table():
    for ident, new in (("menu_grind_sw_alpha_label", "Alfa"), ("menu_display_sl_level_label", "Lvl"),
                       ("menu_grind_rg_mode_opt1_text", "Zeit")):
        data = project_fixture()
        project_widgets(data)[ident][1]["text"] = new
        assert any(ident.replace("_label", "").replace("_text", "") in p and "table" in p for p in _problems(data=data)), ident


def test_rule3_table_change_without_studio_change_is_caught():
    changed = TABLE_FIXTURE_CPP.replace('{"Alpha"', '{"Alpha!"')
    assert any("Alpha!" in p for p in _problems(table=changed))


def test_rule3_non_literal_text_does_not_pass():
    data = project_fixture()
    project_widgets(data)["menu_grind_sw_alpha_label"][1]["textType"] = "expression"
    assert any("menu_grind_sw_alpha_label" in p for p in _problems(data=data))


# --------------------------------------------------------------------------- rules 4-6 fixtures + mutations

def test_rule4_fixture_clean_and_orphan_caught():
    data = project_fixture()
    extra = project_widgets(data)["menu_grind_sw_alpha"][1]
    assert orphan_problems(data, CPP_FIXTURE) == []
    assert any("menu_grind_sw_alpha" in p for p in orphan_problems(data, [BINDING_FIXTURE_CPP.replace(
        "case ToggleSetting::ALPHA: return objects.menu_grind_sw_alpha;", "")]))
    assert extra  # fixture node exists


def test_rule4_new_unreferenced_functional_widget_is_caught():
    data = project_fixture()
    data["userPages"][0]["components"][0]["children"][0]["children"].append(
        _w("LVGLButtonWidget", "menu_grind_btn_secret"))
    data["userPages"][0]["components"][0]["children"][0]["children"].append(
        _w("LVGLLabelWidget", "menu_grind_description", text="decorative: not functional"))
    problems = orphan_problems(data, CPP_FIXTURE)
    assert problems == ["menu_grind_btn_secret: functional widget never referenced as objects.menu_grind_btn_secret in C++"]


def test_rule4_reference_in_a_comment_does_not_count():
    assert orphan_problems(project_fixture(), ["// objects.menu_grind_sw_alpha\n" + BINDING_FIXTURE_CPP.replace(
        "return objects.menu_grind_sw_alpha;", "return nullptr;") + ROWS_FIXTURE])


def test_rule5_unknown_reference_is_caught_and_pages_and_panels_are_known():
    data = project_fixture()
    assert reference_problems(data, CPP_FIXTURE + ["adopt(objects.menu_main, objects.menu_main_panel);"]) == []
    assert reference_problems(data, ["x = objects.menu_grind_sw_typo;"]) == ["objects.menu_grind_sw_typo is not in the project"]
    assert reference_problems(data, ["x = objects.confirm_ok;"]) == []  # non-menu references are the page guard's job


def test_rule6_rows_match_kmainrows():
    data = project_fixture()
    assert main_rows_problems(data, ROWS_FIXTURE) == []
    missing = ROWS_FIXTURE.replace("  {objects.menu_main_row_wifi, MenuPage::WIFI},\n", "")
    assert any("menu_main_row_wifi: row has no entry" in p for p in main_rows_problems(data, missing))
    extra = ROWS_FIXTURE.replace("};", "  {objects.menu_main_row_ghost, MenuPage::INFO},\n};")
    assert any("menu_main_row_ghost" in p for p in main_rows_problems(data, extra))
    dup = ROWS_FIXTURE.replace("};", "  {objects.menu_main_row_info, MenuPage::INFO},\n};")
    assert any("more than once" in p for p in main_rows_problems(data, dup))
    assert main_rows_problems(data, "int x;") == ["kMainRows[] not found"]


# --------------------------------------------------------------------------- rule 7 fixtures + mutations

def _src(tmp_path, name, body):
    path = tmp_path / name
    path.write_text(body, encoding="utf-8")
    return path


def test_rule7_widget_helpers_and_lv_create_are_caught(tmp_path):
    clean = _src(tmp_path, "menu_a.cpp", "void f(){ create_screen_menu_info(); set_label_text_if_changed(l, \"x\"); }")
    assert menu_file_problems([clean], HELPERS) == []
    for body in ("lv_label_create(p);", "create_toggle_row(p, \"x\", &o);", "create_menu_item (p, \"x\");"):
        assert menu_file_problems([_src(tmp_path, "menu_b.cpp", f"void f(){{ {body} }}")], HELPERS), body


def test_rule7_lv_menu_and_deprecations_only_after_navigator_replaced(tmp_path):
    old = _src(tmp_path, "menu_c.cpp", "#define LV_DEPRECATIONS_IGNORE_BEGIN\nvoid f(){ lv_menu_set_page(m, p); }")
    assert menu_file_problems([old], HELPERS) == []
    problems = menu_file_problems([old], HELPERS, nav_replaced=True)
    assert len(problems) == 2, problems
    assert menu_file_problems([_src(tmp_path, "menu_d.cpp", "// lv_menu_ gone\nvoid f(){}")], HELPERS, nav_replaced=True) == []


def test_rule7_create_screen_is_called_exactly_once():
    assert create_call_problems({"a.cpp": "create_screen_menu_info();"}, ["menu_info"]) == []
    assert create_call_problems({"a.cpp": ""}, ["menu_info"])
    assert create_call_problems({"a.cpp": "create_screen_menu_info();", "b.cpp": "create_screen_menu_info ();"}, ["menu_info"])
    assert create_call_problems({"a.cpp": "// create_screen_menu_info();"}, ["menu_info"])
    assert create_call_problems({"a.cpp": "create_screen_menu_info_x();"}, ["menu_info"])


# --------------------------------------------------------------------------- rule 8 fixtures + mutations

def test_rule8_fixture_pages_pass_the_generic_page_rules():
    data = project_fixture()
    assert gen.page_structure_problems(data) == []
    assert gen.root_panel_problems(data) == []


def test_rule8_page_rules_catch_menu_mutations():
    data = project_fixture()
    data["userPages"][1]["components"][0]["children"][0]["children"][0]["identifier"] = "display_sl_level"
    assert any("lacks the prefix menu_display_" in p for p in gen.page_structure_problems(data))
    data = project_fixture()
    data["userPages"].append(copy.deepcopy(data["userPages"][0]))
    data["userPages"][-1]["name"] = "menu_unregistered"
    assert any("not in PAGE_PREFIXES" in p for p in gen.page_structure_problems(data))
    data = project_fixture()
    del data["userPages"][2]["components"][0]["children"][0]["localStyles"]["definition"]["MAIN"]["DEFAULT"]["border_width"]
    assert gen.root_panel_problems(data)


def test_rule8_menu_prefix_registry_is_the_twelve_pages():
    assert set(MENU_PREFIXES) == {
        "menu_frame", "menu_main", "menu_info", "menu_bluetooth", "menu_wifi", "menu_display",
        "menu_grind", "menu_board", "menu_scale", "menu_data", "menu_stats", "menu_diag",
    }
    assert all(gen.PAGE_PREFIXES[name] == prefix for name, prefix in MENU_PREFIXES.items())


# --------------------------------------------------------------------------- real tree (active once it exists)

def _real_menu_pages():
    return menu_page_names(gen._project())


def _real_cpp_texts():
    return [
        p.read_text(encoding="utf-8", errors="ignore")
        for p in sorted(UI_SRC.rglob("*"))
        if p.suffix in (".cpp", ".h", ".c") and gen.GENERATED not in p.parents
    ]


def _need_pages():
    if not _real_menu_pages():
        pytest.skip("no menu page in eez/ui.eez-project yet (chg029-M batch M1 adds the first)")


def _need_bindings():
    _need_pages()
    if not BINDINGS_CPP.exists():
        if any(re.search(r"_(sw|sl|rg)_", ident) for ident in project_widgets(gen._project())):
            pytest.fail("the project has table-bound widgets (_sw_/_sl_/_rg_) but src/ui/screens/menu_bindings.cpp is missing")
        pytest.skip("src/ui/screens/menu_bindings.cpp does not exist yet (chg029-M batch M2)")


def test_real_tree_bindings_rules_1_to_3():
    _need_bindings()
    problems = binding_problems(
        TABLE_H.read_text(encoding="utf-8"), BINDINGS_CPP.read_text(encoding="utf-8"),
        TABLE_CPP.read_text(encoding="utf-8"), gen._project(), PENDING_BINDINGS,
    )
    assert problems == []


def test_real_tree_no_orphan_functional_widgets_rule_4():
    _need_pages()
    assert orphan_problems(gen._project(), _real_cpp_texts()) == []


def test_real_tree_references_exist_rule_5():
    _need_pages()
    assert reference_problems(gen._project(), _real_cpp_texts()) == []


def test_real_tree_main_rows_rule_6():
    _need_pages()
    if "menu_main" not in _real_menu_pages():
        pytest.skip("page menu_main is not in the project yet")
    sources = [t for t in _real_cpp_texts() if "kMainRows" in t]
    assert len(sources) == 1, "expected exactly one source defining kMainRows[]"
    assert main_rows_problems(gen._project(), sources[0]) == []


def test_real_tree_converted_menu_files_rule_7():
    _need_pages()
    pages = _real_menu_pages()
    found = gen.converted_screen_files(pages)
    files = sorted({p for paths in found.values() for p in paths})
    assert files, "menu pages exist but no source calls create_screen_menu_*"
    assert menu_file_problems(files, nav_replaced=MENU_NAV_H.exists()) == []
    if "menu_frame" in pages and not MENU_NAV_H.exists():
        marker = MENU_SCREEN_CPP.read_text(encoding="utf-8") if MENU_SCREEN_CPP.exists() else ""
        assert K1_MARKER in marker, f"menu_frame exists but neither menu_nav.h nor `{K1_MARKER}` in menu_screen.cpp (K1 fallback)"
    sources = {
        p.relative_to(ROOT).as_posix(): p.read_text(encoding="utf-8", errors="ignore")
        for p in UI_SRC.rglob("*.cpp") if gen.GENERATED not in p.parents
    }
    assert create_call_problems(sources, pages) == []


def test_real_tree_generic_page_rules_rule_8():
    _need_pages()
    data = gen._project()
    pages = _real_menu_pages()
    only_menu = {"userPages": [p for p in data["userPages"] if p["name"] in pages]}
    assert gen.page_structure_problems(only_menu) == []
    assert gen.root_panel_problems(only_menu) == []
    assert gen.adopt_problems(pages, gen.converted_screen_files(pages)) == []


# --------------------------------------------------------------------------- M2 additions: pending pages, label slots, radio children

def test_pending_enumerator_must_return_nullptr_and_the_list_must_be_current():
    pending = {"toggle": {"BETA_ONE"}}
    hand_built = BINDING_FIXTURE_CPP.replace("return objects.menu_grind_sw_beta_one;", "return nullptr;")
    assert _problems(binding=hand_built, pending=pending) == []
    # nullptr without a PENDING entry, a PENDING entry that is bound, and a stale entry are all caught
    assert any("not in PENDING_BINDINGS" in p for p in _problems(binding=hand_built))
    assert any("is pending" in p for p in _problems(pending={"toggle": {"ALPHA"}}))
    assert any("not an enumerator" in p for p in _problems(pending={"toggle": {"GHOST"}}))


def test_slider_label_slot_must_cover_every_slider_and_return_the_label_of_the_slider():
    assert any("slider_label_slot() not found" in p for p in _problems(binding=BINDING_FIXTURE_CPP.split("lv_obj_t* slider_label_slot")[0]
                                                                         + "lv_obj_t* radio_slot" + BINDING_FIXTURE_CPP.split("lv_obj_t* radio_slot")[1]))
    wrong = BINDING_FIXTURE_CPP.replace("return objects.menu_display_sl_level_label;", "return objects.menu_display_sl_level;")
    assert any("must `return objects.menu_display_sl_level_label;`" in p for p in _problems(binding=wrong))
    missing = BINDING_FIXTURE_CPP.replace("        case SliderSetting::LEVEL: return objects.menu_display_sl_level_label;" + chr(10), "")
    assert any("slider_label_slot(): no case" in p or "must `return objects.menu_display_sl_level_label;`" in p
               for p in _problems(binding=missing))
    marker = "case SliderSetting::LEVEL: return objects.menu_display_sl_level_label;"
    with_default = BINDING_FIXTURE_CPP.replace(marker, "default: break;")
    assert with_default != BINDING_FIXTURE_CPP
    assert any("slider_label_slot(): `default:`" in p for p in _problems(binding=with_default))


def test_radio_group_children_must_all_be_option_buttons_and_needs_no_label_slot():
    assert _problems() == []  # the fixture's radio group has no label slot
    data = project_fixture()
    group = project_widgets(data)["menu_grind_rg_mode"][1]
    group["children"].append(_w("LVGLLabelWidget", "menu_grind_rg_mode_note", text="x"))
    assert any("every child of a radio group must be an option button" in p for p in _problems(data=data))


# --------------------------------------------------------------------------- review follow-ups

def test_case_of_another_enum_type_is_caught():
    mixed = BINDING_FIXTURE_CPP.replace("case ToggleSetting::BETA_ONE:", "case RadioSetting::BETA_ONE:")
    assert any("not of type ToggleSetting" in p for p in _problems(binding=mixed))


def test_rule4_subwidget_exemption_needs_an_existing_parent():
    data = project_fixture()
    data["userPages"][0]["components"][0]["children"][0]["children"].append(_w("LVGLLabelWidget", "menu_grind_sw_ghost_label", text="x"))
    assert any("menu_grind_sw_ghost_label" in p for p in orphan_problems(data, CPP_FIXTURE))
    assert orphan_problems(project_fixture(), CPP_FIXTURE) == []


def test_rule7_sources_are_keyed_by_path_not_name():
    sources = {"src/ui/a/menu_x.cpp": "create_screen_menu_info();", "src/ui/b/menu_x.cpp": "create_screen_menu_info();"}
    assert create_call_problems(sources, ["menu_info"])


def test_k1_marker_is_a_line_comment():
    assert K1_MARKER == "// EEZ-MENU-K1"
