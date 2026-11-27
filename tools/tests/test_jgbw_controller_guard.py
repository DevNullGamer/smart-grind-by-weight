"""Text guards (chg006 step 7): the jaapp-gbw UI controller and the UI pieces it uses.

The UI code cannot be built on the host, so the rules that matter for a grinder at a person's bench are pinned as text: a start
never touches the stored profile, a stop is never queued, `select:true` decides before it stores and never leaves a menu page
under a held slider, every profile write sits in one function behind the rate limit, the lead-ins of the three remote starts count
each other, and the controller uses only the neutral Ble* names.
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
UI = ROOT / "src" / "ui"
CONTROLLERS = UI / "controllers"


def _read(path):
    text = path.read_text(encoding="utf-8")
    assert text.strip(), f"{path} is empty"  # a guard that reads nothing must fail, not pass
    return text


def _code(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def _body(text, signature):
    start = text.index(signature)
    # function bodies end at the first closing brace in column 0
    end = text.index("\n}\n", start)
    return text[start:end]


CONTROLLER = _code(_read(CONTROLLERS / "jgbw_controller.cpp"))
HEADER = _code(_read(CONTROLLERS / "jgbw_controller.h"))

PROFILE_WRITES = re.compile(
    r"store_profile_weight|store_grind_size|store_grind_rpm|remove_dose_profile|set_current_profile|set_profile_weight"
)


def test_a_start_never_reads_or_writes_a_profile():
    for signature in (
        "JgbwMailboxResult JgbwUIController::apply_start(",
        "void JgbwUIController::start_after_lead_in(",
        "void JgbwUIController::run_lead_in(",
    ):
        body = _body(CONTROLLER, signature)
        assert not PROFILE_WRITES.search(body), signature
        for name in ("profile_controller", "dose_profile_state", "get_profile_weight", "profile_exists"):
            assert name not in body, (signature, name)
    start = _body(CONTROLLER, "void JgbwUIController::start_after_lead_in(")
    assert "start_remote_grind(" in start and "start_glink_grind" not in start and "start_profile_grind" not in start


def test_the_decision_is_made_again_at_go_and_before_the_grind_starts():
    body = _body(CONTROLLER, "void JgbwUIController::start_after_lead_in(")
    assert body.index("jgbw_decide_start(") < body.index("start_remote_grind(")
    assert "jgbw_refusal_shows_dialog(" in body
    lead = _body(CONTROLLER, "void JgbwUIController::run_lead_in(")
    assert "in.start_allowed = jgbw_decide_start(classify_screen(true)" in lead
    assert "in.stop_pending = portal_stop_pending(" in lead and "in.link_enabled" in lead


def test_the_controller_never_executes_a_stop_it_only_notices_it():
    for name in ("portal_stop_now", "request_stop", "stop_grind", "emergency_stop"):
        assert name not in CONTROLLER, name
    update = _body(CONTROLLER, "void JgbwUIController::update(")
    assert "ble_consume_idle_stop(lead_in_.active, jgbw_command_gate.request_queued())" in update


def test_every_profile_write_is_in_one_function_behind_the_rate_limit():
    writes = [m.start() for m in PROFILE_WRITES.finditer(CONTROLLER)]
    assert writes, "the guard must see the profile writes"
    store = CONTROLLER.index("bool JgbwUIController::store_dose_profile(")
    store_end = CONTROLLER.index("\n}\n", store)
    assert all(store < w < store_end for w in writes)
    apply_set = _body(CONTROLLER, "JgbwMailboxResult JgbwUIController::apply_set(")
    assert apply_set.count("store_dose_profile(") == 1
    # order: decision, then the select wait, then the rate-limit slot, then the writes, then the page
    order = [
        apply_set.index(token)
        for token in ("jgbw_decide_set(", "jgbw_select_must_wait(", "limiter_.note_store(", "store_dose_profile(", "select_dose_page(")
    ]
    assert order == sorted(order)
    assert "if (!plan.changed) return result;" in apply_set  # compare-first: nothing unchanged is written
    assert "jgbw_plan_store(before, plan.result)" in apply_set


def test_select_waits_for_a_held_slider_and_an_idle_screen_before_anything_is_stored():
    apply_set = _body(CONTROLLER, "JgbwMailboxResult JgbwUIController::apply_set(")
    assert "menu->slider_held()" in apply_set and "ready->idle_for_rebuild()" in apply_set
    assert "!ui_manager_->ready_screen.has_dose_page()" in apply_set
    assert "BleError::UI_BUSY" in apply_set
    held = _code(_read(CONTROLLERS / "menu_controller_settings.cpp"))
    body = _body(held, "bool MenuUIController::slider_held(")
    assert "SLIDER_SETTING_COUNT" in body and "LV_STATE_PRESSED" in body
    # a slider stores its value only when released, which is why the wait exists
    slider = _body(held, "void MenuUIController::handle_setting_slider(")
    assert re.search(r"if \(released\) \{\s*def\.store\(ui_settings, pos\);", slider)


def test_select_dose_page_leaves_a_menu_page_through_the_back_buttons_switch():
    ready = _code(_read(CONTROLLERS / "ready_controller.cpp"))
    body = _body(ready, "bool ReadyUIController::select_dose_page(")
    assert "handle_tab_change(USER_DOSE_PROFILE_INDEX)" in body
    assert "switch_to_state(UIState::READY)" in body
    assert "set_current_tab(" not in body  # the tab is set by handle_tab_change, never by a literal
    back = _code(_read(CONTROLLERS / "menu_controller.cpp"))
    assert "ui_manager_->switch_to_state(UIState::READY);" in _body(back, "void MenuUIController::handle_back(")
    # sync_pages and the select share one rebuild
    assert ready.count("rebuild_pages(") == 3  # sync_pages, select_dose_page and the definition


def test_the_three_remote_start_lead_ins_count_each_other():
    classify = _body(CONTROLLER, "BleScreen JgbwUIController::classify_screen(")
    assert "lead_in_.active" in classify and "portal->lead_in_active()" in classify and "glink->lead_in_active()" in classify
    portal = _code(_read(CONTROLLERS / "portal_ui_controller.cpp"))
    assert "ui_manager_->jgbw_controller_->lead_in_active()" in portal
    assert "ui_manager_->glink_controller_->lead_in_active()" in portal


def test_the_result_is_published_for_every_origin():
    body = _body(CONTROLLER, "void JgbwUIController::watch_result(")
    assert "ble_origin_of_session(raw.session_id, ble_session_id_" in body
    assert "result_count()" in body and "read_last_result(" in body
    # no filter on who started the grind: the origin is a field of the result, not a condition
    assert "if (record.origin" not in body and "origin ==" not in body


def test_the_controller_uses_only_neutral_spellings():
    code = CONTROLLER + HEADER
    # the one member name of the old controller (ui_manager_->glink_controller_) is how the lead-in of GLink is counted
    stripped = code.replace("glink_controller_", "").replace("glink_session_map.h", "")  # a file name until 12d renames it
    found = re.findall(r"Glink[A-Z]\w*|glink_\w+|GLINK_\w+", stripped)
    assert not found, found


def test_the_ui_manager_owns_the_controller_beside_glink():
    manager_h = _code(_read(UI / "ui_manager.h"))
    assert "friend class JgbwUIController;" in manager_h
    assert "std::unique_ptr<JgbwUIController> jgbw_controller_;" in manager_h
    assert "std::unique_ptr<GlinkUIController> glink_controller_;" in manager_h  # GLink stays until step 12
