"""Host tests for tools/eez/export.py (chg028/chg029): flag normalisation, theme colour sync, Studio output scan.

No Studio, no PlatformIO: pure functions and temp files only.
"""

import json
import sys
import uuid
from pathlib import Path

import pytest

EEZ_DIR = Path(__file__).resolve().parent.parent / "eez"
sys.path.insert(0, str(EEZ_DIR))
try:
    import export
finally:
    sys.path.remove(str(EEZ_DIR))

ExportError = export.ExportError
F = "LV_OBJ_FLAG_"


def norm(text):
    return export.normalise_flags(text, "t.c")


# --------------------------------------------------------------------------- normalise_flags

@pytest.mark.parametrize("fn, value", [("add_flag", "true"), ("remove_flag", "false"), ("clear_flag", "false")])
def test_single_flag_maps_to_setter(fn, value):
    assert norm(f"lv_obj_{fn}(obj, {F}HIDDEN);") == f"lv_obj_set_hidden(obj, {value});"


def test_or_expansion_keeps_written_order_and_indent():
    out = norm(f"    lv_obj_add_flag(obj, {F}CLICKABLE | {F}HIDDEN | {F}SCROLLABLE);\n")
    assert out == (
        "    lv_obj_set_clickable(obj, true);\n"
        "    lv_obj_set_hidden(obj, true);\n"
        "    lv_obj_set_scrollable(obj, true);\n"
    )


def test_or_expansion_on_shared_line_fails_instead_of_changing_meaning():
    # `if (x) set_a(); set_b();` would run set_b unconditionally
    with pytest.raises(ExportError, match="shares its line|brace-less"):
        norm(f"if (x) lv_obj_remove_flag(o, {F}HIDDEN | {F}CLICKABLE);")
    with pytest.raises(ExportError, match="shares its line|brace-less"):
        norm(f"else lv_obj_add_flag(o, {F}HIDDEN | {F}SCROLL_CHAIN_HOR);")


@pytest.mark.parametrize("head", ["if (x)", "else", "else if (y)", "for (;;)", "while (z)", "do", "if (x) // c", "if (x) /* c */"])
def test_or_expansion_as_unbraced_body_on_next_line_fails(head):
    with pytest.raises(ExportError, match="brace-less"):
        norm(f"{head}\n    lv_obj_add_flag(o, {F}HIDDEN | {F}CLICKABLE);\n")


@pytest.mark.parametrize("head", ["a = 1;", "if (x) {", "}", "{", "case 1:", "#endif", "/* c */", ""])
def test_or_expansion_after_statement_or_brace_still_works(head):
    out = norm(f"{head}\n    lv_obj_add_flag(o, {F}HIDDEN | {F}CLICKABLE);\n")
    assert "lv_obj_set_hidden(o, true);\n    lv_obj_set_clickable(o, true);" in out


def test_single_flag_as_unbraced_body_is_fine():
    assert norm(f"if (x)\n    lv_obj_add_flag(o, {F}HIDDEN);\n") == "if (x)\n    lv_obj_set_hidden(o, true);\n"


def test_single_flag_on_shared_line_stays_on_one_line():
    assert norm(f"if (x) lv_obj_add_flag(o, {F}HIDDEN);") == "if (x) lv_obj_set_hidden(o, true);"
    assert norm(f"if (x) lv_obj_add_flag(o, {F}SCROLL_CHAIN);") == "if (x) lv_obj_set_scroll_chain(o, true);"


def test_scroll_chain_and_flex_in_new_track_have_setters():
    assert norm(f"lv_obj_add_flag(o, {F}SCROLL_CHAIN);") == "lv_obj_set_scroll_chain(o, true);"
    assert norm(f"lv_obj_clear_flag(o, {F}FLEX_IN_NEW_TRACK);") == "lv_obj_set_flex_in_new_track(o, false);"


