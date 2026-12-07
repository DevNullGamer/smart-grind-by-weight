"""Text guard (chg027): the Bluetooth TX power has one apply path.
UI/web task: UIManager::refresh_ble_tx_power_setting() -> BluetoothManager::set_tx_power_preset() (atomic store).
Bluetooth task: tx_power_tick() is the only code that calls esp_ble_tx_power_set*(). The HTTP task never reaches the manager."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "src"
MANAGER_CPP = SRC / "bluetooth/manager.cpp"

# Files that may call UIManager::refresh_ble_tx_power_setting()
CALLERS = {"ui/ui_manager.cpp", "ui/controllers/menu_controller_settings.cpp",
           "ui/controllers/portal_ui_controller.cpp"}


def _code(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def _sources():
    for path in sorted(SRC.rglob("*")):
        if path.suffix in (".cpp", ".h", ".hpp", ".c"):
            yield path, _code(path.read_text(encoding="utf-8"))


def _function_body(code, signature):
    """Text of the brace-balanced body that follows `signature`."""
    start = code.index(signature)
    open_at = code.index("{", code.index(")", start))
    depth = 0
    for i in range(open_at, len(code)):
        if code[i] == "{":
            depth += 1
        elif code[i] == "}":
            depth -= 1
            if depth == 0:
                return code[open_at:i + 1]
    raise AssertionError(f"unbalanced braces after {signature}")


def test_radio_set_calls_only_in_tx_power_tick():
    code = _code(MANAGER_CPP.read_text(encoding="utf-8"))
    body = _function_body(code, "void BluetoothManager::tx_power_tick(")
    outside = code.replace(body, "")
    pattern = re.compile(r"esp_ble_tx_power_set\w*\s*\(")
    assert not pattern.findall(outside), "esp_ble_tx_power_set* outside tx_power_tick"
    assert len(pattern.findall(body)) >= 3  # a guard that finds nothing must fail
    for path, text in _sources():
        if path != MANAGER_CPP:
            assert not pattern.findall(text), f"{path.relative_to(ROOT)} calls esp_ble_tx_power_set*"


def test_set_tx_power_preset_only_from_refresh_function():
    ui_cpp = _code((SRC / "ui/ui_manager.cpp").read_text(encoding="utf-8"))
    body = _function_body(ui_cpp, "void UIManager::refresh_ble_tx_power_setting(")
    assert "set_tx_power_preset(" in body
    for path, text in _sources():
        rel = path.relative_to(SRC).as_posix()
        if rel == "bluetooth/manager.cpp" or rel == "bluetooth/manager.h":
            continue  # the definition and declaration
        if rel == "ui/ui_manager.cpp":
            text = text.replace(body, "")
        assert "set_tx_power_preset(" not in text, f"{rel} calls set_tx_power_preset() outside the refresh function"


def test_refresh_function_callers():
    callers = set()
    for path, text in _sources():
        rel = path.relative_to(SRC).as_posix()
        if rel == "ui/ui_manager.h":
            continue
        if rel == "ui/ui_manager.cpp":
            text = text.replace("UIManager::refresh_ble_tx_power_setting()", "")
        if "refresh_ble_tx_power_setting(" in text:
            callers.add(rel)
    assert CALLERS <= callers, f"missing callers: {CALLERS - callers}"
    assert callers <= CALLERS, f"unexpected callers: {callers - CALLERS}"

    # UIManager::init applies the stored preset before main() enables Bluetooth
    init = _function_body(_code((SRC / "ui/ui_manager.cpp").read_text(encoding="utf-8")), "void UIManager::init(")
    assert "refresh_ble_tx_power_setting()" in init
    # the slider handler applies it only after a successful store
    # the web panel applies it when PF_BLE_TX_POWER was written
    apply = _function_body(_code((SRC / "ui/controllers/portal_ui_controller.cpp").read_text(encoding="utf-8")),
                           "void PortalUIController::apply_to_screen(")
    assert re.search(r"written_mask\s*&\s*field_bit\(PF_BLE_TX_POWER\)", apply)
    assert "refresh_ble_tx_power_setting()" in apply
    handler = _function_body(_code((SRC / "ui/controllers/menu_controller_settings.cpp").read_text(encoding="utf-8")),
                             "void MenuUIController::handle_setting_slider(")
    assert "APPLY_BLE_TX_POWER" in handler
    assert _apply_only_after_successful_store(handler)


def _block_after(text, start):
    """Brace-balanced block whose opening brace is the first one at or after `start`, and the index just past it."""
    open_at = text.index("{", start)
    depth = 0
    for i in range(open_at, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[open_at:i + 1], i + 1
    raise AssertionError("unbalanced braces")


def _apply_only_after_successful_store(handler):
    """True when the only refresh_ble_tx_power_setting() call sits in `if (stored) {...}` and the matching else
    block re-syncs the sliders and returns."""
    if handler.count("refresh_ble_tx_power_setting(") != 1:
        return False
    match = re.search(r"if\s*\(\s*stored\s*\)", handler)
    if not match:
        return False
    then_block, end = _block_after(handler, match.end())
    if "refresh_ble_tx_power_setting(" not in then_block:
        return False
    else_match = re.match(r"\s*else\s*(?=\{)", handler[end:])
    if not else_match:
        return False
    else_block, _ = _block_after(handler, end + else_match.end())
    return "refresh_setting_sliders()" in else_block and re.search(r"\breturn\s*;", else_block) is not None


def test_apply_check_rejects_an_unconditional_or_unguarded_apply():
    good = ("void f() { if (!ui_manager_) return; if (stored) { ui->refresh_ble_tx_power_setting(); } "
            "else { ui->refresh_setting_sliders(); return; } }")
    assert _apply_only_after_successful_store(good)
    unconditional = good.replace("if (stored) { ui->refresh_ble_tx_power_setting(); }", "ui->refresh_ble_tx_power_setting();"
                                 " if (stored) { }")
    assert not _apply_only_after_successful_store(unconditional)
    no_return = good.replace(" return; } }", " } }")
    assert not _apply_only_after_successful_store(no_return)
    no_resync = good.replace("ui->refresh_setting_sliders(); ", "")
    assert not _apply_only_after_successful_store(no_resync)
    applied_in_else = good.replace("if (stored) { ui->refresh_ble_tx_power_setting(); }", "if (stored) { }").replace(
        "ui->refresh_setting_sliders();", "ui->refresh_setting_sliders(); ui->refresh_ble_tx_power_setting();")
    assert not _apply_only_after_successful_store(applied_in_else)


def test_main_inits_the_ui_before_enabling_bluetooth():
    main = _code((SRC / "main.cpp").read_text(encoding="utf-8"))
    assert main.count("ui_manager.init(") == 1 and main.count("bluetooth_manager.enable_during_bootup(") == 1
    assert main.index("ui_manager.init(") < main.index("bluetooth_manager.enable_during_bootup(")


def test_tx_power_tick_runs_after_the_disabled_return():
    code = _code(MANAGER_CPP.read_text(encoding="utf-8"))
    handle = _function_body(code, "void BluetoothManager::handle(")
    guard = handle.index("if (!ble_enabled)")
    assert handle.index("return;", guard) < handle.index("tx_power_tick(")
    assert handle.count("tx_power_tick(") == 1


def test_http_side_never_reaches_the_bluetooth_manager():
    # Web panel routes never mention Bluetooth at all; the update server/logic carry user-facing text that says
    # "Bluetooth", so there only the manager and its TX power API are forbidden.
    strict = [SRC / "network/portal_routes.cpp", SRC / "network/portal_routes.h"]
    identifiers = [SRC / "network/update_http_logic.cpp", SRC / "network/update_http_logic.h",
                   SRC / "network/update_server.cpp", SRC / "network/update_server.h"]
    for path in strict:
        code = _code(path.read_text(encoding="utf-8"))
        assert not re.search(r"tx_power|[Bb]luetooth|BluetoothManager|bluetooth_manager", code), path.name
    for path in identifiers:
        code = _code(path.read_text(encoding="utf-8"))
        assert not re.search(r"tx_power|BluetoothManager|bluetooth_manager|bluetooth/manager", code), path.name
