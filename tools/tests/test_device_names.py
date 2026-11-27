"""Advertised BLE name jaapp-gbw and the legacy-name transition (chg006 step 6).

The firmware advertises jaapp-gbw; tools and the web flasher still find a board on the older name
so it can be updated over BLE. The older name is a literal only in the legacy list below.
"""
import re
import subprocess
import sys
from pathlib import Path
from unittest import mock

import pytest

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
ROOT = TOOLS_DIR.parent
sys.path.insert(0, str(TOOLS_DIR))
sys.path.insert(0, str(TESTS_DIR))

import device_names  # noqa: E402
from test_variants import _load_ble_module  # noqa: E402

LEGACY = device_names.LEGACY_DEVICE_NAME
NEW = device_names.DEFAULT_DEVICE_NAME


class Dev:
    def __init__(self, name, address):
        self.name = name
        self.address = address


class Adv:
    rssi = -50


def _drive(coro):
    """Run a coroutine whose awaits never really suspend (asyncio.wait_for is patched to a pass-through)."""
    try:
        coro.send(None)
    except StopIteration as stop:
        return stop.value
    coro.close()
    raise AssertionError("coroutine suspended unexpectedly")


async def _passthrough_wait_for(coro, timeout=None):
    return await coro


@pytest.fixture(scope="module")
def ble():
    return _load_ble_module()


def _tool(ble, names):
    devices = {f"a{i}": (Dev(n, f"AA:{i:02d}"), Adv()) for i, n in enumerate(names)}

    async def discover(**_kw):
        return devices

    ble.BleakScanner.discover = discover
    tool = ble.GrinderBLETool()
    tool.safe_print = mock.MagicMock()
    return tool


# --------------------------------------------------------------------------- names

def test_names_new_first_then_legacy():
    assert NEW == "jaapp-gbw"
    assert device_names.DEVICE_NAMES == (NEW, LEGACY)


def test_firmware_constant_matches_tool_default():
    header = (ROOT / "src/config/bluetooth.h").read_text(encoding="utf-8")
    assert re.search(r'#define BLE_DEVICE_NAME "%s"' % re.escape(NEW), header)


def test_candidate_names():
    assert device_names.candidate_names(NEW) == (NEW, LEGACY)
    assert device_names.candidate_names(LEGACY) == (LEGACY,)
    assert device_names.candidate_names("MyGrinder") == ("MyGrinder",)


def test_pick_device_prefers_new_name():
    both = [(LEGACY, "old"), (NEW, "new")]
    assert device_names.pick_device(NEW, both) == "new"
    assert device_names.pick_device(NEW, [(LEGACY, "old")]) == "old"
    assert device_names.pick_device(NEW, [("other", "x")]) is None
    assert device_names.pick_device("MyGrinder", both) is None
    assert device_names.pick_device("MyGrinder", [("MyGrinder", "mine")]) == "mine"


# --------------------------------------------------------------------------- grinder-ble.py

def test_ble_default_device_name(ble):
    assert ble.DEVICE_NAME == NEW


def test_find_device_finds_new_name(ble):
    tool = _tool(ble, ["other", NEW])
    with mock.patch.object(ble.asyncio, "wait_for", _passthrough_wait_for):
        assert _drive(tool.find_device(NEW)) == "AA:01"


def test_find_device_falls_back_to_legacy_name(ble):
    tool = _tool(ble, ["other", LEGACY])
    with mock.patch.object(ble.asyncio, "wait_for", _passthrough_wait_for):
        assert _drive(tool.find_device(NEW)) == "AA:01"


def test_find_device_prefers_new_when_both_present(ble):
    tool = _tool(ble, [LEGACY, NEW])
    with mock.patch.object(ble.asyncio, "wait_for", _passthrough_wait_for):
        assert _drive(tool.find_device(NEW)) == "AA:01"


def test_find_device_explicit_legacy_name_is_exact(ble):
    with mock.patch.object(ble.asyncio, "wait_for", _passthrough_wait_for):
        assert _drive(_tool(ble, [NEW]).find_device(LEGACY)) is None
        assert _drive(_tool(ble, [NEW, LEGACY]).find_device(LEGACY)) == "AA:01"


def test_find_device_custom_name_is_exact(ble):
    tool = _tool(ble, [LEGACY, NEW])
    with mock.patch.object(ble.asyncio, "wait_for", _passthrough_wait_for):
        assert _drive(tool.find_device("MyGrinder")) is None


def test_scan_devices_lists_both_names(ble):
    """scan_devices() used a bare 'grind' substring that never matched jaapp-gbw."""
    tool = _tool(ble, [NEW, LEGACY, "SomethingElse", None])
    found = _drive(tool.scan_devices())
    assert sorted(d.name for d in found) == sorted([NEW, LEGACY])


def test_is_grinder_name():
    assert device_names.is_grinder_name(NEW)
    assert device_names.is_grinder_name(LEGACY)
    assert device_names.is_grinder_name("my-grinder")
    assert not device_names.is_grinder_name("Keyboard")
    assert not device_names.is_grinder_name(None)
    assert not device_names.is_grinder_name("")


