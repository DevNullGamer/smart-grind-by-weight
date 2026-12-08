#!/usr/bin/env python3
"""Export the EEZ Studio project `eez/ui.eez-project` to `src/ui/generated/` (chg028).

    python3 tools/eez/export.py            # run EEZ Studio headless, normalise, write files + MANIFEST.json
    python3 tools/eez/export.py --check    # offline: verify the committed files against MANIFEST.json

The generated files are never edited by hand. Everything that must differ from Studio's raw output is done
here, deterministically (`normalise_text`, `normalise_includes`, `normalise_flags`), so a second export is byte-identical.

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
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
PROJECT_FILE = REPO_ROOT / "eez" / "ui.eez-project"
GENERATED_DIR = REPO_ROOT / "src" / "ui" / "generated"
MANIFEST_NAME = "MANIFEST.json"
STUDIO_BUILD_MARKER = ".eez-project-build"  # Studio's own bookkeeping file, not part of the output
BUILD_TIMEOUT_S = 120
EXPECTED_STUDIO_NOTE = "EEZ Studio 0.27.1"
MANIFEST_VERSION = 1

SUCCESS_LINE = "Build successfully finished"
BENIGN_LINE = "No error and no warning detected"
ERROR_RE = re.compile(r"\berror\b", re.IGNORECASE)
# Calls the project forbids (deprecated in LVGL 9.6.0 with LV_DISABLE_API_MAPPING); see normalise_flags
FLAG_CALL_RE = re.compile(r"\blv_obj_(add_flag|remove_flag|clear_flag)\b")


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


def normalise_flags(text, name):
    """Rewrite Studio's lv_obj_add_flag/remove_flag calls to per-flag setters.

    Stub (step 1): the pilot page has not been authored yet. Fail loudly if a flag call shows up, so nothing
    deprecated is committed silently.
    """
    match = FLAG_CALL_RE.search(text)
    if match:
        raise ExportError(
            f"{name} contains {match.group(0)}; the flag normaliser is not implemented yet "
            "(project rule: LV_DISABLE_API_MAPPING, use per-flag setters)"
        )
    return text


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
                text = normalise_flags(normalise_includes(text), path.name)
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
    args = parser.parse_args(argv)
    try:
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
