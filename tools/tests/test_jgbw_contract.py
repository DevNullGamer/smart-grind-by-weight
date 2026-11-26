"""Contract guard for jaapp-gbw v1 (chg006 step 2, docs/JAAPP-GBW-PROTOCOL.md).

Pure text and data checks, no build and no hardware. The spec's tables (UUIDs, constants, vocabularies, state rules,
capability block) must equal the vectors (jgbw_vectors.json) and the constants in src/config/bluetooth.h; every example
JSON in the document must parse under the document's own reader rules and appear in the vectors; the worked fragment
example must be byte-correct. The vectors are also executed here against small reference models (frame reassembler,
number/unit validators, the BLE-task request checks, the client's reading of baseInfo) so they cannot drift from the
rules they claim to pin. The firmware (step 5) and GaggiMate's native test (step 8) run the same vectors.
"""

import json
import re
import struct
from decimal import ROUND_HALF_UP, Decimal
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent.parent
DOC = (ROOT / "docs" / "JAAPP-GBW-PROTOCOL.md").read_text(encoding="utf-8")
HEADER = (ROOT / "src" / "config" / "bluetooth.h").read_text(encoding="utf-8")
V = json.loads((Path(__file__).resolve().parent / "jgbw_vectors.json").read_text(encoding="utf-8"))
LIMITS = V["limits"]
UUID_RE = re.compile(r"^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$")
HEX_LINE = re.compile(r"^(?:[0-9A-F]{2} )*[0-9A-F]{2}$")


# ---- helpers: document ----------------------------------------------------------------------------------------

def section(heading_prefix: str) -> str:
    """Text of the section whose heading line starts with heading_prefix, up to the next heading of the same or a
    higher level."""
    lines = DOC.splitlines()
    for start, line in enumerate(lines):
        if line.startswith(heading_prefix):
            level = len(line) - len(line.lstrip("#"))
            end = len(lines)
            for i in range(start + 1, len(lines)):
                nxt = lines[i]
                if nxt.startswith("#") and len(nxt) - len(nxt.lstrip("#")) <= level and not nxt.startswith("#!"):
                    end = i
                    break
            return "\n".join(lines[start:end])
    raise AssertionError(f"heading {heading_prefix!r} not found in JAAPP-GBW-PROTOCOL.md")


def table_rows(text: str) -> list[list[str]]:
    rows = []
    for line in text.splitlines():
        if not line.startswith("|"):
            continue
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if all(re.fullmatch(r":?-+:?", c) for c in cells):
            continue
        rows.append(cells)
    return rows[1:]  # drop the header row


def bare(cell: str) -> str:
    return cell.replace("`", "").strip()


def first_column(text: str) -> list[str]:
    return [bare(r[0]) for r in table_rows(text)]


def blocked_map() -> dict[str, set]:
    """devState -> allowed `blocked` values from the table of section 6.5 (None is JSON null)."""
    allowed: dict[str, set] = {}
    for states, values in table_rows(section("### 6.5 `blocked`")):
        parsed = {None} if bare(values) == "null" else set(re.findall(r"`([A-Z_]+)`", values))
        for state in re.findall(r"`([A-Z]+)`", states):
            allowed[state] = parsed
    return allowed


def header_defines() -> dict[str, str]:
    return {m.group(1): m.group(2).strip() for m in re.finditer(r"^#define\s+(\w+)\s+(.+?)\s*(?://.*)?$", HEADER, re.M)}


def number(text: str) -> Decimal:
    text = text.strip()
    if text.lower().startswith("0x"):
        return Decimal(int(text, 16))
    return Decimal(text.rstrip("f"))


# ---- reference models -------------------------------------------------------------------------------------------

class Malformed(Exception):
    pass


NUMBER_RE = re.compile(r"-?(0|[1-9][0-9]*)(\.[0-9]+)?")
KEY_RE = re.compile(r"[A-Za-z0-9_]{1,32}")


def strict_parse(text: str, *, request: bool = True):
    """The reader rules of section 4.2. request=True also applies the request-only limits (string length, depth, no
    arrays); numbers become Decimal, everything else the Python equivalent."""
    pos = 0
    ws = " \t\r\n"

    def skip():
        nonlocal pos
        while pos < len(text) and text[pos] in ws:
            pos += 1

    def string():
        nonlocal pos
        assert text[pos] == '"'
        pos += 1
        start = pos
        while True:
            if pos >= len(text):
                raise Malformed("unterminated string")
            c = text[pos]
            if c == '"':
                break
            if c == "\\" or ord(c) < 0x20:
                raise Malformed("escape or control character")
            pos += 1
        value = text[start:pos]
        pos += 1
        if request and len(value.encode("utf-8")) > LIMITS["JGBW_JSON_STRING_MAX_LEN"]:
            raise Malformed("string too long")
        return value

    def value(depth):
        nonlocal pos
        skip()
        if pos >= len(text):
            raise Malformed("unexpected end")
        c = text[pos]
        if c == "{":
            if depth + 1 > (LIMITS["JGBW_JSON_MAX_DEPTH"] if request else 8):
                raise Malformed("too deep")
            pos += 1
            obj = {}
            skip()
            if pos < len(text) and text[pos] == "}":
                pos += 1
                return obj
            while True:
                skip()
                if pos >= len(text) or text[pos] != '"':
                    raise Malformed("key expected")
                key = string()
                if not KEY_RE.fullmatch(key):
                    raise Malformed("bad key")
                if key in obj:
                    raise Malformed("duplicate key")
                skip()
                if pos >= len(text) or text[pos] != ":":
                    raise Malformed("colon expected")
                pos += 1
                obj[key] = value(depth + 1)
                skip()
                if pos < len(text) and text[pos] == ",":
                    pos += 1
                    continue
                if pos < len(text) and text[pos] == "}":
                    pos += 1
                    return obj
                raise Malformed("comma or brace expected")
        if c == "[":
            if request:
                raise Malformed("arrays are not allowed in requests")
            pos += 1
            items = []
            skip()
            if pos < len(text) and text[pos] == "]":
                pos += 1
                return items
            while True:
                items.append(value(depth + 1))
                skip()
                if pos < len(text) and text[pos] == ",":
                    pos += 1
                    continue
                if pos < len(text) and text[pos] == "]":
                    pos += 1
                    return items
                raise Malformed("comma or bracket expected")
        if c == '"':
            return string()
        for literal, result in (("true", True), ("false", False), ("null", None)):
            if text.startswith(literal, pos):
                pos += len(literal)
                return result
        match = NUMBER_RE.match(text, pos)
        if not match or len(match.group(0)) > LIMITS["JGBW_JSON_NUMBER_MAX_LEN"]:
            raise Malformed("bad number")
        pos = match.end()
        if pos < len(text) and text[pos] not in ws + ",}]":
            raise Malformed("bad number")
        return Decimal(match.group(0))

    result = value(0)
    skip()
    if pos != len(text):
        raise Malformed("trailing data")
    if not isinstance(result, dict):
        raise Malformed("top level must be an object")
    return result


def compact(text: str) -> str:
    """Compact form of a JSON text (for comparing doc examples with vector messages)."""
    return json.dumps(json.loads(text), separators=(",", ":"), ensure_ascii=False)


def round1(d: Decimal) -> Decimal:
    q = d.quantize(Decimal("0.1"), rounding=ROUND_HALF_UP)  # ties away from zero, on the decimal digits
    return Decimal("0.0") if q == 0 else q


def ref_number_field(json_value: str, field: str, lo: Decimal, hi: Decimal, nullable: bool) -> dict:
    try:
        parsed = strict_parse('{"v":' + json_value + "}")["v"]
    except Malformed:
        return {"ok": False, "error": "MALFORMED_JSON"}
    if parsed is None and nullable:
        return {"ok": True, "value": None}
    if not isinstance(parsed, Decimal):
        return {"ok": False, "error": "INVALID_PARAM", "field": field}
    q = round1(parsed)
    if q < lo or q > hi:
        return {"ok": False, "error": "OUT_OF_RANGE", "field": field}
    return {"ok": True, "value": format(q, ".1f")}


UNIT_CHARS = set("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ./%-_")


def ref_unit(json_value: str) -> dict:
    try:
        parsed = strict_parse('{"v":' + json_value + "}")["v"]
    except Malformed:
        return {"ok": False, "error": "MALFORMED_JSON"}
    if not isinstance(parsed, str):
        return {"ok": False, "error": "INVALID_PARAM", "field": "grindUnit"}
    trimmed = parsed.strip(" ")
    if any(c not in UNIT_CHARS for c in trimmed):
        return {"ok": False, "error": "INVALID_PARAM", "field": "grindUnit"}
    if len(trimmed) > LIMITS["JGBW_GRIND_UNIT_MAX_LEN"]:
        return {"ok": False, "error": "OUT_OF_RANGE", "field": "grindUnit"}
    return {"ok": True, "value": trimmed or None}


