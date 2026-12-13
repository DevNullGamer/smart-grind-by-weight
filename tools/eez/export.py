#!/usr/bin/env python3
"""Export the EEZ Studio project `eez/ui.eez-project` to `src/ui/generated/` (chg028).

    python3 tools/eez/export.py            # run EEZ Studio headless, normalise, write files + MANIFEST.json
    python3 tools/eez/export.py --check    # offline: verify the committed files against MANIFEST.json
    python3 tools/eez/export.py --sync-colors  # offline: rewrite the project's colour list from src/config/theme.h

The generated files are never edited by hand. Everything that must differ from Studio's raw output is done
here, deterministically (`normalise_text`, `normalise_includes`, `normalise_flags`, `normalise_long_modes`), so a second export is byte-identical.

Studio is located via $EEZ_STUDIO_EXE, then the default install path of the OS. The headless flag
`--build-project` is undocumented and pinned to the Studio version in EXPECTED_STUDIO_NOTE; the export fails
loudly instead of guessing when the output does not look like a successful build.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import uuid
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
PROJECT_FILE = REPO_ROOT / "eez" / "ui.eez-project"
GENERATED_DIR = REPO_ROOT / "src" / "ui" / "generated"
THEME_FILE = REPO_ROOT / "src" / "config" / "theme.h"
MANIFEST_NAME = "MANIFEST.json"
STUDIO_BUILD_MARKER = ".eez-project-build"  # Studio's own bookkeeping file, not part of the output
BUILD_TIMEOUT_S = 120
EXPECTED_STUDIO_NOTE = "EEZ Studio 0.27.1"
MANIFEST_VERSION = 1

SUCCESS_LINE = "Build successfully finished"
BENIGN_LINE = "No error and no warning detected"
ERROR_RE = re.compile(r"\berror\b", re.IGNORECASE)
# Electron/Chromium's own log lines (e.g. "[1234:1208/072012.020:ERROR:net\disk_cache\cache_util_win.cc:25] Unable to move
# the cache" when a second Studio instance holds the cache) say nothing about the build result
CHROMIUM_LOG_RE = re.compile(r"^\[\d+:\d+/[\d.]+:[A-Z]+:")

# Studio's deprecated flag calls (LVGL 9.6.0 with LV_DISABLE_API_MAPPING); see normalise_flags
# Flag name (without LV_OBJ_FLAG_) -> dedicated `void lv_obj_set_<x>(lv_obj_t *, bool)` setter. Verified against the
# dispatch body of the deprecated lv_obj_add_flag()/lv_obj_remove_flag() in the pinned LVGL 9.6.0 src/core/lv_obj.c.
FLAG_SETTERS = {
    "HIDDEN": "lv_obj_set_hidden",
    "CLICKABLE": "lv_obj_set_clickable",
    "CLICK_FOCUSABLE": "lv_obj_set_click_focusable",
    "CHECKABLE": "lv_obj_set_checkable",
    "SCROLLABLE": "lv_obj_set_scrollable",
    "SCROLL_ELASTIC": "lv_obj_set_scroll_elastic",
    "SCROLL_MOMENTUM": "lv_obj_set_scroll_momentum",
    "SCROLL_ONE": "lv_obj_set_scroll_one",
    "SCROLL_CHAIN": "lv_obj_set_scroll_chain",  # composite HOR|VER, setter exists in 9.6.0
    "SCROLL_CHAIN_HOR": "lv_obj_set_scroll_chain_hor",
    "SCROLL_CHAIN_VER": "lv_obj_set_scroll_chain_ver",
    "SCROLL_ON_FOCUS": "lv_obj_set_scroll_on_focus",
    "SCROLL_WITH_ARROW": "lv_obj_set_scroll_with_arrow",
    "SNAPPABLE": "lv_obj_set_snappable",
    "PRESS_LOCK": "lv_obj_set_press_lock",
    "EVENT_BUBBLE": "lv_obj_set_event_bubble",
    "GESTURE_BUBBLE": "lv_obj_set_gesture_bubble",
    "ADV_HITTEST": "lv_obj_set_adv_hittest",
    "IGNORE_LAYOUT": "lv_obj_set_ignore_layout",
    "FLOATING": "lv_obj_set_floating",
    "FLEX_IN_NEW_TRACK": "lv_obj_set_flex_in_new_track",  # alias of LAYOUT_1, own setter in 9.6.0
    "SEND_DRAW_TASK_EVENTS": "lv_obj_set_send_draw_task_events",
    "OVERFLOW_VISIBLE": "lv_obj_set_overflow_visible",
    "EVENT_TRICKLE": "lv_obj_set_event_trickle",
    "STATE_TRICKLE": "lv_obj_set_state_trickle",
}
# Flags with no dedicated setter (user flags stored in spec_attr): fail instead of guessing
FLAGS_WITHOUT_SETTER = {"LAYOUT_1", "LAYOUT_2", "WIDGET_1", "WIDGET_2", "USER_1", "USER_2", "USER_3", "USER_4"}

# One lexical pass: comments and string literals are kept as they are, a flag call statement is rewritten,
# any other mention of a flag function (not a plain statement) is an error.
_FLAG_TOKEN_RE = re.compile(
    r"""(?P<skip>/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*")
      | (?P<call>\blv_obj_(?P<fn>add_flag|remove_flag|clear_flag)\s*\(\s*
            (?P<obj>[^,();]+?)\s*,\s*(?P<flags>[^;]*?)\s*\)\s*;)
      | (?P<bare>\blv_obj_(?:add_flag|remove_flag|clear_flag)\b)""",
    re.S | re.X,
)
_FLAG_NAME_RE = re.compile(r"LV_OBJ_FLAG_([A-Z0-9_]+)$")


class ExportError(Exception):
    """A failure the user can act on; main() prints it and exits non-zero."""


# --------------------------------------------------------------------------- helpers

def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def normalise_text(data):
    """Bytes as LF text (Studio mixes CRLF and LF depending on the template)."""
    return data.replace(b"\r\n", b"\n").replace(b"\r", b"\n")


def normalise_includes(text):
    """Drop `#include "ui.h"`: Studio hard-codes it into styles.c, but ui.h/ui.c are not built (v8 API, ui_init())."""
    return re.sub(r'^#include "ui\.h"\n', "", text, flags=re.MULTILINE)


def _is_unbraced_body(before):
    """True if the code just before a statement is a control head (`if (c)`, `else`, `do`) without braces."""
    code = re.sub(r"/\*.*?\*/|//[^\n]*", "", before, flags=re.S).rstrip()
    if not code or code[-1] in ";{}:":
        return False
    if code.endswith(")"):
        return True
    return re.search(r"\b(else|do)$", code) is not None


def _rewrite_flag_call(match, text, name):
    value = "true" if match.group("fn") == "add_flag" else "false"
    flags_arg = match.group("flags").strip()
    while flags_arg.startswith("(") and flags_arg.endswith(")"):
        flags_arg = flags_arg[1:-1].strip()
    setters = []
    for part in flags_arg.split("|"):
        flag = _FLAG_NAME_RE.match(part.strip())
        if not flag:
            raise ExportError(f"{name}: cannot parse flag expression {match.group(0)!r}")
        if flag.group(1) in FLAGS_WITHOUT_SETTER:
            raise ExportError(f"{name}: flag LV_OBJ_FLAG_{flag.group(1)} has no dedicated setter ({match.group(0)!r})")
        if flag.group(1) not in FLAG_SETTERS:
            raise ExportError(f"{name}: unknown flag LV_OBJ_FLAG_{flag.group(1)} ({match.group(0)!r})")
        setters.append(FLAG_SETTERS[flag.group(1)])
    if len(setters) > 1 and _is_unbraced_body(text[:match.start()]):
        raise ExportError(
            f"{name}: {match.group(0)!r} is the body of a brace-less if/else/for/while/do; "
            "expanding it to several calls would change meaning"
        )
    obj = match.group("obj").strip()
    line_start = text.rfind("\n", 0, match.start()) + 1
    indent = text[line_start:match.start()]
    if indent.strip():
        if len(setters) > 1:
            # `if (c) lv_obj_add_flag(o, A | B);` would turn into `if (c) set_a(); set_b();` (meaning changed)
            raise ExportError(
                f"{name}: {match.group(0)!r} shares its line with other code and expands to {len(setters)} calls; "
                "a brace-less if/else would change meaning"
            )
        indent = ""  # statement shares its line with other code; keep the call on one line
        joiner = " "
    else:
        joiner = "\n" + indent
    return joiner.join(f"{setter}({obj}, {value});" for setter in setters)


def normalise_flags(text, name):
    """Rewrite Studio's lv_obj_add_flag/remove_flag/clear_flag calls to per-flag setters (chg029).

    `add` -> true, `remove`/`clear` -> false; `A | B` becomes one call per flag in written order; the object
    expression is kept. Comments and string literals are never touched. Flags without a dedicated setter
    (LAYOUT_*, WIDGET_*, USER_*), unknown flags and unparsable calls raise ExportError. Idempotent.
    """
    def replace(match):
        if match.group("skip") is not None:
            return match.group(0)
        if match.group("bare") is not None:
            raise ExportError(
                f"{name} contains {match.group(0)} outside a plain `lv_obj_xxx_flag(obj, FLAGS);` statement"
            )
        return _rewrite_flag_call(match, text, name)

    return _FLAG_TOKEN_RE.sub(replace, text)


# Studio emits the LVGL 8/9.0 label long-mode names; LVGL 9.6.0 spells them LV_LABEL_LONG_MODE_* (DOT became DOTS)
_LONG_MODE_RE = re.compile(r"(?<![A-Za-z0-9_])LV_LABEL_LONG_(WRAP|DOT|SCROLL_CIRCULAR|SCROLL|CLIP)(?![A-Za-z0-9_])")


def normalise_long_modes(text):
    """Rewrite Studio's LV_LABEL_LONG_<mode> constants to the 9.6.0 names (chg029 fix batch 1). Idempotent."""
    return _LONG_MODE_RE.sub(lambda m: "LV_LABEL_LONG_MODE_" + ("DOTS" if m.group(1) == "DOT" else m.group(1)), text)


def find_studio():
    override = os.environ.get("EEZ_STUDIO_EXE")
    if override:
        candidates = [Path(override)]
    elif sys.platform == "win32":
        base = os.environ.get("LOCALAPPDATA") or str(Path.home() / "AppData" / "Local")
        candidates = [Path(base) / "Programs" / "eezstudio" / "EEZ Studio.exe"]
    elif sys.platform == "darwin":
        candidates = [Path("/Applications/EEZ Studio.app/Contents/MacOS/EEZ Studio")]
    else:
        candidates = []
    for path in candidates:
        if path.is_file():
            return path
    tried = ", ".join(str(c) for c in candidates) or "(no default path for this OS)"
    raise ExportError(
        f"EEZ Studio not found (tried: {tried}). Install {EXPECTED_STUDIO_NOTE} or set EEZ_STUDIO_EXE to its executable."
    )


def load_project(path):
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        dest = data["settings"]["build"]["destinationFolder"]
    except (OSError, ValueError, KeyError, TypeError) as exc:
        raise ExportError(f"cannot read project {path}: {exc!r}") from exc
    if not isinstance(dest, str) or not dest:
        raise ExportError(f"{path}: settings.build.destinationFolder is missing")
    return dest


def check_studio_output(stdout):
    lines = [ln.strip() for ln in stdout.splitlines()]
    if SUCCESS_LINE not in " ".join(lines):
        raise ExportError("EEZ Studio did not report 'Build successfully finished'. Output:\n" + stdout.strip())
    for line in lines:
        if CHROMIUM_LOG_RE.match(line):
            continue
        if ERROR_RE.search(line.replace(BENIGN_LINE, "")):
            raise ExportError("EEZ Studio reported an error:\n" + stdout.strip())


def run_studio(studio, project):
    env = dict(os.environ)
    # With this set Studio starts as plain Node and exits 9 ("bad option"); it leaks in from Electron-based shells
    env.pop("ELECTRON_RUN_AS_NODE", None)
    try:
        proc = subprocess.run(
            [str(studio), "--build-project", str(project)],
            capture_output=True, env=env, timeout=BUILD_TIMEOUT_S,
        )
    except subprocess.TimeoutExpired as exc:
        raise ExportError(f"EEZ Studio did not finish within {BUILD_TIMEOUT_S} s") from exc
    except OSError as exc:
        raise ExportError(f"cannot start EEZ Studio ({studio}): {exc}") from exc
    # Exit code is unreliable (0 on some failures), so the output is what counts
    stdout = proc.stdout.decode("utf-8", errors="replace") + proc.stderr.decode("utf-8", errors="replace")
    check_studio_output(stdout)
    return stdout


# --------------------------------------------------------------------------- manifest

def build_manifest(files, project_bytes):
    return {
        "manifest_version": MANIFEST_VERSION,
        "generator": EXPECTED_STUDIO_NOTE,
        "project": "eez/ui.eez-project",
        "project_sha256": sha256_bytes(normalise_text(project_bytes)),
        "files": {name: sha256_bytes(data) for name, data in sorted(files.items())},
    }


def manifest_bytes(manifest):
    return (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode("utf-8")


def check_manifest(generated_dir, project_file):
    """Return a list of problems (empty = consistent). Needs no Studio."""
    manifest_path = generated_dir / MANIFEST_NAME
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        expected = manifest["files"]
        project_sha = manifest["project_sha256"]
        if not isinstance(expected, dict):
            raise TypeError("'files' is not an object")
        present = {p.name for p in generated_dir.iterdir() if p.is_file() and p.name != MANIFEST_NAME}
    except (OSError, ValueError, KeyError, TypeError) as exc:
        return [f"cannot read {manifest_path}: {exc!r}"]
    problems = []
    for name in sorted(set(expected) - present):
        problems.append(f"missing generated file: {name}")
    for name in sorted(present - set(expected)):
        problems.append(f"file not in manifest: {name}")
    for name in sorted(present & set(expected)):
        if sha256_bytes((generated_dir / name).read_bytes()) != expected[name]:
            problems.append(f"edited or stale generated file: {name}")
    try:
        actual_project = sha256_bytes(normalise_text(project_file.read_bytes()))
    except OSError as exc:
        problems.append(f"cannot read project {project_file}: {exc!r}")
    else:
        if actual_project != project_sha:
            problems.append(f"{project_file.name} changed since the last export; re-run tools/eez/export.py")
    return problems


# --------------------------------------------------------------------------- colours

THEME_COLOR_RE = re.compile(r"^[ \t]*#define[ \t]+(THEME_COLOR_\w+)[ \t]+0x([0-9a-fA-F]{6})\b", re.MULTILINE)
COLOR_NAMESPACE = uuid.UUID("5f0d8a53-6f0f-4d4e-9d0c-2b1e7a0c4a11")  # fixed: objIDs derive from the colour name


def read_theme_colors(theme_file):
    """[(name, 'rrggbb')] for every THEME_COLOR_* in theme.h, in file order."""
    try:
        text = theme_file.read_text(encoding="utf-8")
    except OSError as exc:
        raise ExportError(f"cannot read {theme_file}: {exc!r}") from exc
    colors = [(m.group(1), m.group(2).lower()) for m in THEME_COLOR_RE.finditer(text)]
    if not colors:
        raise ExportError(f"no THEME_COLOR_* found in {theme_file}")
    return colors


def sync_colors(project_file, theme_file):
    """Rewrite the project's `colors` list (and each theme's value list) from theme.h. Returns True if the file changed.

    Colour order follows theme.h; objID is derived from the name and id is the index, so the result is deterministic.
    """
    colors = read_theme_colors(theme_file)
    try:
        original = project_file.read_bytes()
        data = json.loads(original.decode("utf-8"))
        themes = data["themes"]
    except (OSError, ValueError, KeyError) as exc:
        raise ExportError(f"cannot read project {project_file}: {exc!r}") from exc
    if not isinstance(themes, list) or not themes:
        raise ExportError(f"{project_file}: no themes to hold the colours")
    data["colors"] = [
        {"objID": str(uuid.uuid5(COLOR_NAMESPACE, name)), "id": index, "name": name}
        for index, (name, _) in enumerate(colors)
    ]
    for theme in themes:
        theme["colors"] = [f"#{value}" for _, value in colors]
    updated = (json.dumps(data, indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    if updated == original:
        return False
    project_file.write_bytes(updated)
    return True


# --------------------------------------------------------------------------- export

def export(project_file, generated_dir):
    """Run Studio on a copy of the project in a temp tree, then replace `generated_dir` with the result."""
    dest_rel = load_project(project_file)
    project_bytes = project_file.read_bytes()
    studio = find_studio()

    with tempfile.TemporaryDirectory(prefix="eez-export-") as tmp:
        # Same relative layout as the repo, so the project's relative destinationFolder resolves identically
        tmp_project_dir = Path(tmp) / "eez"
        tmp_project_dir.mkdir()
        tmp_project = tmp_project_dir / project_file.name
        shutil.copyfile(project_file, tmp_project)
        out_dir = (tmp_project_dir / dest_rel).resolve()
        if Path(tmp).resolve() not in out_dir.parents:
            raise ExportError(f"destinationFolder {dest_rel!r} leaves the project tree")

        run_studio(studio, tmp_project)

        if not out_dir.is_dir():
            raise ExportError(f"EEZ Studio produced no output folder ({out_dir})")
        files = {}
        for path in sorted(out_dir.iterdir()):
            if not path.is_file() or path.name == STUDIO_BUILD_MARKER:
                continue
            text = normalise_text(path.read_bytes()).decode("utf-8")
            if path.suffix in (".c", ".h"):
                text = normalise_long_modes(normalise_flags(normalise_includes(text), path.name))
            files[path.name] = text.encode("utf-8")
    if not files:
        raise ExportError("EEZ Studio produced no files")

    generated_dir.mkdir(parents=True, exist_ok=True)
    for old in generated_dir.iterdir():
        if old.is_file():
            old.unlink()
    for name, data in files.items():
        (generated_dir / name).write_bytes(data)
    (generated_dir / MANIFEST_NAME).write_bytes(manifest_bytes(build_manifest(files, project_bytes)))
    return sorted(files)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--check", action="store_true", help="verify src/ui/generated against MANIFEST.json (offline)")
    parser.add_argument("--sync-colors", action="store_true",
                        help="rewrite the project's colour list from src/config/theme.h (offline; re-run the export afterwards)")
    args = parser.parse_args(argv)
    try:
        if args.sync_colors:
            changed = sync_colors(PROJECT_FILE, THEME_FILE)
            print("[OK] colours updated from theme.h; re-run the export" if changed else "[OK] colours already in sync")
            return 0
        if args.check:
            problems = check_manifest(GENERATED_DIR, PROJECT_FILE)
            for problem in problems:
                print(f"[ERROR] {problem}", file=sys.stderr)
            if problems:
                return 1
            print("[OK] generated files match MANIFEST.json")
            return 0
        names = export(PROJECT_FILE, GENERATED_DIR)
    except ExportError as exc:
        print(f"[ERROR] {exc}", file=sys.stderr)
        return 1
    print(f"[OK] exported {len(names)} files to {GENERATED_DIR.relative_to(REPO_ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