@pytest.mark.parametrize("arg", [f"({F}HIDDEN)", f"(({F}HIDDEN))", f"( {F}HIDDEN )"])
def test_parenthesised_flag_args(arg):
    assert norm(f"lv_obj_add_flag(o, {arg});") == "lv_obj_set_hidden(o, true);"


def test_parenthesised_or_expression():
    out = norm(f"lv_obj_add_flag(o, ({F}HIDDEN | {F}CLICKABLE));")
    assert out == "lv_obj_set_hidden(o, true);\nlv_obj_set_clickable(o, true);"


@pytest.mark.parametrize("obj", ["objects.main", "obj->child", "&ui.panel", "objects.arr[3]", "*pp"])
def test_object_expression_is_kept(obj):
    assert norm(f"lv_obj_add_flag({obj}, {F}HIDDEN);") == f"lv_obj_set_hidden({obj}, true);"


def test_whitespace_variants_are_accepted():
    assert norm(f"lv_obj_add_flag ( o ,\n   {F}HIDDEN ) ;") == "lv_obj_set_hidden(o, true);"


def test_comments_and_strings_are_untouched():
    src = (
        f"// lv_obj_add_flag(o, {F}LAYOUT_1);\n"
        f"/* lv_obj_remove_flag(o, {F}NOPE); */\n"
        f'const char *s = "lv_obj_add_flag(o, {F}HIDDEN);";\n'
        f"/* multi\n line lv_obj_clear_flag */\n"
    )
    assert norm(src) == src


def test_code_after_comment_is_still_rewritten():
    out = norm(f"/* c */ lv_obj_add_flag(o, {F}HIDDEN); // lv_obj_add_flag(x, {F}HIDDEN);")
    assert "lv_obj_set_hidden(o, true);" in out
    assert out.endswith("// lv_obj_add_flag(x, " + F + "HIDDEN);")


def test_idempotent():
    once = norm(f"  lv_obj_add_flag(o, {F}HIDDEN | {F}CLICKABLE);\n  lv_obj_clear_flag(p, {F}SCROLLABLE);\n")
    assert norm(once) == once
    assert "_flag" not in once


def test_text_without_flags_is_unchanged():
    src = "void f(void) { lv_obj_set_hidden(o, true); lv_obj_set_size(o, 1, 2); }\n"
    assert norm(src) == src


@pytest.mark.parametrize("flag", sorted(export.FLAGS_WITHOUT_SETTER))
def test_flags_without_setter_fail_loud(flag):
    with pytest.raises(ExportError, match="no dedicated setter"):
        norm(f"lv_obj_add_flag(o, {F}{flag});")


def test_no_setter_flag_inside_or_expression_fails():
    with pytest.raises(ExportError):
        norm(f"lv_obj_add_flag(o, {F}HIDDEN | {F}USER_1);")


def test_unknown_flag_fails():
    with pytest.raises(ExportError, match="unknown flag"):
        norm(f"lv_obj_add_flag(o, {F}BOGUS);")


@pytest.mark.parametrize("arg", ["flags_var", "HIDDEN", f"{F}HIDDEN & ~{F}CLICKABLE", f"~{F}HIDDEN", f"{F}HIDDEN |", "0x1"])
def test_unparsable_flag_args_fail(arg):
    with pytest.raises(ExportError, match="cannot parse"):
        norm(f"lv_obj_add_flag(o, {arg});")


@pytest.mark.parametrize("text", [
    "lv_obj_add_flag(o, f)",  # no semicolon
    "void (*p)() = lv_obj_add_flag;",
    f"x = foo(lv_obj_remove_flag(o, {F}HIDDEN));",
    "lv_obj_clear_flag",
])
def test_bare_use_fails(text):
    with pytest.raises(ExportError):
        norm(text)


def test_error_names_the_file():
    with pytest.raises(ExportError, match="screens.c"):
        export.normalise_flags(f"lv_obj_add_flag(o, {F}BOGUS);", "screens.c")


def test_every_mapped_setter_is_emitted():
    for flag, setter in export.FLAG_SETTERS.items():
        assert norm(f"lv_obj_add_flag(o, {F}{flag});") == f"{setter}(o, true);"
    assert not set(export.FLAG_SETTERS) & export.FLAGS_WITHOUT_SETTER