def ref_rpm(json_value: str) -> dict:
    """The integer rule of 4.2 for `rpm` (5.4): a whole number (`600` and `600.0`), then the range 0 to JGBW_RPM_MAX;
    anything that is a number but not whole is INVALID_PARAM (so -0.5 is, -1 is OUT_OF_RANGE); null is INVALID_PARAM too."""
    try:
        parsed = strict_parse('{"v":' + json_value + "}")["v"]
    except Malformed:
        return {"ok": False, "error": "MALFORMED_JSON"}
    if not isinstance(parsed, Decimal) or parsed != parsed.to_integral_value():
        return {"ok": False, "error": "INVALID_PARAM", "field": "rpm"}
    if parsed < 0 or parsed > LIMITS["JGBW_RPM_MAX"]:
        return {"ok": False, "error": "OUT_OF_RANGE", "field": "rpm"}
    return {"ok": True, "value": str(int(parsed))}


def frames(payload: bytes, seq: int, packet_len: int) -> list[str]:
    cap = packet_len - LIMITS["JGBW_FRAME_HEADER_BYTES"]
    return [(struct.pack("<BBHHH", LIMITS["JGBW_FRAME_MAGIC"], LIMITS["JGBW_FRAME_VERSION"], seq, len(payload), off)
             + payload[off:off + cap]).hex() for off in range(0, len(payload), cap)]


class Reassembler:
    """The receiver rules of section 3.3 (device flavour: rule 5 included)."""

    def __init__(self):
        self.buf = None
        self.seq = self.total = self.last_ms = 0
        self.discard = None
        self.discard_ms = 0

    def _drop(self):
        self.buf = None

    def disconnect(self):
        """Section 7.4: a disconnect clears the reassembler, including the oversize discard state."""
        self.buf = None
        self.discard = None

    def feed(self, t_ms: int, packet: bytes):
        head = LIMITS["JGBW_FRAME_HEADER_BYTES"]
        if self.buf is not None and t_ms - self.last_ms > LIMITS["JGBW_REASSEMBLY_TIMEOUT_MS"]:
            self._drop()
        if self.discard and t_ms - self.discard_ms > LIMITS["JGBW_REASSEMBLY_TIMEOUT_MS"]:
            self.discard = None
        if len(packet) <= head:
            self._drop()
            return "bad_fragment", None
        magic, version, seq, total, off = struct.unpack_from("<BBHHH", packet)
        payload = packet[head:]
        if (magic != LIMITS["JGBW_FRAME_MAGIC"] or version != LIMITS["JGBW_FRAME_VERSION"] or total == 0
                or total > LIMITS["JGBW_MAX_MESSAGE_BYTES"] or off >= total or len(payload) > total - off):
            self._drop()
            return "bad_fragment", None
        if off > 0 and self.discard == (seq, total):
            self.discard_ms = t_ms
            return "discarded", None
        if off == 0:
            self.discard = None
            if total > LIMITS["JGBW_MAX_REQUEST_BYTES"]:
                self._drop()
                self.discard = (seq, total)
                self.discard_ms = t_ms
                return "payload_too_large", None
            self.buf, self.seq, self.total = bytearray(), seq, total
        elif self.buf is None or seq != self.seq or total != self.total or off != len(self.buf):
            self._drop()
            return "bad_fragment", None
        self.buf += payload
        self.last_ms = t_ms
        if len(self.buf) == self.total:
            message = bytes(self.buf).decode("utf-8")
            self._drop()
            return "complete", message
        return "partial", None


def disconnects(bad_at_ms: list[int]) -> bool:
    window = LIMITS["JGBW_BAD_FRAME_WINDOW_MS"]
    for i, t in enumerate(bad_at_ms):
        recent = [x for x in bad_at_ms[:i + 1] if x > t - window]
        if len(recent) >= LIMITS["JGBW_BAD_FRAME_LIMIT"]:
            return True
    return False



def tables(text: str) -> list[list[list[str]]]:
    """Every markdown table of a text, each as its rows without the header row."""
    result, block = [], []
    for line in text.splitlines() + [""]:
        if line.startswith("|"):
            block.append(line)
            continue
        if block:
            result.append(table_rows("\n".join(block)))
            block = []
    return result


# ---- reference model of the BLE-task checks (4.1 steps 3 to 5) --------------------------------------------------------

ALL_CAPS = {"grindByWeight": True, "profile": True, "grindSize": True, "rpm": True}
OPS = {"appHello": {"handshake"}, "grindProfile": {"get", "set"}, "grindRun": {"start", "stop"}, "grindResult": {"get"}}
ALLOWED_KEYS = {("grindProfile", "get"): {"op"},
                ("grindProfile", "set"): {"op", "dose", "grindSize", "grindUnit", "rpm", "select"},
                ("grindRun", "start"): {"op", "grams"},
                ("grindResult", "get"): {"op"}}


def check_number(value, field, lo, hi):
    """A decimal field: wrong type is INVALID_PARAM, range checked after rounding to 0.1 (4.4)."""
    if not isinstance(value, Decimal):
        return ("INVALID_PARAM", field)
    q = round1(value)
    if q < Decimal(str(lo)) or q > Decimal(str(hi)):
        return ("OUT_OF_RANGE", field)
    return None


def ref_ble(text: str, caps: dict | None = None):
    """What the BLE task answers before the handshake gate: (object, code, field), or None when the request passes the
    field checks (the UI task and the gate decide the rest). The object is "error" when it cannot be addressed."""
    caps = {**ALL_CAPS, **(caps or {})}
    try:
        doc = strict_parse(text)
    except Malformed:
        return ("error", "MALFORMED_JSON", None)
    if not doc:
        return ("error", "MISSING_FIELD", "request")
    for key in doc:
        if key != "request":
            return ("error", "INVALID_PARAM", key)
    request = doc["request"]
    if not isinstance(request, dict):
        return ("error", "INVALID_PARAM", "request")
    if not request:
        return ("error", "MISSING_FIELD", "request")
    if len(request) > 1:
        return ("error", "INVALID_PARAM", "request")
    (obj, body), = request.items()
    if obj not in OPS:
        return ("error", "UNKNOWN_OBJECT", None)
    if not isinstance(body, dict):
        return (obj, "INVALID_PARAM", obj)
    if "op" not in body:
        return (obj, "MISSING_FIELD", "op")
    op = body["op"]
    if not isinstance(op, str):
        return (obj, "INVALID_PARAM", "op")
    if op == "stop" and obj == "grindRun":
        return None
    if obj == "appHello":
        return None if op == "handshake" else (obj, "UNKNOWN_OP", "op")
    gated = {("grindProfile", "get"): "profile", ("grindProfile", "set"): "profile", ("grindRun", "start"): "grindByWeight"}
    if op not in OPS[obj] or not caps.get(gated.get((obj, op), "x"), True):
        return (obj, "UNKNOWN_OP", "op")
    allowed = ALLOWED_KEYS[(obj, op)] if (obj, op) in ALLOWED_KEYS else {"op"}
    for key in body:
        if key not in allowed:
            return (obj, "INVALID_PARAM", key)
    lo, hi = LIMITS["JGBW_DOSE_MIN_G"], LIMITS["JGBW_DOSE_MAX_G"]
    if (obj, op) == ("grindRun", "start"):
        if "grams" not in body:
            return (obj, "MISSING_FIELD", "grams")
        err = check_number(body["grams"], "grams", lo, hi)
        return (obj, *err) if err else None
    if (obj, op) == ("grindProfile", "set"):
        if "dose" not in body:
            return (obj, "MISSING_FIELD", "dose")
        err = check_number(body["dose"], "dose", lo, hi)
        if err:
            return (obj, *err)
        if "grindSize" in body:
            if not caps["grindSize"]:
                return (obj, "INVALID_PARAM", "grindSize")
            err = check_number(body["grindSize"], "grindSize", 0.0, LIMITS["JGBW_GRIND_SIZE_MAX"])
            if err:
                return (obj, *err)
        if "grindUnit" in body:
            unit = body["grindUnit"]
            if not caps["grindSize"] or not isinstance(unit, str):
                return (obj, "INVALID_PARAM", "grindUnit")
            unit = unit.strip(" ")
            if any(c not in UNIT_CHARS for c in unit):
                return (obj, "INVALID_PARAM", "grindUnit")
            if len(unit) > LIMITS["JGBW_GRIND_UNIT_MAX_LEN"]:
                return (obj, "OUT_OF_RANGE", "grindUnit")
            if unit and "grindSize" not in body:
                return (obj, "INVALID_PARAM", "grindUnit")
        if "rpm" in body:
            rpm = body["rpm"]
            if not caps["rpm"] or not isinstance(rpm, Decimal) or rpm != rpm.to_integral_value():
                return (obj, "INVALID_PARAM", "rpm")
            if rpm < 0 or rpm > LIMITS["JGBW_RPM_MAX"]:
                return (obj, "OUT_OF_RANGE", "rpm")
        if "select" in body and not isinstance(body["select"], bool):
            return (obj, "INVALID_PARAM", "select")
    return None


