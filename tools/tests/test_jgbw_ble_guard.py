"""Text guards (chg006 step 5): the jaapp-gbw service on the Bluetooth task.

The firmware cannot be built on the host, so the rules that keep a partial build safe are pinned as text: the feature gate
BLE_JGBW_UI_WIRED is 1 exactly when a UI controller answers the jaapp-gbw mailbox, baseInfo takes its capabilities only from the gate,
a stop is never queued and never stops on a link drop, and the jaapp-gbw code never reaches the UI, the controllers or storage.
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "src"
BT = SRC / "bluetooth"


def _read(path):
    text = path.read_text(encoding="utf-8")
    assert text.strip(), f"{path} is empty"  # a guard that reads nothing must fail, not pass
    return text


def _code(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def _body(text, signature):
    start = text.index(signature)
    end = text.index("\n}", start)
    return text[start:end]


def _gate_value():
    match = re.search(r"^#define BLE_JGBW_UI_WIRED (\d+)", _read(SRC / "config/bluetooth.h"), flags=re.M)
    assert match, "BLE_JGBW_UI_WIRED is not defined"
    return int(match.group(1))


def test_the_ui_gate_is_open_exactly_when_a_jgbw_controller_exists():
    # Step 7 added src/ui/controllers/jgbw_controller.* and flipped the flag in the same change. The flag and the controller stay
    # tied both ways: no build advertises grind-by-weight or a profile transfer that nothing carries out, and a controller that
    # exists but is not wired would answer nobody.
    controller = list((SRC / "ui/controllers").glob("jgbw_controller.*"))
    if not controller:
        assert _gate_value() == 0
        return
    names = {p.name for p in controller}
    assert {"jgbw_controller.h", "jgbw_controller.cpp"} <= names
    assert _gate_value() == 1
    # an open gate needs the controller to attach the gate and publish its snapshot
    text = _code("".join(_read(p) for p in controller if p.suffix == ".cpp"))
    assert re.search(r"jgbw_command_gate\s*\.\s*attach_ui\s*\(\s*true", text)
    assert re.search(r"jgbw_command_gate\s*\.\s*publish\s*\(", text)
    assert re.search(r"jgbw_command_gate\s*\.\s*attach_ui\s*\(\s*false", text)  # the destructor closes it again
    # the UI manager owns it and polls it
    manager = _code(_read(SRC / "ui/ui_manager.cpp"))
    assert "std::make_unique<JgbwUIController>(this)" in manager
    assert re.search(r"if \(jgbw_controller_\) \{\s*jgbw_controller_->update\(\);", manager)


def test_only_the_jgbw_controller_attaches_the_jgbw_gate():
    attach = re.compile(r"jgbw_command_gate\s*\.\s*attach_ui\s*\(\s*true")
    hits = sorted(p.name for p in SRC.rglob("*.cpp") if attach.search(_code(_read(p))))
    if _gate_value() == 0:
        assert not hits, hits
    else:
        assert hits == ["jgbw_controller.cpp"], hits


def test_base_info_capabilities_come_only_from_the_gate():
    code = _code(_read(BT / "manager.cpp"))
    assert code.count("jgbw_encode_base_info(") == 1
    # both the parser and baseInfo take the device capabilities from jgbw_device_caps(BLE_JGBW_UI_WIRED != 0), nothing else
    assert code.count("jgbw_device_caps(BLE_JGBW_UI_WIRED != 0)") == 2
    assert code.count("info.caps") == 1  # baseInfo takes its caps in one place
    assert "JgbwCaps{" not in code and "JgbwCaps(" not in code
    for flag in ("grind_by_weight", "profile", "grind_size", "rpm"):
        assert f"caps.{flag} = true" not in code, flag
    assert not re.search(r"JgbwCaps\s+\w+\s*=\s*\{?\s*true", code)
    decide = _code(_read(BT / "jgbw_decide.cpp"))
    body = _body(decide, "JgbwCaps jgbw_device_caps(bool ui_wired)")
    assert len(re.findall(r"caps\.\w+ = ui_wired;", body)) == 4  # each of the four flags follows the gate and nothing else
    assert not re.search(r"caps\.\w+ = (true|false)", body)


def test_jgbw_stop_is_never_queued_and_comes_before_the_update_refusal():
    code = _code(_read(BT / "manager.cpp"))
    m = re.search(r"case JgbwRoute::STOP:(.*?)break;", code, flags=re.S)
    assert m, "stop branch not found"
    assert "portal_stop_now();" in m.group(1) and "jgbw_encode_stop(" in m.group(1)
    assert "submit(" not in m.group(1)
    # the update refusal is part of the router (stop is routed before it), not of the manager
    route = _code(_read(BT / "jgbw_decide.cpp"))
    body = _body(route, "JgbwRoute jgbw_route(")
    assert body.index("JgbwRoute::STOP") < body.index("if (update_active)")
    assert body.index("jgbw_gate(") < body.index("JgbwRoute::STOP")


def test_jgbw_requests_are_dispatched_through_the_router_and_one_submit():
    code = _code(_read(BT / "manager.cpp"))
    assert "jgbw_route(jgbw_session.handshaken()" in code
    assert code.count("jgbw_command_gate.submit(request)") == 1
    assert "jgbw_serve_result_get(" in code and "jgbw_serve_profile_get(" in code
    assert code.count("jgbw_result_feed.on_handshake();") == 1
    assert code.count("jgbw_result_feed.reset();") == 1


def test_a_link_drop_does_not_stop_a_grind_through_jaapp_gbw():
    code = _code(_read(BT / "manager.cpp"))
    for name in ("jgbw_service_tick", "jgbw_poll_pending", "jgbw_disconnect_client"):
        body = _body(code, "void BluetoothManager::" + name)
        assert "portal_stop_now" not in body, name
        assert "request_stop" not in body, name
        assert "stop_grind" not in body, name


def test_manager_jgbw_code_has_no_ui_or_storage_access():
    code = _code(_read(BT / "manager.cpp"))
    # the one exception: enable_during_bootup() reads the link setting through UiSettings (not service code)
    exempt = "jgbw_link_wanted = ui_settings.jgbw_link();"
    assert code.count(exempt) == 1
    assert exempt in _body(code, "void BluetoothManager::enable_during_bootup()")
    lines = [line for line in code.splitlines() if re.search(r"jgbw|Jgbw|JGBW", line) and exempt not in line]
    assert len(lines) > 60, len(lines)  # the guard must see the jaapp-gbw code
    for line in lines:
        assert not re.search(r"Preferences|grind_controller|GrindController|ProfileController|UiSettings|ui_settings|lv_", line), line
    assert "jgbw_controller" not in code


def test_manager_has_no_ui_or_profile_access_anywhere():
    code = _code(_read(BT / "manager.cpp"))
    # the single exception is the boot-time read of the link toggle in enable_during_bootup()
    exempt = "jgbw_link_wanted = ui_settings.jgbw_link();"
    assert code.count(exempt) == 1
    scanned = [line for line in code.splitlines() if line.strip() and exempt not in line]
    assert len(scanned) > 1000, len(scanned)  # a guard that scans nothing must fail
    for line in scanned:
        for pat in (r"lvgl", r"lv_\w+", r"\.\./ui/", r"ui_manager", r"UIManager", r"ProfileController", r"UiSettings",
                    r"jgbw_controller"):
            assert not re.search(pat, line), (pat, line)