# --------------------------------------------------------------------------- label long modes


@pytest.mark.parametrize("old,new", [
    ("LV_LABEL_LONG_WRAP", "LV_LABEL_LONG_MODE_WRAP"),
    ("LV_LABEL_LONG_DOT", "LV_LABEL_LONG_MODE_DOTS"),
    ("LV_LABEL_LONG_CLIP", "LV_LABEL_LONG_MODE_CLIP"),
    ("LV_LABEL_LONG_SCROLL", "LV_LABEL_LONG_MODE_SCROLL"),
    ("LV_LABEL_LONG_SCROLL_CIRCULAR", "LV_LABEL_LONG_MODE_SCROLL_CIRCULAR"),
])
def test_long_modes_are_renamed(old, new):
    assert export.normalise_long_modes(f"lv_label_set_long_mode(o, {old});") == f"lv_label_set_long_mode(o, {new});"


def test_long_modes_scroll_circular_not_split():
    out = export.normalise_long_modes("a LV_LABEL_LONG_SCROLL_CIRCULAR b LV_LABEL_LONG_SCROLL c")
    assert out == "a LV_LABEL_LONG_MODE_SCROLL_CIRCULAR b LV_LABEL_LONG_MODE_SCROLL c"


def test_long_modes_new_names_untouched():
    text = "LV_LABEL_LONG_MODE_DOTS LV_LABEL_LONG_MODE_WRAP LV_LABEL_LONG_MODE_SCROLL_CIRCULAR"
    assert export.normalise_long_modes(text) == text


def test_long_modes_second_pass_changes_nothing():
    once = export.normalise_long_modes("LV_LABEL_LONG_DOT LV_LABEL_LONG_SCROLL_CIRCULAR LV_LABEL_LONG_WRAP")
    assert export.normalise_long_modes(once) == once


# --------------------------------------------------------------------------- theme colours

THEME = """\
#pragma once
// #define THEME_COLOR_COMMENTED 0x111111
#define THEME_COLOR_BG        0x000000
#define THEME_COLOR_ACCENT    0xFF8800  // orange
    #define THEME_COLOR_TEXT 0xAbCdEf
#define THEME_OTHER 0x123456
#define THEME_COLOR_SHORT 0x123
#define THEME_COLOR_ALPHA_KEY 0x00ff00
"""


def _theme(tmp_path, text=THEME):
    path = tmp_path / "theme.h"
    path.write_text(text, encoding="utf-8")
    return path


def _project(tmp_path, themes=None, extra=None):
    data = {"settings": {}, "themes": [{"name": "Default", "colors": []}] if themes is None else themes}
    data.update(extra or {})
    path = tmp_path / "ui.eez-project"
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    return path


def test_read_theme_colors_file_order_lowercase(tmp_path):
    assert export.read_theme_colors(_theme(tmp_path)) == [
        ("THEME_COLOR_BG", "000000"),
        ("THEME_COLOR_ACCENT", "ff8800"),
        ("THEME_COLOR_TEXT", "abcdef"),
        ("THEME_COLOR_ALPHA_KEY", "00ff00"),
    ]


def test_read_theme_colors_missing_or_empty_fails(tmp_path):
    with pytest.raises(ExportError):
        export.read_theme_colors(tmp_path / "nope.h")
    with pytest.raises(ExportError, match="no THEME_COLOR"):
        export.read_theme_colors(_theme(tmp_path, "#define OTHER 0x000000\n"))


def test_sync_colors_writes_names_ids_values(tmp_path):
    project = _project(tmp_path, themes=[{"name": "A", "colors": []}, {"name": "B", "colors": ["#1"]}])
    assert export.sync_colors(project, _theme(tmp_path)) is True
    data = json.loads(project.read_text(encoding="utf-8"))
    assert [c["name"] for c in data["colors"]] == [
        "THEME_COLOR_BG", "THEME_COLOR_ACCENT", "THEME_COLOR_TEXT", "THEME_COLOR_ALPHA_KEY"
    ]
    assert [c["id"] for c in data["colors"]] == [0, 1, 2, 3]
    for theme in data["themes"]:
        assert theme["colors"] == ["#000000", "#ff8800", "#abcdef", "#00ff00"]