def ref_select(json_value: str) -> dict:
    try:
        parsed = strict_parse('{"v":' + json_value + "}")["v"]
    except Malformed:
        return {"ok": False, "error": "MALFORMED_JSON"}
    if not isinstance(parsed, bool):
        return {"ok": False, "error": "INVALID_PARAM", "field": "select"}
    return {"ok": True, "value": parsed}


def ref_baseinfo(message: str) -> dict:
    """What a client must conclude from a baseInfo broadcast (5.2)."""
    info = strict_parse(message, request=False)["broadcast"]["baseInfo"]
    device, proto = info.get("device"), info.get("proto")
    if device != "jaapp-gbw" or not isinstance(proto, Decimal) or proto != 1:
        return {"usable": False}
    caps = info.get("caps")
    caps = caps if isinstance(caps, dict) else {}
    flag = {name: caps.get(name) is True for name in V["caps_flags"]}
    flag["grindSize"] = flag["grindSize"] and flag["profile"]
    flag["rpm"] = flag["rpm"] and flag["profile"]

    def limit(name, lo, hi, default, whole=False):
        value = caps.get(name)
        if not isinstance(value, Decimal) or (whole and value != value.to_integral_value()):
            return Decimal(str(default))
        return min(max(value, Decimal(str(lo))), Decimal(str(hi)))

    dose_min = limit("doseMin", 5.0, 60.0, 5.0)
    dose_max = limit("doseMax", 5.0, 60.0, 60.0)
    result = {"usable": True, **flag, "doseMin": dose_min, "doseMax": dose_max,
              "grindSizeMax": limit("grindSizeMax", 0.0, 999.9, 999.9), "rpmMax": limit("rpmMax", 0, 9999, 9999, whole=True)}
    if dose_min > dose_max:
        result["grindByWeight"] = result["profile"] = result["grindSize"] = result["rpm"] = False
    return result


# ---- UUIDs and constants -----------------------------------------------------------------------------------------

def test_uuids_equal_in_doc_vectors_and_header():
    defines = header_defines()
    for key, macro in (("service", "JGBW_SERVICE_UUID"), ("rx", "JGBW_RX_CHAR_UUID"), ("tx", "JGBW_TX_CHAR_UUID")):
        uuid = V["uuids"][key]
        assert UUID_RE.match(uuid), uuid
        assert defines[macro].strip('"') == uuid
        assert f"`{uuid}`" in section("## 2. GATT")
    service, rx, tx = (V["uuids"][k] for k in ("service", "rx", "tx"))
    # scheme: jgbw ... jaapp!, attribute numbers 0001/0002/0003, one shared base for the two middle groups
    for uuid, number_ in ((service, "0001"), (rx, "0002"), (tx, "0003")):
        groups = uuid.split("-")
        assert bytes.fromhex(groups[0]) == b"jgbw" and bytes.fromhex(groups[4]) == b"jaapp!"
        assert groups[1] == number_
        assert groups[2][0] == "4" and groups[3][0] in "89ab"  # version-4 shape with RFC variant bits
    assert service.split("-")[2:] == rx.split("-")[2:] == tx.split("-")[2:]
    assert defines["JGBW_PROTOCOL_NAME"].strip('"') == V["protocol"] == "jaapp-gbw"


def test_uuid_collision_check_against_existing_and_known_uuids():
    defines = header_defines()
    names = ("JGBW_SERVICE_UUID", "JGBW_RX_CHAR_UUID", "JGBW_TX_CHAR_UUID")
    jgbw = {defines[m].strip('"').lower() for m in names}
    others = [v.strip('"').lower() for k, v in defines.items() if UUID_RE.match(v.strip('"').lower()) and k not in names]
    assert len(others) >= 18  # the OTA, data, debug, sysinfo and the three GLINK UUIDs
    assert not jgbw & set(others), "a jaapp-gbw UUID equals an existing UUID"
    assert len({u.split("-")[0] for u in jgbw}) == 1
    assert jgbw.pop().split("-")[0] not in {u.split("-")[0] for u in others}, "the first group is shared with another service"
    # the UUIDs of the protocol we follow and of the Nordic UART service
    foreign = {"4d543830-0001-4b80-8f00-424f4f4b4f4f", "4d543830-0002-4b80-8f00-424f4f4b4f4f",
               "4d543830-0003-4b80-8f00-424f4f4b4f4f", "6e400001-b5a3-f393-e0a9-e50e24dcca9e"}
    assert not set(V["uuids"].values()) & foreign
    assert not set(V["uuids"].values()) & {defines[m].strip('"').lower() for m in
                                           ("GLINK_SERVICE_UUID", "GLINK_RX_CHAR_UUID", "GLINK_TX_CHAR_UUID")}


def test_constants_equal_in_doc_vectors_and_header():
    defines = header_defines()
    header_numeric = {k: number(v) for k, v in defines.items()
                      if k.startswith("JGBW_") and not v.startswith('"')}
    assert header_numeric == {k: Decimal(str(v)) for k, v in LIMITS.items()}, "bluetooth.h and the vector limits differ"
    doc_rows = table_rows(section("### 3.4 Limits and constants"))
    doc = {bare(r[0]): number(bare(r[1])) for r in doc_rows}
    assert len(doc) == len(doc_rows), "duplicate constant in the doc table"
    assert doc == header_numeric, "bluetooth.h and the doc table differ"


def test_constants_are_consistent_with_each_other_and_the_firmware():
    assert LIMITS["JGBW_FRAME_HEADER_BYTES"] == 8 and LIMITS["JGBW_FRAME_MAGIC"] == 0xA5 and LIMITS["JGBW_FRAME_VERSION"] == 1
    assert LIMITS["JGBW_DEFAULT_PACKET_BYTES"] == 20 and LIMITS["JGBW_MAX_PACKET_BYTES"] == 512
    assert LIMITS["JGBW_MAX_REQUEST_BYTES"] <= LIMITS["JGBW_MAX_MESSAGE_BYTES"] and LIMITS["JGBW_MAX_REPLY_BYTES"] <= 4096
    assert LIMITS["JGBW_HANDSHAKE_TIMEOUT_MS"] > 5000 > LIMITS["JGBW_PERIOD_HEARTBEAT_MS"], "periodInfo within 5 s"
    # the BLE dose range stays inside what the profile allows on the device, and the lead-in is the web panel's
    user = (ROOT / "src" / "config" / "user.h").read_text(encoding="utf-8")
    portal = (ROOT / "src" / "config" / "portal.h").read_text(encoding="utf-8")
    low = float(re.search(r"USER_MIN_TARGET_WEIGHT_G\s+([0-9.]+)", user).group(1))
    high = float(re.search(r"USER_MAX_TARGET_WEIGHT_G\s+([0-9.]+)", user).group(1))
    assert low <= LIMITS["JGBW_DOSE_MIN_G"] < LIMITS["JGBW_DOSE_MAX_G"] <= high
    assert int(re.search(r"PORTAL_LEAD_IN_MS\s+(\d+)", portal).group(1)) == LIMITS["JGBW_START_LEAD_IN_MS"]
    # the display-only limits are the ones the existing grind size / rpm stores use (carried over from the GLink block)
    defines = header_defines()
    for name in ("DOSE_MIN_G", "DOSE_MAX_G", "GRIND_SIZE_MAX", "RPM_MAX", "GRIND_UNIT_MAX_LEN", "START_LEAD_IN_MS", "WRITE_MIN_INTERVAL_MS"):
        if f"GLINK_{name}" in defines:
            assert number(defines[f"GLINK_{name}"]) == number(defines[f"JGBW_{name}"]), name


# ---- vocabularies ------------------------------------------------------------------------------------------------

def test_vocabularies_equal_in_doc_and_vectors():
    assert first_column(section("### 6.1 `devState`")) == V["devState"]
    assert first_column(section("### 6.2 `phase`")) == V["phase"]
    assert first_column(section("### 6.3 Result `code`")) == V["resultCode"]
    errors = table_rows(section("### 6.4 Error codes"))
    assert [bare(r[0]) for r in errors] == V["errorCode"]
    assert [bare(r[0]) for r in errors if bare(r[1]) == "start"] == V["blocked"]
    assert {bare(r[1]) for r in errors} == {"common", "jgbw", "start"}
    assert [bare(r[0]) for r in errors if bare(r[1]) == "common"] == V["errorCode"][:5]
    assert [bare(r[0]) for r in errors if bare(r[1]) == "jgbw"] == V["errorCode"][5:14]
    for gone in ("MOTOR_FAULT", "PROFILE_READ_ONLY", "PROFILE_NOT_SET", "CONFLICT"):
        assert gone not in V["errorCode"] and gone not in DOC
    assert len(set(V["errorCode"])) == len(V["errorCode"]) == 21
    assert V["caps_flags"] == ["grindByWeight", "profile", "grindSize", "rpm"]


