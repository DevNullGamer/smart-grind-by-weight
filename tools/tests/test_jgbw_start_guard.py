"""Text guards: the jaapp-gbw start/stop/result wiring (carried over from the retired GLink guards).

The firmware code cannot be built on the host, so the rules that keep the motor path safe are pinned as text:
nothing starts a grind except through the shared start body behind the decision chain, a stop is never queued and
never stops on a link drop, the remote-start lead-ins exclude each other, the user's grind mode is put back, and
every result path publishes through the seam (including the 60 s TIMEOUT branch).
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "src"


def _read(rel):
    text = (SRC / rel).read_text(encoding="utf-8")
    assert text.strip(), f"{rel} is empty"  # a guard that reads nothing must fail, not pass
    return text


def _body(text, signature):
    start = text.index(signature)
    end = text.index("\n}", start)
    return text[start:end]


def _code(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


# The pure start-path rules live in the neutral ble_* modules and in jgbw_decide; the guards below read them through these paths.
START_PATH_FILES = [
    "bluetooth/ble_lead_in.h", "bluetooth/ble_lead_in.cpp", "bluetooth/ble_forced_mode.h", "bluetooth/ble_result.h",
    "bluetooth/ble_result.cpp", "bluetooth/ble_screen.h", "bluetooth/ble_screen.cpp", "bluetooth/ble_session_map.h",
    "bluetooth/ble_session_map.cpp", "bluetooth/jgbw_decide.h", "bluetooth/jgbw_decide.cpp",
]
CONTROLLER = "ui/controllers/jgbw_controller.cpp"


def test_start_path_modules_exist_and_hold_their_rules():
    for rel in START_PATH_FILES:
        assert _code(_read(rel)).strip(), rel
    assert "BleLeadInEvent ble_lead_in_step(" in _code(_read("bluetooth/ble_lead_in.h"))
    assert "void arm()" in _code(_read("bluetooth/ble_forced_mode.h"))
    assert "BleResultCode ble_result_code(" in _code(_read("bluetooth/ble_result.cpp"))
    assert "ble_classify_screen(" in _code(_read("bluetooth/ble_screen.cpp"))
    # the controller reaches the lead-in, result and screen rules through the neutral headers
    ctrl_text = _read(CONTROLLER)
    for header in ("ble_lead_in.h", "ble_result.h", "ble_screen.h"):
        assert header in ctrl_text or header in _read("ui/controllers/jgbw_controller.h"), header
    assert "ble_lead_in_step(" in _code(ctrl_text)


# ---- result seam (known gap closed: the TIMEOUT branch) ----
def test_timeout_branch_publishes_its_result_as_not_stopped():
    text = _read("controllers/grind_controller.cpp")
    branch = text[text.index("} else if (new_phase == GrindPhase::TIMEOUT) {"):]
    branch = branch[: branch.index("} else if (new_phase == GrindPhase::IDLE)")]
    assert "publish_result(last_session_result_, abort_reason_, event_data.error_weight, false);" in branch
    assert "true" not in re.findall(r"publish_result\([^;]*\)", branch)[0].split(",")[-1]


def test_every_publish_result_call_is_accounted_for():
    text = _read("controllers/grind_controller.cpp")
    calls = re.findall(r"publish_result\(([^;]*?)\);", _code(text), flags=re.S)
    calls = [c for c in calls if not c.lstrip().startswith("GrindSessionResult outcome")]
    flat = [re.sub(r"\s+", " ", c) for c in calls]
    # stop (stopped = true), normal completion and the TIMEOUT/abort branch (stopped = false): exactly these three
    assert len(flat) == 3, flat
    assert sum(c.rstrip().endswith(", true") for c in flat) == 1
    assert sum(c.rstrip().endswith(", false") for c in flat) == 2


# ---- stop (the jaapp-gbw one is also pinned by test_jgbw_ble_guard.py) ----
def test_the_only_stop_of_the_link_runs_on_the_bluetooth_task():
    code = _code(_read("bluetooth/manager.cpp"))
    assert code.count("portal_stop_now()") == 1


def test_a_link_drop_does_not_stop_a_grind():
    code = _code(_read("bluetooth/manager.cpp"))
    for name in ("onDisconnect", "jgbw_service_tick"):
        body = _body(code, "void BluetoothManager::" + name)
        assert "portal_stop_now" not in body, name
        assert "request_stop" not in body, name
        assert "stop_grind" not in body, name


def test_the_controller_never_stops_the_motor_itself():
    code = _code(_read(CONTROLLER))
    assert "portal_stop_now" not in code and "stop_grind" not in code and "request_stop" not in code


# ---- start path ----
def test_start_goes_through_decision_chain_and_shared_body_only():
    code = _code(_read(CONTROLLER))
    assert code.count("start_remote_grind(") == 1
    assert "->start_grind(" not in code and "begin_grind(" not in code
    body = _body(code, "void JgbwUIController::start_after_lead_in()")
    assert body.index("jgbw_decide_start(") < body.index("start_remote_grind(")
    # the request itself only begins the lead-in; the first decision is jgbw_decide_start
    apply = _body(code, "JgbwMailboxResult JgbwUIController::apply_start(")
    assert "jgbw_decide_start(" in apply and "start_remote_grind" not in apply and "start_grind" not in apply


def test_lead_in_is_decided_again_every_frame_and_cancels_on_touch_stop_and_link_off():
    code = _code(_read(CONTROLLER))
    body = _body(code, "void JgbwUIController::run_lead_in()")
    for needle in ("get_ms_since_last_touch()", "portal_stop_pending(", "link_mode() != BleLinkMode::OFF",
                   "jgbw_decide_start(", "classify_screen(true)", "ble_lead_in_step("):
        assert needle in body, needle
    assert "show_with_stop(" in _body(code, "JgbwMailboxResult JgbwUIController::apply_start(")


def test_lead_in_runs_before_the_link_check_so_a_drop_does_not_cancel_it():
    code = _code(_read(CONTROLLER))
    body = _body(code, "void JgbwUIController::update()")
    assert body.index("run_lead_in();") < body.index("if (!linked) return;")
    assert body.index("watch_result();") < body.index("if (!linked) return;")


def test_refusal_of_the_remote_start_maps_to_the_motor_dialog_only_for_a_block():
    code = _code(_read(CONTROLLER))
    body = _body(code, "void JgbwUIController::start_after_lead_in()")
    assert "if (grind->start_block() == started) ui_manager_->show_start_blocked_notice(started);" in body
    assert "jgbw_refusal_shows_dialog(" in body


# ---- grind mode ----
def test_forced_weight_mode_is_armed_by_the_remote_start_and_restored_on_ready():
    text = _read("ui/controllers/grinding_controller.cpp")
    remote = _body(text, "GrindStartBlock GrindingUIController::start_remote_grind(")
    assert "if (block == GrindStartBlock::NONE) forced_mode_.arm();" in remote
    ready = _body(text, "void GrindingUIController::enter_ready_state()")
    assert ready.index("forced_mode_.on_ready(") < ready.index("if (!grind_button_)")
    assert "ui_manager_->current_mode = restored_mode;" in ready
    # the START button and the web start never arm it
    assert "forced_mode_.arm()" not in _body(text, "GrindStartBlock GrindingUIController::start_profile_grind(")
    # only the remote start (jaapp-gbw, start_remote_grind) arms it
    assert text.count("forced_mode_.arm()") == 1


# ---- result ----
def test_result_watcher_keys_on_result_count_and_checks_it_around_the_read():
    code = _code(_read(CONTROLLER))
    body = _body(code, "void JgbwUIController::watch_result()")
    assert body.index("result_count()") < body.index("read_last_result(") < body.rindex("result_count()")
    assert "record.seq = count;" in body
    assert "ble_result_from_record(" in body


def test_result_broadcast_goes_to_a_handshaken_client_only():
    code = _code(_read("bluetooth/manager.cpp"))
    assert "jgbw_session.handshaken() && jgbw_send_result_if_due()" in code
    assert code.count("jgbw_result_feed.on_handshake();") == 1
    assert code.count("jgbw_result_feed.reset();") == 1


def test_start_block_refuses_while_the_deadman_fault_is_latched():
    text = _code(_read("controllers/grind_controller.cpp"))
    body = _body(text, "GrindStartBlock GrindController::start_block() const {")
    assert "grinder->deadman_tripped_since_boot()" in body
    check = _code(_read("controllers/grind_start_check.cpp"))
    first = check.index("if (motor_fault_latched) return GrindStartBlock::MOTOR_FAULT;")
    assert first < check.index("GrindStartBlock::MOTOR_DISABLED"), "a latched fault is checked first"