def test_sync_colors_objid_is_uuid5_of_name(tmp_path):
    project = _project(tmp_path)
    export.sync_colors(project, _theme(tmp_path))
    for entry in json.loads(project.read_text(encoding="utf-8"))["colors"]:
        assert entry["objID"] == str(uuid.uuid5(export.COLOR_NAMESPACE, entry["name"]))


def test_sync_colors_is_idempotent_and_deterministic(tmp_path):
    theme = _theme(tmp_path)
    first = _project(tmp_path)
    assert export.sync_colors(first, theme) is True
    snapshot = first.read_bytes()
    assert export.sync_colors(first, theme) is False
    assert first.read_bytes() == snapshot
    other = tmp_path / "other"
    other.mkdir()
    second = _project(other)
    export.sync_colors(second, theme)
    assert second.read_bytes() == snapshot


def test_sync_colors_follows_theme_changes_and_keeps_other_keys(tmp_path):
    project = _project(tmp_path, extra={"userPages": [{"name": "keep"}]})
    theme = _theme(tmp_path)
    export.sync_colors(project, theme)
    theme.write_text("#define THEME_COLOR_ONLY 0x010203\n", encoding="utf-8")
    assert export.sync_colors(project, theme) is True
    data = json.loads(project.read_text(encoding="utf-8"))
    assert [c["name"] for c in data["colors"]] == ["THEME_COLOR_ONLY"]
    assert data["themes"][0]["colors"] == ["#010203"]
    assert data["userPages"] == [{"name": "keep"}]


@pytest.mark.parametrize("content", ["not json", "{}", '{"themes": []}', '{"themes": "x"}'])
def test_sync_colors_bad_project_fails(tmp_path, content):
    project = tmp_path / "ui.eez-project"
    project.write_text(content, encoding="utf-8")
    with pytest.raises(ExportError):
        export.sync_colors(project, _theme(tmp_path))


# --------------------------------------------------------------------------- Studio output scan

OK_LINE = "Build successfully finished"
CHROMIUM = "[1234:1208/072012.020:ERROR:net\\disk_cache\\cache_util_win.cc:25] Unable to move the cache: Access denied. (0x5)"


def test_clean_output_passes():
    export.check_studio_output(f"{OK_LINE}\nNo error and no warning detected\n")


def test_chromium_error_line_is_ignored():
    export.check_studio_output(f"{CHROMIUM}\n{OK_LINE}\n")
    export.check_studio_output(f"{OK_LINE}\n  {CHROMIUM}\n")


def test_chromium_line_with_crlf_is_ignored():
    export.check_studio_output(f"{CHROMIUM}\r\n{OK_LINE}\r\n")


@pytest.mark.parametrize("line", ["Error: cannot open widget", "Unhandled error in Studio", "Some ERROR happened"])
def test_genuine_error_line_still_fails(line):
    with pytest.raises(ExportError, match="reported an error"):
        export.check_studio_output(f"{OK_LINE}\n{line}\n")


def test_genuine_error_next_to_chromium_line_still_fails():
    with pytest.raises(ExportError, match="reported an error"):
        export.check_studio_output(f"{CHROMIUM}\nUnhandled error: boom\n{OK_LINE}\n")


def test_error_line_resembling_chromium_prefix_only_in_middle_fails():
    with pytest.raises(ExportError):
        export.check_studio_output(f"{OK_LINE}\nStudio said [1234:1208/072012.020:ERROR:x] bad\n")


def test_missing_success_line_fails_even_with_only_chromium_noise():
    with pytest.raises(ExportError, match="did not report"):
        export.check_studio_output(f"{CHROMIUM}\n")