def test_phase_vocabulary_follows_the_grind_controller_enum():
    text = (ROOT / "src" / "controllers" / "grind_controller.h").read_text(encoding="utf-8")
    body = re.search(r"enum class GrindPhase\b[^{]*\{(.*?)\};", text, re.S).group(1)
    phases = [m.group(1) for line in body.splitlines() if (m := re.match(r"\s*([A-Z][A-Z0-9_]*)\b", line.split("//")[0]))]
    assert [p for p in phases if p not in ("IDLE", "COMPLETED", "TIMEOUT")] == V["phase"]


def test_blocked_table_maps_every_devstate():
    allowed = blocked_map()
    assert set(allowed) == set(V["devState"])
    for values in allowed.values():
        assert values <= set(V["blocked"]) | {None}
    assert allowed["IDLE"] == {None} and allowed["STARTING"] == {"COMMAND_IN_FLIGHT"}
    assert set().union(*allowed.values()) - {None} == set(V["blocked"])


def test_object_and_operation_tables_equal_vectors():
    rows = {bare(r[0]): r for r in table_rows(section("## 5. Objects").split("### 5.1")[0])}
    assert set(rows) == set(V["objects"]) | set(V["broadcast_objects"])
    for obj, ops in V["objects"].items():
        assert re.findall(r"`(\w+)`", rows[obj][2]) == ops, obj
        assert "request" in rows[obj][1]
    for obj in set(V["broadcast_objects"]) - {"grindResult"}:
        assert "(none)" in rows[obj][2] and "broadcast" in rows[obj][1]
    assert set(OPS) == set(V["objects"]) and all(OPS[o] == set(ops) for o, ops in V["objects"].items())


def test_write_rules_and_start_order_equal_vectors():
    doc_rules = [{"state": bare(r[0]), "get": bare(r[1]), "set": bare(r[2]), "start": bare(r[3])}
                 for r in table_rows(section("### 7.1 What each state allows"))]
    assert doc_rules == V["write_rules"]
    codes = set(V["errorCode"])
    for rule in V["write_rules"]:
        for op in ("get", "set", "start"):
            assert rule[op] in codes | {"accept", "decide"}
    states = [r["state"] for r in V["write_rules"]]
    assert states[:2] == ["LEAD_IN", "UPDATING"], "the precedence of 7.1: lead-in first, then update"
    by_state = {r["state"]: r for r in V["write_rules"]}
    # a set is accepted on READY and in the menu only (the web panel's rule); the edit screen has its own code
    assert {s for s, r in by_state.items() if r["set"] == "accept"} == {"READY", "MENU"}
    assert by_state["EDIT"]["set"] == "EDIT_IN_PROGRESS" and by_state["EDIT"]["start"] == "NOT_READY"
    assert all(r[op] != "INVALID_STATE" for r in V["write_rules"] for op in ("get", "set", "start"))
    for state in ("GRINDING", "DONE", "OTHER"):
        assert by_state[state]["set"] == by_state[state]["start"] == "NOT_READY", state
    assert by_state["UPDATING"]["get"] == "UPDATING" and by_state["LEAD_IN"]["get"] == "accept"
    assert by_state["MENU"]["start"] == "NOT_READY"
    order = re.findall(r"^\d+\. `([A-Z_]+)`", section("### 7.2 Order of the start refusals"), re.M)
    assert order == V["start_order"]
    assert set(order) == set(V["blocked"]) and "OUT_OF_RANGE" not in order
    # the real chain: portal_command_decide (in flight, update, busy/screen) then the grinder's start block
    assert order[:3] == ["COMMAND_IN_FLIGHT", "UPDATING", "NOT_READY"]
    assert order[3:] == ["MOTOR_DISABLED", "UPDATING", "LOAD_CELL_NOT_CONNECTED", "LOAD_CELL_NO_DATA", "LOAD_CELL_RATE_INVALID"]
    block = (ROOT / "src" / "controllers" / "grind_start_check.cpp").read_text(encoding="utf-8")
    assert [m for m in re.findall(r"GrindStartBlock::([A-Z_]+);", block.split("grind_start_block_reason")[0])] == [
        "MOTOR_FAULT", "MOTOR_DISABLED", "UPDATE_IN_PROGRESS", "LOAD_CELL_NOT_CONNECTED", "LOAD_CELL_NO_DATA",
        "LOAD_CELL_RATE_INVALID", "NONE"]  # MOTOR_FAULT (latched deadman) is the grinder's own, not in the 7.2 list
    guard = (ROOT / "src" / "network" / "portal_guard.cpp").read_text(encoding="utf-8")
    decide = guard[guard.index("PortalError portal_command_decide"):]
    assert decide.index("command_in_flight") < decide.index("update_held") < decide.index("in.busy") < decide.index("start_block")


def test_select_rule_is_accepted_exactly_where_set_is():
    """Q18: a profile push (select:true) may pull the user out of a menu page; never during a grind, not on edit/other."""
    text = section("### 7.1 What each state allows")
    assert "`select:true` is accepted exactly where `set` is" in text and "a menu page" in text
    assert "never during a grind" in text


# ---- frames ------------------------------------------------------------------------------------------------------

def test_golden_frames_are_byte_correct():
    for case in V["frame_cases"]:
        payload = case["payload"].encode("utf-8")
        assert len(payload) == case["payload_len"], case["name"]
        assert case["packets"] == frames(payload, case["sequence"], case["packet_len"]), case["name"]
        assert case["payload_len"] <= LIMITS["JGBW_MAX_REQUEST_BYTES"]
        strict_parse(case["payload"])  # every golden payload is a valid request
        for packet in case["packets"]:
            assert len(packet) // 2 <= min(case["packet_len"], LIMITS["JGBW_MAX_PACKET_BYTES"])
    by_name = {c["name"]: c for c in V["frame_cases"]}
    # the Motto80 worked example: 43 bytes, 4 fragments at offsets 0/12/24/36, first header A5 01 01 00 2B 00 00 00
    hello = by_name["handshake_20"]
    assert hello["payload"] == '{"request":{"appHello":{"op":"handshake"}}}' and hello["payload_len"] == 43
    assert len(hello["packets"]) == 4 and hello["packets"][0].startswith("a50101002b000000")
    assert [int.from_bytes(bytes.fromhex(p)[6:8], "little") for p in hello["packets"]] == [0, 12, 24, 36]
    assert by_name["handshake_single_packet_seq_0x0102"]["packets"][0].startswith("a50102012b000000")
    assert len(by_name["request_512_bytes_packet_512"]["packets"]) == 2
    assert by_name["request_512_bytes_packet_512"]["sequence"] == 0xFFFF
    # the jaapp-gbw requests: a profile set and a start with grams, multi- and single-packet
    assert json.loads(by_name["profile_set_20"]["payload"])["request"]["grindProfile"]["op"] == "set"
    assert len(by_name["run_start_20"]["packets"]) > 1 and len(by_name["run_start_single_packet_mtu_247"]["packets"]) == 1
    assert by_name["run_start_20"]["payload"] == by_name["run_start_single_packet_mtu_247"]["payload"]


def test_worked_example_in_the_doc_is_byte_correct():
    block = re.search(r"```text\n(.*?)```", section("### 3.5 Worked example"), re.S).group(1).strip().splitlines()
    assert all(HEX_LINE.match(line) for line in block)
    doc_packets = [line.replace(" ", "").lower() for line in block]
    golden = {c["name"]: c for c in V["frame_cases"]}["handshake_20"]["packets"]
    assert doc_packets == golden
    assert b"".join(bytes.fromhex(p)[8:] for p in doc_packets).decode() == '{"request":{"appHello":{"op":"handshake"}}}'
    text = section("### 3.5 Worked example")
    assert "43 bytes" in text and "51-byte packet" in text


def test_single_packet_cases_judged_by_an_empty_reassembler():
    for case in V["single_packet_cases"]:
        outcome, message = Reassembler().feed(0, bytes.fromhex(case["packet"]))
        assert outcome == case["outcome"], case["name"]
    outcomes = {c["outcome"] for c in V["single_packet_cases"]}
    assert outcomes == {"bad_fragment", "payload_too_large", "partial", "complete"}