# --------------------------------------------------------------------------- grinder.py

def test_grinder_py_device_defaults_are_the_shared_default():
    import grinder
    parser = grinder.create_parser()
    for argv in (["upload"], ["export"], ["info"], ["connect"], ["debug"], ["board", "auto"],
                 ["wifi-set", "Net", "--open"], ["wifi-clear"], ["diagnostics"], ["monitor"]):
        try:
            args = parser.parse_args(argv)
        except SystemExit:
            continue
        assert args.device == NEW, argv


# --------------------------------------------------------------------------- literal guard

SKIP_DIRS = {".git", ".pio", "venv", "node_modules", "firmware_cache", "__pycache__", ".venv"}
TEXT_SUFFIXES = {".py", ".js", ".html", ".h", ".cpp", ".c", ".ini", ".json", ".yml", ".yaml", ".txt", ".csv", ".sh"}
# Where the legacy BLE name may be a literal. Lines in the .js files must carry LEGACY_DEVICE_NAME.
LEGACY_LIST_FILES = {
    "tools/device_names.py": None,
    "tools/web-flasher/flasher.js": "LEGACY_DEVICE_NAME",
    "tools/web-flasher/wifi-setup.js": "LEGACY_DEVICE_NAME",
    # Removed with the GLink tools (step 12c).
    "tools/ble/glink_client.py": None,
    "tools/tests/test_glink_client.py": None,
    # This guard builds its patterns from the constant, but the file documents the name.
    "tools/tests/test_device_names.py": None,
}
# The mDNS host name (GrindByWeight.local, any case) is not a BLE name.
LITERAL_CASE_SENSITIVE = re.compile(re.escape(LEGACY) + r"(?!\.(?:local|LOCAL)\b)")


def _repo_files():
    try:
        out = subprocess.run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"], cwd=ROOT, capture_output=True, check=True).stdout
        paths = [ROOT / p for p in out.decode("utf-8").split("\0") if p]
    except (OSError, subprocess.CalledProcessError):
        paths = [p for p in ROOT.rglob("*") if p.is_file() and not (set(p.relative_to(ROOT).parts) & SKIP_DIRS)]
    return [p for p in paths if p.suffix in TEXT_SUFFIXES and p.is_file()
            and not (set(p.relative_to(ROOT).parts) & SKIP_DIRS)]


def _scan():
    scanned, offenders = 0, []
    for path in _repo_files():
        rel = path.relative_to(ROOT).as_posix()
        text = path.read_text(encoding="utf-8", errors="replace")
        scanned += 1
        for n, line in enumerate(text.splitlines(), 1):
            if not LITERAL_CASE_SENSITIVE.search(line):
                continue
            if rel in LEGACY_LIST_FILES:
                needed = LEGACY_LIST_FILES[rel]
                if needed is None or needed in line:
                    continue
            offenders.append(f"{rel}:{n}: {line.strip()[:100]}")
    return scanned, offenders


def test_guard_scans_files():
    """A guard that scans nothing passes vacuously."""
    scanned, _ = _scan()
    paths = {p.relative_to(ROOT).as_posix() for p in _repo_files()}
    assert scanned >= 100
    for must in ("src/config/bluetooth.h", "tools/grinder.py", "tools/ble/grinder-ble.py",
                 "tools/web-flasher/flasher.js", "tools/web-flasher/wifi-setup.js",
                 "tools/web-flasher/index.html", "src/bluetooth/manager.cpp"):
        assert must in paths, must
    assert set(LEGACY_LIST_FILES) <= paths


def test_legacy_ble_name_literal_only_in_legacy_list():
    _, offenders = _scan()
    assert offenders == [], "legacy BLE name literal outside the legacy list:\n" + "\n".join(offenders)


def test_guard_detects_a_literal():
    assert LITERAL_CASE_SENSITIVE.search(f'DEVICE = "{LEGACY}"')
    assert not LITERAL_CASE_SENSITIVE.search(f"http://{LEGACY}.local")
    assert not LITERAL_CASE_SENSITIVE.search(f'"host": "{LEGACY}.LOCAL"')


def test_web_flasher_filters_both_names():
    flasher = (ROOT / "tools/web-flasher/flasher.js").read_text(encoding="utf-8")
    wifi = (ROOT / "tools/web-flasher/wifi-setup.js").read_text(encoding="utf-8")
    html = (ROOT / "tools/web-flasher/index.html").read_text(encoding="utf-8")
    assert "const DEVICE_NAME = 'jaapp-gbw';" in flasher
    assert "DEVICE_NAME_FILTERS = [{ name: DEVICE_NAME }, { name: LEGACY_DEVICE_NAME }]" in flasher
    assert flasher.count("filters: DEVICE_NAME_FILTERS,") == 2
    assert "DEVICE_NAME_FILTERS = [{ name: 'jaapp-gbw' }, { name: LEGACY_DEVICE_NAME }]" in wifi
    assert "filters: DEVICE_NAME_FILTERS," in wifi
    assert 'id="deviceName" value="jaapp-gbw"' in html