def test_reassembly_cases_follow_the_receiver_rules():
    for case in V["reassembly_cases"]:
        reassembler = Reassembler()
        for step in case["steps"]:
            if step.get("event") == "disconnect":
                reassembler.disconnect()
                continue
            outcome, message = reassembler.feed(step["t_ms"], bytes.fromhex(step["packet"]))
            assert outcome == step["outcome"], (case["name"], step)
            assert message == step.get("message"), (case["name"], step)
    names = {c["name"] for c in V["reassembly_cases"]}
    for needed in ("offset_zero_replaces_incomplete_message", "gap_of_exactly_2000_ms_is_allowed",
                   "gap_of_2001_ms_expires_the_message", "out_of_order_drops_the_message",
                   "oversize_discard_state_expires_after_a_gap_over_2000_ms", "disconnect_clears_the_reassembler",
                   "disconnect_clears_the_oversize_discard_state"):
        assert needed in names


def test_bad_fragment_window_cases():
    for case in V["bad_fragment_window_cases"]:
        assert disconnects(case["bad_at_ms"]) == case["disconnect"], case["name"]
    assert {c["disconnect"] for c in V["bad_fragment_window_cases"]} == {True, False}


def test_reader_cases():
    names = [c["name"] for c in V["reader_cases"]]
    assert len(names) == len(set(names)) >= 30
    for case in V["reader_cases"]:
        if case["accepted"]:
            strict_parse(case["text"])
        else:
            with pytest.raises(Malformed):
                strict_parse(case["text"])
    for needed in ("depth_exactly_4", "depth_5_refused", "string_32_bytes", "string_33_bytes", "key_32_chars", "key_33_chars",
                   "duplicate_key_top_level", "duplicate_key_depth_2", "duplicate_key_depth_3", "array_value", "array_top_level",
                   "trailing_closing_brace", "trailing_text", "trailing_nul", "leading_bom", "empty_message", "key_with_hyphen",
                   "key_with_space", "string_16_two_byte_characters_is_32_bytes",
                   "string_17_two_byte_characters_is_34_bytes", "raw_control_byte_in_string", "backslash_u_escape", "backslash_quote_escape"):
        assert needed in names, needed
    assert {c["accepted"] for c in V["reader_cases"]} == {True, False}
    # the limits the cases sit on
    sizes = {c["name"]: c["text"] for c in V["reader_cases"]}
    assert len(sizes["string_32_bytes"].split('"')[3]) == LIMITS["JGBW_JSON_STRING_MAX_LEN"]
    assert len(sizes["key_32_chars"].split('"')[1]) == LIMITS["JGBW_JSON_KEY_MAX_LEN"]
    assert sizes["depth_exactly_4"].count("{") == LIMITS["JGBW_JSON_MAX_DEPTH"]


# ---- numbers, grind size, unit, rpm and select --------------------------------------------------------------------

def run_cases(cases, fn):
    names = [c["name"] for c in cases]
    assert len(names) == len(set(names))
    for case in cases:
        assert fn(case["json"]) == case["expect"], case["name"]


def test_dose_and_grams_cases():
    run_cases(V["dose_cases"], lambda j: ref_number_field(j, "dose", Decimal("5.0"), Decimal("60.0"), False))
    run_cases(V["grams_cases"], lambda j: ref_number_field(j, "grams", Decimal("5.0"), Decimal("60.0"), False))
    lo, hi = LIMITS["JGBW_DOSE_MIN_G"], LIMITS["JGBW_DOSE_MAX_G"]
    assert (lo, hi) == (5.0, 60.0)
    for group in ("dose_cases", "grams_cases"):
        got = {c["json"]: c["expect"] for c in V[group]}
        assert got["18.05"]["value"] == "18.1" and got["18.04"]["value"] == "18.0" and got["4.95"]["value"] == "5.0"
        assert got["4.94"]["error"] == "OUT_OF_RANGE" and got["60.05"]["error"] == "OUT_OF_RANGE"
        assert {c["expect"].get("error") for c in V[group]} == {None, "OUT_OF_RANGE", "MALFORMED_JSON", "INVALID_PARAM"}
    assert [c["json"] for c in V["dose_cases"]] == [c["json"] for c in V["grams_cases"]]


def test_grind_size_cases():
    run_cases(V["grind_size_cases"], lambda j: ref_number_field(j, "grindSize", Decimal("0.0"), Decimal(str(LIMITS["JGBW_GRIND_SIZE_MAX"])), False))
    tokens = {c["json"]: c["expect"] for c in V["grind_size_cases"]}
    for needed in ("-0.1", "0", "999.9", "1000", "12.34", "null"):
        assert needed in tokens, needed
    assert tokens["null"] == {"ok": False, "error": "INVALID_PARAM", "field": "grindSize"}, "absent means none, null is not a clear"


def test_grind_unit_cases():
    run_cases(V["grind_unit_cases"], ref_unit)
    tokens = {c["json"]: c["expect"] for c in V["grind_unit_cases"]}
    for needed in ('""', '"clicks"', '"abcdefg"', '"   "', '"é"', '"a\\"b"', '"a\\\\b"', '"a\tb"', "null"):
        assert needed in tokens, needed
    assert tokens["null"] == {"ok": False, "error": "INVALID_PARAM", "field": "grindUnit"}
    assert {c["expect"].get("error") for c in V["grind_unit_cases"]} == {None, "OUT_OF_RANGE", "MALFORMED_JSON", "INVALID_PARAM"}
    inner = lambda c: len(c["json"]) - 2  # noqa: E731  (characters between the quotes)
    assert any(inner(c) == 7 and c["expect"].get("error") == "OUT_OF_RANGE" for c in V["grind_unit_cases"])
    assert any(inner(c) == 6 and c["expect"].get("ok") for c in V["grind_unit_cases"])


def test_rpm_cases():
    run_cases(V["rpm_cases"], ref_rpm)
    got = {c["json"]: c["expect"] for c in V["rpm_cases"]}
    assert LIMITS["JGBW_RPM_MAX"] == 9999
    for needed in ("0", "600", "9999", "600.0", "-1", "10000", "-0.5", "600.5", '"600"', "true", "{}", "[600]", "1e3", "null"):
        assert needed in got, needed
    assert got["-0.5"]["error"] == "INVALID_PARAM" and got["-1"]["error"] == "OUT_OF_RANGE" and got["10000"]["error"] == "OUT_OF_RANGE"
    assert got["600.0"] == {"ok": True, "value": "600"} and got["[600]"]["error"] == "MALFORMED_JSON"
    assert got["null"] == {"ok": False, "error": "INVALID_PARAM", "field": "rpm"}
    assert {c["expect"].get("error") for c in V["rpm_cases"]} == {None, "OUT_OF_RANGE", "MALFORMED_JSON", "INVALID_PARAM"}


def test_select_cases():
    run_cases(V["select_cases"], ref_select)
    got = {c["json"]: c["expect"] for c in V["select_cases"]}
    assert got["true"]["value"] is True and got["false"]["value"] is False
    for token in ('"true"', "1", "0", "null", "{}"):
        assert got[token]["error"] == "INVALID_PARAM", token


# ---- baseInfo and capabilities ------------------------------------------------------------------------------------

def test_baseinfo_cases_follow_the_client_rules_of_5_2():
    names = [c["name"] for c in V["baseinfo_cases"]]
    assert len(names) == len(set(names))
    for case in V["baseinfo_cases"]:
        got = ref_baseinfo(case["message"])
        want = {k: (Decimal(str(v)) if isinstance(v, float) else v) for k, v in case["expect"].items()}
        assert got == want, case["name"]
        assert len(case["message"].encode("utf-8")) <= LIMITS["JGBW_MAX_REPLY_BYTES"]
    for needed in ("full_caps", "caps_missing_all_false", "caps_is_true_not_an_object", "flag_string_true_is_false",
                   "flag_number_one_is_false", "flag_null_is_false", "size_and_rpm_need_profile", "wrong_device_old_name",
                   "proto_2_is_not_understood", "dose_limits_widened_are_clamped", "dose_limits_inverted_disable_dose",
                   "dose_limits_wrong_type_use_defaults", "unknown_cap_keys_ignored"):
        assert needed in names, needed
    expects = [c["expect"] for c in V["baseinfo_cases"]]
    assert any(not e["usable"] for e in expects) and any(e["usable"] and not e["grindByWeight"] for e in expects)
    assert any(e["usable"] and not e["profile"] for e in expects) and any(e["usable"] and not e["rpm"] for e in expects)


def test_the_capability_block_in_the_doc_matches_the_vectors():
    text = section("### 5.2 `baseInfo`")
    base_table, caps_table = tables(text)[:2]
    base = strict_parse(next(p for p in V["pairs"] if p["name"] == "appHello_handshake")["broadcasts"][0], request=False)
    info = base["broadcast"]["baseInfo"]
    assert list(info) == first_column("\n".join(["| h |", "|---|"] + ["| " + " | ".join(r) + " |" for r in base_table]))
    assert info["device"] == "jaapp-gbw" and info["proto"] == LIMITS["JGBW_PROTO_VERSION"]
    assert list(info["caps"]) == [bare(r[0]) for r in caps_table]
    assert list(info["caps"])[:4] == V["caps_flags"]
    assert all(info["caps"][f] is True for f in V["caps_flags"])
    assert float(info["caps"]["doseMin"]) == LIMITS["JGBW_DOSE_MIN_G"] and float(info["caps"]["doseMax"]) == LIMITS["JGBW_DOSE_MAX_G"]
    assert float(info["caps"]["grindSizeMax"]) == LIMITS["JGBW_GRIND_SIZE_MAX"] and int(info["caps"]["rpmMax"]) == LIMITS["JGBW_RPM_MAX"]
    assert int(info["maxRequestBytes"]) == LIMITS["JGBW_MAX_REQUEST_BYTES"] and re.fullmatch(r"[0-9a-f]{12}", info["snCode"])
    assert "protoMinor" not in info and "wifiName" not in info
    for sentence in ("literal `true`", "A grinder may therefore narrow a range, never widen it", "never write",
                     "only when its flag is true"):
        assert sentence in text.replace("\n", " ") or sentence in DOC, sentence


# ---- pairs and broadcasts ----------------------------------------------------------------------------------------

def parse_response(text: str):
    doc = strict_parse(text, request=False)
    assert list(doc) == ["response"] and len(doc["response"]) == 1
    (obj, body), = doc["response"].items()
    assert len(text.encode("utf-8")) <= LIMITS["JGBW_MAX_REPLY_BYTES"]
    return obj, body


def error_of(pair):
    obj, body = parse_response(pair["response"])
    if body["result"] != "fail":
        return None
    err = body["error"]
    return (obj, err["code"], err.get("field"))


def test_pairs_are_well_formed():
    names = [p["name"] for p in V["pairs"]]
    assert len(names) == len(set(names))
    codes = set(V["errorCode"])
    for pair in V["pairs"]:
        name = pair["name"]
        assert pair["layer"] in ("ble", "ui", "stop", "envelope"), name
        assert pair["state"]
        request_obj = None
        if pair["request"] is not None:
            assert len(pair["request"].encode("utf-8")) <= LIMITS["JGBW_MAX_REQUEST_BYTES"]
            expect_malformed = pair["response"] is not None and '"MALFORMED_JSON"' in pair["response"]
            if expect_malformed:
                with pytest.raises(Malformed):
                    strict_parse(pair["request"])
            else:
                doc = strict_parse(pair["request"])
                if list(doc) == ["request"] and isinstance(doc["request"], dict) and len(doc["request"]) == 1:
                    request_obj = next(iter(doc["request"]))
        else:
            reassembler = Reassembler()
            outcomes = [reassembler.feed(i, bytes.fromhex(p))[0] for i, p in enumerate(pair["request_frames"])]
            assert outcomes[0] == "payload_too_large"
        if pair["response"] is None:
            assert pair["broadcasts"], name
        else:
            obj, body = parse_response(pair["response"])
            if request_obj in V["objects"]:
                assert obj == request_obj, name
            else:
                assert obj == "error", name
            assert body["result"] in ("success", "fail")
            if body["result"] == "success":
                assert "data" in body and "error" not in body
            else:
                err = body["error"]
                assert err["code"] in codes, name
                assert isinstance(err["message"], str) and err["message"]
                assert set(err) <= {"code", "message", "field"}
                assert "data" not in body
        for message in pair.get("broadcasts", []):
            doc = strict_parse(message, request=False)
            assert list(doc) == ["broadcast"]
            assert len(message.encode("utf-8")) <= LIMITS["JGBW_MAX_REPLY_BYTES"]
            if "periodInfo" in doc["broadcast"]:
                validate_period(message)
        assert set(pair.get("caps", {})) <= set(V["caps_flags"]) and not any(pair.get("caps", {}).values())


def test_pairs_cover_every_object_operation_and_error_code():
    covered = set()
    seen_codes = set()
    for pair in V["pairs"]:
        if pair["request"] is not None and "MALFORMED_JSON" not in (pair["response"] or ""):
            doc = strict_parse(pair["request"])
            request = doc.get("request")
            if isinstance(request, dict) and len(request) == 1:
                obj, body = next(iter(request.items()))
                op = body.get("op") if isinstance(body, dict) else None
                response_ok = pair["response"] is None or '"result":"success"' in pair["response"]
                if response_ok and op in V["objects"].get(obj, []):
                    covered.add((obj, op))
        if pair["response"]:
            _, body = parse_response(pair["response"])
            if body["result"] == "fail":
                seen_codes.add(body["error"]["code"])
    assert covered == {(o, op) for o, ops in V["objects"].items() for op in ops}
    assert seen_codes == set(V["errorCode"]), f"no pair for {set(V['errorCode']) ^ seen_codes}"


def test_the_reference_model_agrees_with_every_pair():
    """The BLE-task checks of 4.1 (steps 3 to 5) reproduce each pair: a `ble` or `envelope` pair is decided there, a `ui` or
    `stop` pair passes them (the UI task or the stop path decides it), whatever the capability flags."""
    for pair in V["pairs"]:
        if pair["request"] is None:
            continue
        expected = ref_ble(pair["request"], pair.get("caps"))
        if pair["layer"] in ("ui", "stop"):
            assert expected is None, (pair["name"], expected)
            continue
        if pair["response"] is None or error_of(pair)[1] == "INVALID_STATE":
            assert expected is None, (pair["name"], expected)
        else:
            assert expected == error_of(pair), (pair["name"], expected, error_of(pair))


def test_state_rule_pairs_follow_the_table_of_7_1():
    by_name = {p["name"]: p for p in V["pairs"]}
    rules = {r["state"]: r for r in V["write_rules"]}
    mapping = {
        "profile_set_while_grinding": ("GRINDING", "set"), "profile_set_select_while_grinding": ("GRINDING", "set"),
        "profile_set_while_done_screen": ("DONE", "set"), "profile_set_calibration_or_dialog": ("OTHER", "set"),
        "profile_set_edit_in_progress": ("EDIT", "set"), "profile_set_select_edit_in_progress": ("EDIT", "set"),
        "profile_set_lead_in_running": ("LEAD_IN", "set"), "profile_set_updating": ("UPDATING", "set"),
        "profile_get_while_updating": ("UPDATING", "get"), "result_get_while_updating": ("UPDATING", "get"),
        "run_start_lead_in_running": ("LEAD_IN", "start"), "run_start_updating": ("UPDATING", "start"),
        "run_start_not_ready_grinding": ("GRINDING", "start"), "run_start_not_ready_menu": ("MENU", "start"),
    }
    for name, (state, op) in mapping.items():
        assert error_of(by_name[name])[1] == rules[state][op], name
    # accepted where the table says accept
    for name, state in (("profile_set_in_menu", "MENU"), ("profile_set_select_in_menu_leaves_the_menu", "MENU"),
                        ("profile_get_during_lead_in", "LEAD_IN"), ("profile_set_create_dose_only", "READY")):
        assert rules[state]["get" if name.startswith("profile_get") else "set"] == "accept"
        assert error_of(by_name[name]) is None
    assert by_name["profile_set_select_in_menu_leaves_the_menu"]["response"].endswith('"selected":true}}}}')
    # a start refusal of the grinder's own block, in the documented order
    chain = ["run_start_motor_disabled", "run_start_load_cell_not_connected", "run_start_load_cell_no_data", "run_start_load_cell_rate_invalid"]
    assert [error_of(by_name[n])[1] for n in chain] == [c for c in V["start_order"] if c not in ("COMMAND_IN_FLIGHT", "UPDATING", "NOT_READY")]


def test_pairs_follow_the_documented_rules():
    by_name = {p["name"]: p for p in V["pairs"]}
    # a BLE-task validation error beats UPDATING (7.1) and the handshake gate (4.1)
    assert error_of(by_name["profile_set_validation_beats_updating"])[1] == "OUT_OF_RANGE"
    assert "update in progress" in by_name["profile_set_validation_beats_updating"]["state"]
    assert error_of(by_name["run_start_validation_beats_updating"])[1] == "OUT_OF_RANGE"
    assert error_of(by_name["malformed_before_handshake_gets_field_error"])[1] == "OUT_OF_RANGE"
    # handshake pair: two broadcasts, in the documented order
    hello = by_name["appHello_handshake"]
    assert [list(strict_parse(m, request=False)["broadcast"])[0] for m in hello["broadcasts"]] == ["baseInfo", "periodInfo"]
    # stop is accepted whenever it is a stop: before the handshake, while updating, while a request is pending
    for name in ("run_stop_before_handshake", "run_stop_while_updating", "run_stop_while_a_request_is_pending", "run_stop_nothing_running",
                 "run_stop_during_lead_in", "run_stop_ignores_extra_keys"):
        assert '"accepted":true' in by_name[name]["response"], name
        assert by_name[name]["layer"] == "stop"
    # replace semantics: absent fields are cleared, an unchanged set stores nothing, a select needs a stored change
    cleared = parse_response(by_name["profile_set_replaces_and_clears"]["response"])[1]["data"]
    assert list(cleared) == ["dose", "changed", "stored", "selected"] and cleared["changed"] is True
    assert "14.5" in by_name["profile_set_replaces_and_clears"]["state"] and "600 rpm" in by_name["profile_set_replaces_and_clears"]["state"]
    kept = parse_response(by_name["profile_set_clears_size_and_unit_keeps_rpm"]["response"])[1]["data"]
    assert "grindSize" not in kept and "grindUnit" not in kept and kept["rpm"] == 600
    for name in ("profile_set_unchanged", "profile_set_unchanged_with_select_shows_nothing", "profile_set_rounds_to_unchanged",
                 "profile_set_unchanged_is_never_rate_limited"):
        data = parse_response(by_name[name]["response"])[1]["data"]
        assert (data["changed"], data["stored"], data["selected"]) == (False, False, False), name
    assert '"select":true' in by_name["profile_set_unchanged_with_select_shows_nothing"]["request"]
    for name in ("profile_set_create_dose_only", "profile_set_create_full", "profile_set_replaces_and_clears"):
        data = parse_response(by_name[name]["response"])[1]["data"]
        assert (data["changed"], data["stored"], data["selected"]) == (True, True, False), name
    for name in ("profile_set_select_shows_page", "profile_set_select_in_menu_leaves_the_menu"):
        data = parse_response(by_name[name]["response"])[1]["data"]
        assert (data["changed"], data["stored"], data["selected"]) == (True, True, True), name
    # null never clears (absent means none); the old GLink keys are plain unknown keys
    for name in ("profile_set_size_null_is_not_a_clear", "profile_set_unit_null_is_not_a_clear", "profile_set_rpm_null_is_not_a_clear",
                 "profile_set_dose_null", "profile_set_select_null"):
        assert error_of(by_name[name])[1] == "INVALID_PARAM", name
    for name, key in (("profile_set_old_index_key_refused", "index"), ("profile_get_selector_is_gone", "selector"),
                      ("run_start_with_profile_key_refused", "profile"), ("run_start_with_dose_key_refused", "dose"),
                      ("run_start_with_select_key_refused", "select")):
        assert error_of(by_name[name])[1:] == ("INVALID_PARAM", key), name
    # flag-false refusals name the field; a dose-only set works without the size and rpm flags
    for name, field in (("profile_set_size_refused_without_flag", "grindSize"), ("profile_set_unit_refused_without_flag", "grindUnit"),
                        ("profile_set_rpm_refused_without_flag", "rpm")):
        assert error_of(by_name[name])[1:] == ("INVALID_PARAM", field), name
    assert error_of(by_name["profile_set_refused_without_profile_flag"])[1] == "UNKNOWN_OP"
    assert error_of(by_name["run_start_refused_without_grind_by_weight_flag"])[1] == "UNKNOWN_OP"
    assert by_name["profile_set_dose_only_works_without_size_and_rpm_flags"]["caps"] == {"grindSize": False, "rpm": False}
    # get entries: only the set fields are present, in the documented order
    entry_table = tables(section("### 5.4 `grindProfile`"))[0]
    order = [bare(r[0]) for r in entry_table]
    assert order == ["dose", "grindSize", "grindUnit", "rpm"]
    for name in ("profile_get", "profile_get_dose_only", "profile_get_size_without_rpm", "profile_get_rpm_without_size"):
        data = parse_response(by_name[name]["response"])[1]["data"]
        assert list(data) == [k for k in order if k in data] and "dose" in data, name
        assert None not in data.values(), "an absent field is absent, never null"
    assert "grindUnit" not in parse_response(by_name["profile_get_rpm_without_size"]["response"])[1]["data"]
    assert error_of(by_name["profile_get_not_set"])[1] == "NOT_FOUND"


def test_start_never_touches_the_profile():
    """The decided start semantics: start carries only its own grams. The request has no other member, and the doc says so."""
    starts = [p for p in V["pairs"] if p["name"].startswith("run_start") and p["layer"] == "ui" and p["request"]]
    assert len(starts) >= 8
    for pair in starts:
        body = strict_parse(pair["request"])["request"]["grindRun"]
        assert set(body) == {"op", "grams"}, pair["name"]
    text = section("### 5.5 `grindRun`")
    assert "**A start never reads or writes the Profile Dose.**" in text
    assert "does not need a Profile Dose to exist" in text and "`INVALID_PARAM`" in text
    leave = next(p for p in V["pairs"] if p["name"] == "run_start_leaves_the_profile_alone")
    assert "afterwards the Profile Dose and the selected page are unchanged" in leave["state"]
    assert "always 3000" in text and "`grams` is required" in text
    assert error_of(next(p for p in V["pairs"] if p["name"] == "run_start_without_any_profile")) is None


PERIOD_ORDER = ("devState", "weight", "phase", "target", "leadInMs", "blocked", "resultSeq", "profileRev")


def validate_period(message: str) -> str:
    """One periodInfo message against the table of 5.3 and the rules of 6.5. Returns its devState."""
    fields = table_rows(section("### 5.3 `periodInfo`"))
    always = [bare(r[0]) for r in fields if bare(r[2]) == "always"]
    when = {bare(r[0]): bare(r[2]) for r in fields if bare(r[2]) != "always"}
    assert when == {"phase": "while GRINDING", "target": "while STARTING, GRINDING", "leadInMs": "while STARTING"}
    assert [bare(r[0]) for r in fields] == [k for k in PERIOD_ORDER], "documented member order"
    info = strict_parse(message, request=False)["broadcast"]["periodInfo"]
    state = info["devState"]
    assert state in V["devState"] and set(always) <= set(info), message
    assert set(info) <= set(always) | set(when), message
    assert ("phase" in info) == (state == "GRINDING") and (("leadInMs" in info) == (state == "STARTING")), message
    assert ("target" in info) == (state in ("STARTING", "GRINDING")), message
    if "phase" in info:
        assert info["phase"] in V["phase"]
    assert info["blocked"] in blocked_map()[state], message
    assert "selectProfile" not in info and "mode" not in info
    assert info["weight"] is None or isinstance(info["weight"], Decimal)
    for counter in ("resultSeq", "profileRev"):
        assert info[counter] == info[counter].to_integral_value() >= 0, message
    assert list(info) == [k for k in PERIOD_ORDER if k in info], "documented member order"
    return state


def test_period_info_and_result_fields_equal_the_doc_tables():
    seen_states = {validate_period(case["message"]) for case in V["period_cases"]}
    assert seen_states == set(V["devState"])
    blocked_seen = {strict_parse(c["message"], request=False)["broadcast"]["periodInfo"]["blocked"] for c in V["period_cases"]}
    assert blocked_seen == set(V["blocked"]) | {None}
    pair_messages = [m for p in V["pairs"] for m in p.get("broadcasts", []) if "periodInfo" in m]
    assert pair_messages, "periodInfo inside pairs is validated too"

    result_fields = first_column(section("### 5.6 `grindResult`"))
    assert result_fields == ["seq", "code", "target", "finalWeight", "weightSettled"]
    for item in V["result_broadcasts"]:
        result = strict_parse(item["message"], request=False)["broadcast"]["grindResult"]
        assert list(result) == result_fields, item["name"]
        assert result["code"] in V["resultCode"] and isinstance(result["weightSettled"], bool)
    assert {strict_parse(i["message"], request=False)["broadcast"]["grindResult"]["code"] for i in V["result_broadcasts"]} >= {"OK", "STOPPED"}
    get_pair = next(p for p in V["pairs"] if p["name"] == "result_get")
    assert list(parse_response(get_pair["response"])[1]["data"]) == result_fields

    # the set table and the set response
    set_table = tables(section("### 5.4 `grindProfile`"))[1]
    assert [bare(r[0]) for r in set_table] == ["dose", "grindSize", "grindUnit", "rpm", "select"]
    assert "`dose`, `grindSize`, `grindUnit`, `rpm`, `select`" in section("### 5.4 `grindProfile`"), "order of the field checks"
    data = parse_response(next(p for p in V["pairs"] if p["name"] == "profile_set_create_full")["response"])[1]["data"]
    assert list(data) == ["dose", "grindSize", "grindUnit", "rpm", "changed", "stored", "selected"]


# ---- document ----------------------------------------------------------------------------------------------------

def test_every_json_example_in_the_doc_parses_and_matches_a_vector():
    blocks = re.findall(r"```json\n(.*?)\n```", DOC, re.S)
    assert len(blocks) >= 12
    known = set()
    for pair in V["pairs"]:
        known.update(filter(None, [pair["request"], pair["response"]] + pair.get("broadcasts", [])))
    for group in ("period_cases", "result_broadcasts", "baseinfo_cases"):
        known.update(item["message"] for item in V[group])
    compacted = set()
    for text in known:
        try:
            compacted.add(compact(text))
        except ValueError:
            pass  # the deliberately malformed requests
    known = compacted
    for block in blocks:
        top = next(iter(json.loads(block)))
        assert top in ("request", "response", "broadcast"), block
        limit = LIMITS["JGBW_MAX_REQUEST_BYTES"] if top == "request" else LIMITS["JGBW_MAX_REPLY_BYTES"]
        assert len(compact(block).encode("utf-8")) <= limit
        strict_parse(block, request=(top == "request"))
        assert compact(block) in known, f"doc example not in the vectors: {block[:90]}"


def test_doc_has_the_required_sections_and_statements():
    headings = re.findall(r"^## (\d+)\. (.+)$", DOC, re.M)
    assert [int(n) for n, _ in headings] == list(range(1, 12))
    titles = [t for _, t in headings]
    assert titles[0].startswith("Scope and trust model") and titles[1] == "GATT" and titles[2].startswith("Fragment frame v1")
    assert titles[3].startswith("JSON envelopes") and titles[4] == "Objects" and titles[5] == "Vocabularies"
    assert titles[6].startswith("State and write rules") and titles[7].startswith("Cadence and MTU")
    assert titles[8] == "Versioning" and titles[9] == "Differences from Motto80" and titles[10].startswith("Client checklist")
    assert DOC.startswith("# jaapp-gbw: Smart Grind By Weight link protocol v1")
    head = DOC.split("## 1.")[0]
    # the unauthenticated-start risk, stated plainly, at the top and in section 1
    assert "Anyone within Bluetooth range can start your grinder" in head
    assert "**start a grind.**" in section("## 1. Scope and trust model")
    assert "no authentication and no pairing" in head.lower()
    # the decisions that shape the contract
    text = section("### 5.4 `grindProfile`")
    assert "**replaces the whole Profile Dose.**" in text and "Absent means none" in text and "`null` is `INVALID_PARAM`" in text
    assert "removal is not part of this protocol" in text and "touch only" in text
    assert "**stored change**" in text and "from a menu page" in text and "never does so while a grind runs" in text
    assert "compares first" in text and "writes no flash" in text
    assert "GLINK" not in DOC
    assert "S-B" not in DOC and "expectDose" in DOC  # expectDose only as a named unknown key
    assert "capability block" in section("### 5.2 `baseInfo`") and "`caps`" in DOC
    assert V["version"] == 1 and "proto" in DOC
    # the throughput sentence of section 8 follows the real vectors (12 payload bytes per notification)
    pair = V["pairs"][0]["broadcasts"]
    for name, message in (("baseInfo", pair[0]), ("periodInfo", pair[1]),
                          ("grindProfile` `set` response", next(p for p in V["pairs"] if p["name"] == "profile_set_create_full")["response"])):
        size = len(message.encode("utf-8"))
        assert f"(about {round(size, -1)} bytes) is {-(-size // 12)}" in section("## 8."), name


# ---- prose numbers ------------------------------------------------------------------------------------------------

WORD_NUMBERS = {"Ten": 10}


def test_numbers_in_the_prose_equal_the_constants():
    # "N ms (`JGBW_X`)", "N s (`JGBW_X`)", "N bytes (`JGBW_X`)" anywhere in the document
    found = re.findall(r"(\d[\d ]*\d|\d)\s+(ms|s|bytes)\s+\(`(JGBW_\w+)`[,)]", DOC)
    named = {name for _, _, name in found}
    for needed in ("JGBW_START_LEAD_IN_MS", "JGBW_REASSEMBLY_TIMEOUT_MS", "JGBW_HANDSHAKE_TIMEOUT_MS",
                   "JGBW_BAD_FRAME_WINDOW_MS", "JGBW_WRITE_MIN_INTERVAL_MS", "JGBW_UI_REPLY_TIMEOUT_MS",
                   "JGBW_PERIOD_HEARTBEAT_MS", "JGBW_PERIOD_GRINDING_FAST_MS", "JGBW_PERIOD_GRINDING_SLOW_MS",
                   "JGBW_MAX_REQUEST_BYTES", "JGBW_MAX_REPLY_BYTES", "JGBW_DEFAULT_PACKET_BYTES"):
        assert needed in named, f"{needed} is not stated next to its number in the prose"
    for number_, unit, name in found:
        value = int(number_.replace(" ", "")) * (1000 if unit == "s" else 1)
        assert value == LIMITS[name], f"{number_} {unit} next to {name}: the constant is {LIMITS[name]}"
    for word, name in re.findall(r"(\w+) \(`(JGBW_BAD_FRAME_LIMIT)`\)", DOC):
        assert WORD_NUMBERS[word] == LIMITS[name]
    # dose and grind size ranges in prose
    ranges = set(re.findall(r"(\d+\.\d) to (\d+\.\d) g", DOC))
    dose = (f"{LIMITS['JGBW_DOSE_MIN_G']:.1f}", f"{LIMITS['JGBW_DOSE_MAX_G']:.1f}")
    assert ranges <= {dose, ("0.0", f"{LIMITS['JGBW_GRIND_SIZE_MAX']:.1f}")}, ranges
    assert dose in ranges
    assert re.findall(r"0\.0 to (\d+\.\d)", DOC) == [f"{LIMITS['JGBW_GRIND_SIZE_MAX']:.1f}"] * len(
        re.findall(r"0\.0 to (\d+\.\d)", DOC))
    assert re.findall(r"0 to (\d{4})\b", DOC) and set(re.findall(r"0 to (\d{4})\b", DOC)) <= {str(LIMITS["JGBW_RPM_MAX"]), "1500"}  # 1500: Motto80's rpm clamp, section 10
    # the lead-in: "3 s" in prose and 3000 in the examples
    assert LIMITS["JGBW_START_LEAD_IN_MS"] == 3000 and '"leadInMs":3000' in DOC
    assert all(int(n) * 1000 == LIMITS["JGBW_START_LEAD_IN_MS"] for n in re.findall(r"lead-in of (\d+) s", DOC))
    # structural limits stated in words
    assert f"at most {LIMITS['JGBW_JSON_MAX_DEPTH']} objects deep" in DOC
    assert f"1 to {LIMITS['JGBW_JSON_KEY_MAX_LEN']} characters" in DOC
    assert f"at most {LIMITS['JGBW_JSON_STRING_MAX_LEN']} bytes" in DOC
    assert f"at most {LIMITS['JGBW_JSON_NUMBER_MAX_LEN']} characters" in DOC
    assert f"up to {LIMITS['JGBW_GRIND_UNIT_MAX_LEN']} characters" in DOC
    assert f"more than {LIMITS['JGBW_GRIND_UNIT_MAX_LEN']} characters" in DOC
    assert f"less than {LIMITS['JGBW_BAD_FRAME_WINDOW_MS']:,} ms".replace(",", " ") in DOC
    assert f"at least {LIMITS['JGBW_FAST_MTU_MIN']}" in DOC
    assert f"1 to {LIMITS['JGBW_MAX_MESSAGE_BYTES']}" in DOC and f"above {LIMITS['JGBW_MAX_MESSAGE_BYTES']}" in DOC
    assert f"above {LIMITS['JGBW_MAX_REQUEST_BYTES']}" in DOC


def test_unit_charset_sentence_equals_the_reference_charset():
    row = next(r for r in tables(section("### 5.4 `grindProfile`"))[1] if bare(r[0]) == "grindUnit")[2]
    sentence = re.search(r"of (`A-Z a-z 0-9`.*?) ;?empty", row.replace("; empty", " empty")).group(1)
    chars = set()
    for token in re.findall(r"`([^`]+)`", sentence):
        if token == "A-Z a-z 0-9":
            chars |= set("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789")
        else:
            chars.add(token)
    chars.add(" ")  # the word "space" between the backticked tokens
    assert "space" in sentence and chars == UNIT_CHARS


def test_flash_wear_and_safety_statements():
    partitions = (ROOT / "partitions.csv").read_text(encoding="utf-8")
    assert re.search(r"^nvs,\s*data,\s*nvs,\s*0x9000,\s*20K", partitions, re.M)
    assert "NVS partition is 20 KB" in DOC and "slows flash wear but does **not** prevent it" in DOC
    assert "Motto80 protocol, whose transport jaapp-gbw copies, withholds remote start" in DOC
    assert "stop nothing: any central can send `appHello`" in DOC
    assert "does **not** stop the client from sending another `start` immediately" in DOC
    flat = " ".join(DOC.replace("> ", " ").split())
    assert "Nothing is encrypted" in flat and "is not a security boundary" in flat
