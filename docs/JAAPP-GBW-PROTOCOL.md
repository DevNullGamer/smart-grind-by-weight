# jaapp-gbw: Smart Grind By Weight link protocol v1 (contract)

jaapp-gbw is the Bluetooth Low Energy protocol of the Smart Grind By Weight grinder (GBW) for other devices, first of all a
GaggiMate. The grinder announces "I am a grinder that can grind by weight" together with flags for what else it accepts,
reports its state and the live weight, takes a **profile dose** (grams, with an optional display-only grind size and rpm) and
can show it on its PROFILE page, starts a grind of a given weight, stops a grind, and delivers the final weight with a result
code.

This document is the contract between the grinder firmware and any client. The same rules are executable:
`tools/tests/jgbw_vectors.json` holds the conformance vectors (golden frame bytes, reader cases, request/response pairs for
every object, operation and error code, number and grind size cases, hostile `baseInfo` cases), and
`tools/tests/test_jgbw_contract.py` keeps the document, the vectors and the constants in `src/config/bluetooth.h` equal.

| | |
|---|---|
| Protocol name (`device` in `baseInfo`, also the advertised BLE name) | `jaapp-gbw` |
| Protocol version (`proto` in `baseInfo`) | 1 |
| Status | v1; the firmware serves the transport, the handshake and `stop`, reports `devState` UNKNOWN and advertises every capability as false until its UI side is wired (chg006 step 7) |
| Conventions | the Bookoo Motto80 BLE protocol (transport, envelopes, handshake, broadcasts, error object) |
| Document language | English; field names and codes are case-sensitive |

> **Safety: jaapp-gbw has no authentication and no pairing. Anyone within Bluetooth range can start your grinder.**
> The Motto80 protocol, whose transport jaapp-gbw copies, withholds remote start for safety reasons ("under safety
> evaluation"). jaapp-gbw adds a start without any authentication, so its trust model is weaker than Motto80's. While the
> "GaggiMate link" (or Bluetooth) is on, anyone in radio range (typically 10 to 30 m, more with an antenna) can read the
> state and the live weight, replace the Profile Dose and the displayed grind size and rpm, bring the PROFILE page to the
> front, stop a running grind, occupy the one BLE connection, and **start a weight-mode grind of 5.0 to 60.0 g**. Nothing is
> encrypted. The only protections are listed in 1.1, and none of them is security. Do not use this link where a stranger
> within radio range, or a service situation with the hopper open and the grinder not switched off, is a concern.

## 1. Scope and trust model

jaapp-gbw is a local, short-range, cooperative protocol. It is not a security boundary.

### 1.1 What an unauthenticated peer can do

In range of the grinder, with the link enabled, any BLE central can:

- see the state, the live weight, the serial code (`snCode`), the stored Profile Dose and the last grind result, and
  eavesdrop on everything (nothing is encrypted);
- replace the Profile Dose (5.0 to 60.0 g), the displayed grind size and the displayed rpm, and pull the grinder from a menu
  page to the PROFILE page (`select`). This is a nuisance: the user reads the number on the screen before pressing START;
- stop any running grind or motor test (`stop` is always accepted, also before the handshake);
- occupy the single BLE connection, which blocks GaggiMate, `grinder.py`, the web flasher and WiFi updates;
- **start a grind.** Preconditions: the READY screen, no dialog, no start block, no update. A start grinds the given
  weight (5.0 to 60.0 g) in weight mode. The existing grind safety aborts (stale sensor, tare, no flow, stall, negative
  weight, 60 s timeout, motor deadman) all apply; no safety logic is bypassed. Realistic consequences: wasted beans,
  noise, a spill if no cup is present, and the burrs turning if someone is servicing the hopper without having switched
  the grinder off. The last case is the real physical risk.

What the protocol does to limit this, honestly stated:

- Every start has a fixed lead-in of 3 s (`JGBW_START_LEAD_IN_MS`) in which a person at the grinder can cancel it by touch
  (or STOP, or a `stop` request). The decision is made again at the end of the lead-in. The lead-in cannot be skipped, but
  a cancelled lead-in does **not** stop the client from sending another `start` immediately. The only remedies are
  switching the "GaggiMate link" (or Bluetooth) off in the grinder's menu, or cutting power.
- Starts are accepted only on the READY screen, only for 5.0 to 60.0 g, and only one start is in flight.
- A profile write never happens while a grind runs, on the grind-complete screen, on the edit screen or in calibration and
  dialogs; it is refused there and the grinder queues nothing.
- The handshake gate and its timeout (section 2) stop nothing: any central can send `appHello`.
- Writes that change a stored value are limited to one per second. This slows flash wear but does **not** prevent it:
  the NVS partition is 20 KB, and a sustained one write per second could wear it out in months to a couple of years
  (an estimate, not a measurement).

A future authentication layer can be added as one more business object without breaking v1 (see 9).

### 1.2 Compatibility with Motto80

jaapp-gbw copies the Motto80 transport and conventions (GATT shape, fragment frame v1, `request` / `response` /
`broadcast` envelopes, `appHello`, `baseInfo` and `periodInfo`, the `{code, message, field}` error object, no request
ids, no pairing). A client library that implements Motto80's frame layer, envelope handling and handshake can be reused
unchanged. The business objects differ (a grinder with a scale instead of a motorised burr grinder), and the service
UUIDs differ, so a driver for jaapp-gbw is a separate driver on top of the same transport. Section 10 lists every
difference and extension.

## 2. GATT

| Purpose | UUID | Properties |
|---|---|---|
| Service | `6a676277-0001-4aff-b7f7-6a6161707021` | Primary service |
| RX (client to device) | `6a676277-0002-4aff-b7f7-6a6161707021` | Write, Write Without Response |
| TX (device to client) | `6a676277-0003-4aff-b7f7-6a6161707021` | Notify (CCCD 0x2902) |

UUID scheme (analogue of Motto80's `4d543830-0001-4b80-8f00-424f4f4b4f4f`): the first group `6a676277` is ASCII "jgbw",
the last group `6a6161707021` is ASCII "jaapp!", the third and fourth group (`4aff`, `b7f7`) were drawn at random in the
shape of a version-4 UUID with RFC variant bits, and the second group numbers the attributes (`0001` service, `0002` RX,
`0003` TX). The three UUIDs are checked against every other UUID in `src/config/bluetooth.h`,
the Motto80 UUIDs and the Nordic UART UUIDs: there is no collision.

- **Discovery.** The advertised device name is `jaapp-gbw` (no serial suffix; two grinders in range are told apart by
  address and by `snCode`), the address is a public address. The service UUID is **not** in the advertisement, so a client
  finds the device by name or MAC and then discovers the services. Verify name and MAC before you connect. A grinder that
  still runs firmware with the older name `GrindByWeight` does not speak jaapp-gbw.
- **No pairing, no link encryption, no bonding.** The grinder accepts one connection at a time. Do not send secrets over
  this channel.
- **Write mode.** Writing RX with response is recommended; Write Without Response is accepted. Either way the client
  must keep the fragment order.
- **Connection sequence.** Connect, discover the service, check that RX is writable and TX has Notify, subscribe to TX,
  send `appHello`, wait for `periodInfo` (the device sends it at least every 2 s, so "no `periodInfo` within 5 s" means
  the channel is not ready).
- **Disconnect.** See 7.4: every disconnect clears all per-connection state. After reconnecting, subscribe to TX again
  and resend `appHello`.
- **Handshake gate.** Until `appHello` has been processed, every request that passes the field checks (4.1 step 5),
  except `appHello` and `grindRun` `stop`, is answered with `INVALID_STATE` ("handshake required"; this is the only
  use of `INVALID_STATE`). A client that has not sent `appHello` within 10 s (`JGBW_HANDSHAKE_TIMEOUT_MS`) of connecting is
  disconnected. A handshaken client may stay connected silently.
- **Update exclusion.** While a firmware update runs the grinder refuses new connections, and the requests of an
  existing connection are answered as described in 7.1 (`UPDATING`, except `stop` and `appHello`).

## 3. Fragment frame v1

Identical to Motto80. Each RX write and each TX notification carries exactly one fragment. All multi-byte integers are
little-endian.

### 3.1 Header

| Offset | Length | Field | Meaning |
|---:|---:|---|---|
| 0 | 1 | `magic` | `0xA5` |
| 1 | 1 | `version` | `0x01` |
| 2 | 2 | `sequence` | same for every fragment of one JSON message; not consecutive across messages; the sender may reuse a value; never use it to correlate a request with a response |
| 4 | 2 | `totalLength` | byte length of the whole UTF-8 JSON message, 1 to 4096 |
| 6 | 2 | `offset` | byte offset of this fragment's payload within the whole message |
| 8 | N | `payload` | a slice of the UTF-8 JSON, N at least 1 |

### 3.2 Sender rules (both directions)

- The first fragment has offset 0. Each next fragment's offset equals the number of payload bytes already sent. The
  message is complete when `offset + N == totalLength`.
- A packet (header plus payload) is at most `min(ATT MTU - 3, 512)` bytes. If the MTU is not known, use 20 bytes
  (`JGBW_DEFAULT_PACKET_BYTES`, valid at the default MTU of 23): 12 payload bytes per fragment.
- Send the fragments of a message in order and without interleaving another message. The device never interleaves
  messages, so a client needs only one reassembler.
- Compact JSON (no whitespace between tokens) is recommended on the wire. No checksum or CRC.
- A request is at most 512 bytes (`JGBW_MAX_REQUEST_BYTES`); a response or broadcast is at most 1024 bytes
  (`JGBW_MAX_REPLY_BYTES`). The device declares `maxRequestBytes` in `baseInfo`.

### 3.3 Receiver rules (both directions)

Valid rules for the device and for a client reassembling TX:

1. A fragment with bad magic or version, a packet of 8 bytes or fewer (no payload), `totalLength` of 0 or above 4096,
   `offset >= totalLength`, or a payload running past `totalLength` is a **bad fragment**: it is dropped, and so is any
   message in progress.
2. A fragment with `offset == 0` starts a new message and drops an incomplete one. One message is reassembled at a time.
3. A fragment with `offset > 0` is valid only if a message is in progress and its `sequence` and `totalLength` equal the
   message's and its offset equals the bytes received so far. Otherwise it is a bad fragment and the message in
   progress is dropped.
4. An incomplete message expires when more than 2000 ms (`JGBW_REASSEMBLY_TIMEOUT_MS`) pass between two fragments. A
   gap of exactly 2000 ms is still allowed. The next fragment of an expired message is a bad fragment (rule 3).
5. **Device only.** A first fragment with `totalLength` above 512 is answered once with `PAYLOAD_TOO_LARGE` (object
   `error`). The remaining fragments of that message (same `sequence` and `totalLength`) are discarded silently and are
   not bad fragments. This discard state ends like a message in progress: after a gap of more than 2000 ms between
   fragments, or when a fragment with `offset == 0` arrives. A continuing fragment after it ended is a bad fragment.
6. **Device only.** Ten (`JGBW_BAD_FRAME_LIMIT`) bad fragments within 10 s (`JGBW_BAD_FRAME_WINDOW_MS`) disconnect the
   client; a bad fragment counts together with the earlier ones that are less than 10 000 ms older.
7. The reassembled bytes are one UTF-8 JSON message, judged by section 4.

### 3.4 Limits and constants

All of these are defined in `src/config/bluetooth.h` with exactly these names and values.

| Constant | Value | Meaning |
|---|---|---|
| `JGBW_PROTO_VERSION` | 1 | `proto` in `baseInfo` |
| `JGBW_FRAME_MAGIC` | 165 | `0xA5` |
| `JGBW_FRAME_VERSION` | 1 | `0x01` |
| `JGBW_FRAME_HEADER_BYTES` | 8 | header size |
| `JGBW_DEFAULT_PACKET_BYTES` | 20 | packet size when the MTU is unknown |
| `JGBW_MAX_PACKET_BYTES` | 512 | upper bound of the packet size |
| `JGBW_MAX_MESSAGE_BYTES` | 4096 | `totalLength` above this is a bad fragment |
| `JGBW_MAX_REQUEST_BYTES` | 512 | larger requests get `PAYLOAD_TOO_LARGE` |
| `JGBW_MAX_REPLY_BYTES` | 1024 | largest response or broadcast |
| `JGBW_REASSEMBLY_TIMEOUT_MS` | 2000 | gap that expires an incomplete message |
| `JGBW_HANDSHAKE_TIMEOUT_MS` | 10000 | no `appHello` after connect: disconnect |
| `JGBW_BAD_FRAME_LIMIT` | 10 | bad fragments that disconnect |
| `JGBW_BAD_FRAME_WINDOW_MS` | 10000 | window of `JGBW_BAD_FRAME_LIMIT` |
| `JGBW_JSON_MAX_DEPTH` | 4 | object nesting in a request |
| `JGBW_JSON_KEY_MAX_LEN` | 32 | longest key |
| `JGBW_JSON_STRING_MAX_LEN` | 32 | longest string value, in bytes |
| `JGBW_JSON_NUMBER_MAX_LEN` | 15 | longest number token, in characters |
| `JGBW_DOSE_MIN_G` | 5.0 | smallest `dose` of `set` and `grams` of `start` |
| `JGBW_DOSE_MAX_G` | 60.0 | largest `dose` of `set` and `grams` of `start` |
| `JGBW_GRIND_SIZE_MAX` | 999.9 | largest `grindSize` |
| `JGBW_GRIND_UNIT_MAX_LEN` | 6 | longest `grindUnit` after trimming |
| `JGBW_RPM_MAX` | 9999 | largest `rpm` |
| `JGBW_START_LEAD_IN_MS` | 3000 | lead-in of every BLE start |
| `JGBW_WRITE_MIN_INTERVAL_MS` | 1000 | minimum time between two stored changes |
| `JGBW_UI_REPLY_TIMEOUT_MS` | 1000 | the UI task must answer within this, else `UI_BUSY` |
| `JGBW_PERIOD_HEARTBEAT_MS` | 2000 | `periodInfo` when nothing changed |
| `JGBW_PERIOD_GRINDING_FAST_MS` | 250 | `periodInfo` while GRINDING, MTU at least `JGBW_FAST_MTU_MIN` |
| `JGBW_PERIOD_GRINDING_SLOW_MS` | 1000 | `periodInfo` while GRINDING, smaller MTU |
| `JGBW_FAST_MTU_MIN` | 100 | MTU from which the fast cadence is used |

`src/config/bluetooth.h` also defines `JGBW_PROTOCOL_NAME` (`jaapp-gbw`), the three UUIDs of section 2, and no other `JGBW_`
constant.

### 3.5 Worked example

The handshake request (compact, 43 bytes) with sequence 1 and 20-byte packets (12 payload bytes each) is four
fragments, offsets 0, 12, 24 and 36. The bytes of each packet (hex) are:

```text
A5 01 01 00 2B 00 00 00 7B 22 72 65 71 75 65 73 74 22 3A 7B
A5 01 01 00 2B 00 0C 00 22 61 70 70 48 65 6C 6C 6F 22 3A 7B
A5 01 01 00 2B 00 18 00 22 6F 70 22 3A 22 68 61 6E 64 73 68
A5 01 01 00 2B 00 24 00 61 6B 65 22 7D 7D 7D
```

Reading the first header: `A5` magic, `01` version, `01 00` sequence 1, `2B 00` totalLength 43, `00 00` offset 0. The payload
`7B 22 72 65 71 75 65 73 74 22 3A 7B` is `{"request":{`. The second packet has offset `0C 00` = 12, the third `18 00` = 24,
the fourth `24 00` = 36 and carries the last 7 bytes (`ake"}}}`): 36 + 7 = 43, so the message is complete. With any
negotiated ATT MTU of 54 or more the same request is a single 51-byte packet (see the vectors,
`handshake_single_packet_seq_0x0102`, which also shows a sequence of 0x0102 stored as `02 01`).

## 4. JSON envelopes

Every message is one UTF-8 JSON object with exactly one top-level member:

| Top-level | Direction | Content |
|---|---|---|
| `request` | client to device | exactly one business object |
| `response` | device to client | the result of one request, under the object name of the request |
| `broadcast` | device to client | one or more business objects (in v1 the device sends one per message) |

There are no request ids. A client sends one request at a time and matches the response by the object name. A second
request while one is pending is answered with `BUSY`.

Success:

```json
{"response":{"grindProfile":{"result":"success","data":{"dose":18.0,"grindSize":14.5,"grindUnit":"um","rpm":600}}}}
```

Failure (`field` only when the error belongs to one field; paths use dots from the business object; `message` is short
English text for logs and **not** a contract, `code` is):

```json
{"response":{"grindProfile":{"result":"fail","error":{"code":"OUT_OF_RANGE","message":"dose out of range","field":"dose"}}}}
```

Only the first error is returned and the whole request is rejected: nothing is applied. If the failing request cannot be
addressed to a known object (broken JSON, unknown object, no object, too large, a bad top level), the failure is
returned under the pseudo-object `error`:

```json
{"response":{"error":{"result":"fail","error":{"code":"MALFORMED_JSON","message":"malformed json"}}}}
```

### 4.1 Order of checks

The first failing step is the answer:

1. Frame level (section 3.3). A message above 512 bytes: `PAYLOAD_TOO_LARGE`.
2. Reader (4.2): `MALFORMED_JSON`.
3. Envelope. Any top-level member other than `request` (for example `response` or `broadcast` sent by a client): `INVALID_PARAM`,
   field is that key (the first one in message order). A top-level object without members: `MISSING_FIELD`, field `request`.
   Then `request` must be an object (`INVALID_PARAM`, field `request`) with exactly one member (zero: `MISSING_FIELD`; more:
   `INVALID_PARAM`; field `request` in both), whose name is a request object (`UNKNOWN_OBJECT`) and whose value is an
   object (`INVALID_PARAM`, field is the object name, answered under that object).
4. `grindRun` `stop` is executed here (5.5), whatever follows, even before the handshake and while a request is
   pending. A message is a stop if it passes the reader and the envelope and the object is `grindRun` with `op` equal
   to `stop`; other members of the object are ignored.
5. Operation and fields on the BLE task: `op` (`MISSING_FIELD`, `INVALID_PARAM`, `UNKNOWN_OP`; an operation whose
   capability flag is false is `UNKNOWN_OP`), unknown keys (`INVALID_PARAM`, field is the key), then the fields in the
   order they are listed in section 5: required fields, types, capability flags, ranges. This comes before the
   handshake gate: a malformed request before `appHello` gets its field error, not `INVALID_STATE`.
6. Handshake gate: `INVALID_STATE`, unless the object is `appHello`.
7. Pending request: `BUSY`.
8. The state checks and the write or start decision on the UI task (section 7). The UI task answers within 1000 ms
   (`JGBW_UI_REPLY_TIMEOUT_MS`), otherwise `UI_BUSY`; a request that timed out is **not** applied (7.4).

### 4.2 Reader rules for incoming JSON (strict)

The device accepts only a conservative subset of JSON in requests. Violations are `MALFORMED_JSON` (no `field`).

1. The message is one object; only whitespace (space, tab, CR, LF) may surround tokens and follow the object. No BOM, no
   NUL, no text after the closing brace, not empty.
2. **No string escapes.** A backslash anywhere in a string is refused, so `\"`, `\\`, `\n` and `\uXXXX` never reach the
   device. Raw control characters (below 0x20) in a string are refused. Bytes of 0x80 and above are not validated by
   the reader; the fields that have a charset refuse them (`grindUnit`).
3. Keys consist of `A-Za-z0-9_` only, 1 to 32 characters. Duplicate keys in one object, at any level, are refused.
4. String values are at most 32 bytes.
5. Nesting is at most 4 objects deep: the top-level object is depth 1, so `request` (2), the business object (3) and one
   more level (4) that no v1 request uses. Requests contain **no arrays**.
6. Numbers follow the JSON grammar `-?(0|[1-9][0-9]*)(\.[0-9]+)?` **without exponent** (`1e2` is refused, as are `NaN`,
   `Infinity`, `+1`, `.5`, `5.`, `018`), and a number token has at most 15 characters.
7. Literals are `true`, `false` and `null`, nothing else (lower case).

After the reader, the business rules of section 5 apply. Any key that is not listed for the operation is refused in
`grindProfile`, `grindRun` and `grindResult` with `INVALID_PARAM` and the key as `field` (`colour`, `index`, `selector`,
`profile`, `dose` on a start, `seq` on a result `get`), so a typo never silently does nothing. The only exception is `stop` (4.1). Unknown keys inside `appHello`
are ignored.

An **integer** field (`rpm`) accepts any number token whose value is a whole number: `600`, `600.0`, `-0` (zero).
`600.5` is `INVALID_PARAM`. The value is compared as a number of up to 15 characters, with no wrap-around.

A **boolean** field (`select`) accepts the literals `true` and `false` only: `1`, `0`, `"true"` and `null` are
`INVALID_PARAM`.

### 4.3 Numbers the device sends

Weights, doses, targets and grind sizes are always written with exactly one decimal (`18.0`, `-0.3`, `0.0`). Counters,
times and `rpm` are plain integers. A client must accept any JSON number.

### 4.4 Rounding of incoming decimals

`dose`, `grams` and `grindSize` (not the whole-number `rpm`) are rounded to 0.1 on the **decimal digits as written**, half
away from zero (not on a binary float), and the range is checked **after** rounding. `18.04` becomes `18.0`, `18.05` becomes
`18.1`, `4.95` becomes `5.0` and is valid, `4.94` becomes `4.9` and is `OUT_OF_RANGE`, `-0.04` becomes `0.0` (valid for
`grindSize`). Two values that round to the same number are the same value (no flash write, `changed` is false).

### 4.5 Injection safety

The device echoes only fixed strings: error `message` texts and enumerated vocabulary values. The only client-controlled
strings that appear in any output are the key names in an error `field`, which the reader limits to `A-Za-z0-9_`, and the
stored `grindUnit`, which is limited to a fixed charset (5.4). A device implementation must never pass `grindUnit` (or
any client string) as a printf or LVGL format string; it is data.

## 5. Objects

| Object | Used in | Operations |
|---|---|---|
| `appHello` | `request` | `handshake` |
| `baseInfo` | `broadcast` | (none) |
| `periodInfo` | `broadcast` | (none) |
| `grindProfile` | `request`, `response` | `get`, `set` |
| `grindRun` | `request`, `response` | `start`, `stop` |
| `grindResult` | `request`, `response`, `broadcast` | `get` |

The three fixed profiles of the grinder (SINGLE, DOUBLE, CUSTOM) are not part of the protocol: only the Profile Dose
(profile 3 on the grinder) is exposed, and the protocol never names an index.

### 5.1 `appHello`

```json
{"request":{"appHello":{"op":"handshake"}}}
```

`op` must be `handshake` (`MISSING_FIELD`, `UNKNOWN_OP`). On success there is no direct response; a failure is answered
like any other request. Afterwards the device sends the broadcast `baseInfo` once and then `periodInfo`, each as its own
message. A repeated `appHello` is allowed and sends both broadcasts again. Unknown keys are ignored.

### 5.2 `baseInfo` (broadcast, once per handshake)

| Field | Type | Meaning |
|---|---|---|
| `device` | string | `jaapp-gbw` |
| `proto` | int | protocol version, 1 |
| `fwVersion` | string | firmware version, for example `1.5.0` |
| `releaseVer` | int | firmware build number (`BUILD_NUMBER`) |
| `snCode` | string | serial code, 12 lower-case hex digits from the chip's factory MAC |
| `maxRequestBytes` | int | largest request, 512 |
| `caps` | object | what this grinder accepts, see below |

```json
{"broadcast":{"baseInfo":{"device":"jaapp-gbw","proto":1,"fwVersion":"1.5.0","releaseVer":640,"snCode":"7c2a3f10b4d8","maxRequestBytes":512,"caps":{"grindByWeight":true,"profile":true,"grindSize":true,"rpm":true,"doseMin":5.0,"doseMax":60.0,"grindSizeMax":999.9,"rpmMax":9999}}}}
```

`caps` is the **capability block**. Capabilities are explicit on the wire, so a later firmware can add or drop one without a
protocol bump.

| Field | Type | Meaning |
|---|---|---|
| `grindByWeight` | bool | the grinder grinds a given weight itself: `grindRun` `start` is accepted |
| `profile` | bool | the grinder takes a profile dose: `grindProfile` `set` and `get` are accepted |
| `grindSize` | bool | `set` accepts `grindSize` and `grindUnit` (only meaningful with `profile`) |
| `rpm` | bool | `set` accepts `rpm` (only meaningful with `profile`) |
| `doseMin` | number | smallest `dose` and `grams`, 5.0 (g) |
| `doseMax` | number | largest `dose` and `grams`, 60.0 (g) |
| `grindSizeMax` | number | largest `grindSize`, 999.9 |
| `rpmMax` | int | largest `rpm`, 9999 |

How a client must read `baseInfo` (hostile or odd messages included; every case is in the vectors, `baseinfo_cases`):

1. The grinder is usable only if `device` is exactly the string `jaapp-gbw` and `proto` is the whole number 1 (`1.0` is fine,
   `"1"` and `2` are not). Anything else: do not talk to it.
2. A capability flag is true only if the member is present and is the JSON literal `true`. Missing, `false`, `null`, a string,
   a number, an object: false. A missing or non-object `caps` means every flag is false.
3. `grindSize` and `rpm` count only while `profile` is true; otherwise they are false.
4. A limit that is missing or not a number takes the protocol value above. A number outside the protocol range is clamped into
   it (`doseMin` and `doseMax` to 5.0 to 60.0, `grindSizeMax` to 0.0 to 999.9, `rpmMax` to 0 to 9999); `rpmMax` that is not a
   whole number takes the protocol value. A grinder may therefore narrow a range, never widen it.
5. If `doseMin` is above `doseMax` after step 4, there is no usable dose range: `grindByWeight` and `profile` are false.
6. A client sends a field only when its flag is true and the value lies inside its limit. Unknown members of `baseInfo` and
   `caps` are ignored.

### 5.3 `periodInfo` (broadcast)

Sent right after `baseInfo`, immediately on a change (section 8), and at least every 2 s.

| Field | Type | Present | Meaning |
|---|---|---|---|
| `devState` | string | always | see 6.1 |
| `weight` | number or null | always | live weight in g, 0.1 resolution, may be negative; `null` if the sensor reading is invalid |
| `phase` | string | while GRINDING | grind phase, see 6.2 |
| `target` | number | while STARTING, GRINDING | target weight in g, one decimal |
| `leadInMs` | int | while STARTING | milliseconds until the lead-in ends |
| `blocked` | string or null | always | the reason a start would be refused right now, or `null`; see 6.5 |
| `resultSeq` | int | always | `seq` of the last `grindResult`, 0 if none since boot |
| `profileRev` | int | always | profile revision, see below |

Fields marked "while ..." are absent otherwise (not `null`). A client must tolerate unknown `devState` and `phase`
strings (any non-empty string) without disconnecting or failing to parse the message.

`profileRev` is a counter that increases by at least one whenever the stored Profile Dose (dose, grind size, grind unit or rpm)
changes, or comes into or goes out of existence, **from any origin** (this protocol, touch, web panel, factory reset). It
is 0 after boot, never decreases while the grinder runs, and every change is sent immediately, subject to the cap of section
8 while GRINDING. A client re-reads the profile with `grindProfile` `get` when it differs from the value it last saw; this
is how it learns about edits made on the grinder. A client must **not** write the profile back because `profileRev` rose: an
edit by touch is the user's choice, and the client's next push comes with its next profile selection.

```json
{"broadcast":{"periodInfo":{"devState":"GRINDING","weight":7.3,"phase":"PREDICTIVE","target":18.0,"blocked":"NOT_READY","resultSeq":4,"profileRev":2}}}
```

### 5.4 `grindProfile`

The **Profile Dose** is the one stored profile this protocol can write (profile 3 on the grinder). It exists only after a
client has set a dose or it has been entered on the grinder; until then `get` is `NOT_FOUND`. It persists across reboots. It
is removed on the grinder itself (touch only, or a factory reset); removal is not part of this protocol. A client sees a
removal through `profileRev` and `get`.

Entry (`data` of `get` and `set`; a field the profile does not have is **absent**, never `null`):

| Field | Type | Meaning |
|---|---|---|
| `dose` | number | stored weight in g (may be above 60.0 for a profile entered by touch; the protocol range applies to writes and starts) |
| `grindSize` | number | display-only grind size, 0.0 to 999.9; present only when set |
| `grindUnit` | string | display label of the size, at most 6 characters; present only with a size and only when set |
| `rpm` | int | display-only rpm label, 0 to 9999; present only when set |

**`get`**: `{"op":"get"}` returns the entry, or `NOT_FOUND` when there is no Profile Dose. It takes no other key.

```json
{"request":{"grindProfile":{"op":"get"}}}
```

```json
{"response":{"grindProfile":{"result":"success","data":{"dose":18.0,"grindSize":14.5,"grindUnit":"um","rpm":600}}}}
```

**`set`** **replaces the whole Profile Dose.** Absent means none: a field the request does not carry is cleared on the
grinder, so a client sends the full profile every time and needs no `null` logic (`null` is `INVALID_PARAM`).

| Field | Type | Rules |
|---|---|---|
| `dose` | number | required; 5.0 to 60.0 g after rounding (4.4). Missing: `MISSING_FIELD` |
| `grindSize` | number | optional; 0.0 to 999.9 after rounding; needs `caps.grindSize` |
| `grindUnit` | string | optional; trimmed (spaces); up to 6 characters of `A-Z a-z 0-9` space `.` `/` `%` `-` `_`; empty means no unit; needs `caps.grindSize`. Checked in this order after trimming: type and any other character (including non-ASCII) is `INVALID_PARAM`, then more than 6 characters is `OUT_OF_RANGE`. A non-empty unit needs a `grindSize` in the same request (`INVALID_PARAM`, field `grindUnit`) |
| `rpm` | int | optional; a whole number 0 to 9999 (`JGBW_RPM_MAX`); the integer rule of 4.2 applies; needs `caps.rpm`. Independent of the size and the unit |
| `select` | bool | optional, default false; brings the PROFILE page to the front after a **stored change**, see below |

Order of checks for `set`: `op`, unknown keys, then the fields in the order `dose`, `grindSize`, `grindUnit`, `rpm`, `select`
(a field whose capability flag is false is `INVALID_PARAM` at its place; `set` itself with `caps.profile` false is
`UNKNOWN_OP`), then the state rules (7.1), `RATE_LIMITED`, and last the flash write (`STORE_FAILED`). A refused `set`
changes nothing.

The grinder compares first: a `set` that equals the stored profile (after rounding) writes no flash, shows nothing and
answers `changed:false`. Success `data` is the resulting entry plus `changed` (a value differs from before), `stored` (flash was
written; in v1 always equal to `changed`) and `selected` (see below).

```json
{"request":{"grindProfile":{"op":"set","dose":18.0,"grindSize":14.5,"grindUnit":"um","rpm":600,"select":true}}}
```

```json
{"response":{"grindProfile":{"result":"success","data":{"dose":18.0,"grindSize":14.5,"grindUnit":"um","rpm":600,"changed":true,"stored":true,"selected":true}}}}
```

Replace and clear: with the profile above stored, this request clears size, unit and rpm and answers an entry that has none
of them:

```json
{"request":{"grindProfile":{"op":"set","dose":20.0}}}
```

```json
{"response":{"grindProfile":{"result":"success","data":{"dose":20.0,"changed":true,"stored":true,"selected":false}}}}
```

**`select`.** Without it the PROFILE page appears on the READY screen when the profile exists, but the grinder's selection
does not move. With `select:true` the grinder moves to the PROFILE page after a stored change, from the READY screen **and
from a menu page** (leaving the menu does not lose or half-apply a menu setting). It never does so while a grind runs or
the result is shown, on the edit screen, in calibration or in a dialog (7.1), and an unchanged `set` shows nothing
(`selected:false`).
`selected` is true if and only if the request carried `select:true` **and** changed the stored profile, so that the
PROFILE page is the selected page afterwards. If the grinder already shows the PROFILE page, a stored change with
`select:true` still answers `selected:true` (the page is selected afterwards, nothing visibly moves); an unchanged `set`
and a `set` without `select:true` always answer `selected:false`, wherever the grinder is.

**Grind size and rpm are display only.** The grinder shows them as text on the PROFILE page and the edit screen. They have
no effect on grinding and cannot be edited on the grinder.

### 5.5 `grindRun`

**`start`**: `{"op":"start","grams":18.0}`. `grams` is required, a number from 5.0 to 60.0 after rounding (4.4; `MISSING_FIELD`,
`INVALID_PARAM`, `OUT_OF_RANGE`, field `grams`); it needs `caps.grindByWeight` (otherwise `start` is `UNKNOWN_OP`). The
grinder grinds that weight in **weight mode**, whatever the grind-mode setting of the grinder is.

**A start never reads or writes the Profile Dose.** It carries its own grams, it changes no stored value, it does not move the
grinder's page or selection, and it does not need a Profile Dose to exist. (A client that wants the grinder to show a dose
sends `grindProfile` `set` separately; the two requests are independent and neither depends on the other.) The physical START
on the grinder still grinds its own stored dose. A `start` with any other key (`profile`, `dose`, `select`, `expectDose`) is
`INVALID_PARAM`.

Success means "accepted, the lead-in has begun": `data` is `{"leadInMs":3000}` (always 3000, the lead-in cannot be
skipped). While the lead-in runs, `devState` is `STARTING` (with `leadInMs` and `target` in `periodInfo`) and a person at
the grinder can cancel it. A touch, the STOP button or a `stop` request cancels the lead-in. If the grinder state changes
during the lead-in (for example an update starts, a load cell fault appears, or another screen takes over), the start is
dropped silently at once. At the end of the lead-in the decision is made again. If it fails because of a start block (motor,
update lock, load cell), the grinder opens its confirmation dialog for it: `devState` is `SETTING` and `blocked` is
`NOT_READY` until the user acknowledges it on the grinder. If it fails for any other reason nothing is shown. Otherwise
the grind begins (`GRINDING`).

A lead-in that ends without a grind (cancelled, dropped, refused at the end) sends no `grindResult` and has no result
code. **Did the start happen?** After a successful `start` response, the first `periodInfo` whose `devState` is not
`STARTING` decides: `GRINDING` means the grind started; anything else means it did not, and `devState` and `blocked` give
the reason. If no such `periodInfo` arrives within `leadInMs` plus 2 s, treat the start as not happened and re-read the
state.

The order of the start refusals is in 7.2. Failures use the specific codes of 6.4.

```json
{"request":{"grindRun":{"op":"start","grams":20.0}}}
```

```json
{"response":{"grindRun":{"result":"success","data":{"leadInMs":3000}}}}
```

**`stop`**: `{"op":"stop"}`. It is executed as soon as the message passes the reader and the envelope (4.1 step 4):
other members of the object are ignored, it works before the handshake, while a request is pending and during an update.
It stops a running grind, a motor test and an autotune run, or cancels a lead-in, and answers at once with
`{"accepted":true}` (also when nothing was running). A stopped grind ends with a `grindResult` of code `STOPPED` and the
last live weight. `stop` is never queued behind another request.

If the link is lost while grinding, the grind continues and finishes safely by itself. The result can be read with
`grindResult` `get` (compare `periodInfo.resultSeq` with the last `seq` you saw).

### 5.6 `grindResult`

Broadcast once per finished grind, whoever started it (BLE, touch, web panel), to the client that is connected and
handshaken at that moment. `get` returns the last result (RAM only; `seq` restarts at boot). `get` before any result
since boot is `NOT_FOUND`.

| Field | Type | Meaning |
|---|---|---|
| `seq` | int | result counter, 1-based since boot (the value `periodInfo.resultSeq` shows) |
| `code` | string | result code, see 6.3 |
| `target` | number | target weight in g |
| `finalWeight` | number | final weight in g |
| `weightSettled` | bool | true for `OK`, `OVERSHOOT`, `MAX_PULSES` (the final settled weight); for errors, `TIMEOUT` and `STOPPED` it is the last live reading |

```json
{"broadcast":{"grindResult":{"seq":5,"code":"OK","target":18.0,"finalWeight":18.1,"weightSettled":true}}}
```

In a rare race a `STOPPED` result may be followed by the real outcome of the same grind with a higher `seq`; the latest `seq` wins.

A client that reconnects, or missed the broadcast, compares `periodInfo.resultSeq` with the last `seq` it saw and
fetches the result with `get` when it is newer. There is no "save the grind weight as the dose" in this protocol.

## 6. Vocabularies

Clients must tolerate unknown non-empty strings in `devState`, `phase`, `blocked` and `code` of results.

### 6.1 `devState`

| Value | Meaning |
|---|---|
| `IDLE` | READY screen, no grind running, a start would be accepted |
| `STARTING` | remote-start lead-in running |
| `GRINDING` | any grind phase, including the PURGE_CONFIRM wait (see `phase`) |
| `DONE` | grind complete or timed out, result not yet acknowledged on the grinder (the cup is probably still on the scale) |
| `SETTING` | menu, edit, calibration, confirmation dialogs and other screens |
| `UPDATING` | a firmware update is running or being offered |
| `WARNING` | READY screen, but a start would be refused for a device reason (`blocked` says which) |
| `UNKNOWN` | fallback |

`IDLE`, `GRINDING`, `SETTING`, `UPDATING`, `WARNING` and `UNKNOWN` are Motto80 names; `STARTING` and `DONE` are
extensions. A client that wants to push a profile treats `IDLE`, `WARNING` and `SETTING` as "may be accepted" and waits in
every other state; `SETTING` also covers the edit and calibration screens, where `set` is refused, so a refusal there is
retried at the next `devState` change.

### 6.2 `phase`

Present while `devState` is `GRINDING`. These are the grind controller phases except IDLE, COMPLETED and TIMEOUT (which
are `DONE`).

| Value | Meaning |
|---|---|
| `INITIALIZING` | preparing the grind |
| `SETUP` | file and logger setup |
| `TARING` | taring the scale |
| `TARE_CONFIRM` | confirming the tare |
| `PREDICTIVE` | main grinding with flow prediction |
| `PULSE_DECISION` | deciding whether a correction pulse is needed |
| `PULSE_EXECUTE` | running a correction pulse |
| `PULSE_SETTLING` | waiting for the weight to settle after a pulse |
| `FINAL_SETTLING` | waiting for the final weight to settle |
| `TIME_GRINDING` | time-based grinding |
| `TIME_ADDITIONAL_PULSE` | additional pulse in time mode |
| `PRIME` | priming grind (purge/prime before a weight grind) |
| `PRIME_SETTLING` | settling after the priming grind |
| `PURGE_CONFIRM` | waiting for a tap on the grinder to confirm the purge (use Prime mode with remote starts) |

### 6.3 Result `code`

| Value | Meaning |
|---|---|
| `OK` | target reached |
| `OVERSHOOT` | finished above the target |
| `MAX_PULSES` | finished after the maximum number of correction pulses |
| `TIMEOUT` | the 60 s grind timeout |
| `ERR_STALLED` | stall abort |
| `ERR_NO_FLOW` | no flow while priming or while grinding |
| `ERR_SENSOR` | stale or invalid scale |
| `ERR_TARE` | tare failed |
| `ERR_MOTOR` | motor fault |
| `ERR_NEG_WEIGHT` | negative weight abort |
| `STOPPED` | stopped by touch, web or BLE |
| `UPDATE` | aborted because an update started |

### 6.4 Error codes

First error only. `Kind` is `common` (the Motto80 common set), `jgbw` (specific to jaapp-gbw) or `start` (also a possible
`blocked` value, see 6.5).

| Code | Kind | Used when |
|---|---|---|
| `INVALID_PARAM` | common | wrong type, unknown key or top-level member, a field whose capability flag is false, more than one object, a non-integer `rpm`, a unit with a bad character or without a size |
| `MISSING_FIELD` | common | `op`, `dose` or `grams` or `request` missing |
| `OUT_OF_RANGE` | common | a number outside its range, a unit that is too long |
| `INVALID_STATE` | common | handshake required (the only use) |
| `NOT_FOUND` | common | no Profile Dose stored (`get`), no result since boot |
| `MALFORMED_JSON` | jgbw | the reader rules of 4.2 are violated |
| `UNKNOWN_OBJECT` | jgbw | the object name is not a request object |
| `UNKNOWN_OP` | jgbw | `op` is not an operation of the object, or its capability flag is false |
| `PAYLOAD_TOO_LARGE` | jgbw | a request above 512 bytes |
| `BUSY` | jgbw | the previous request of this client is still being processed |
| `UI_BUSY` | jgbw | the UI task did not answer within 1000 ms; the request was not applied. Also a `set` with `select:true` that must wait (nothing stored): a menu slider is being held, or the READY screen was touched within 400 ms and has no PROFILE page yet; retry shortly |
| `STORE_FAILED` | jgbw | the flash write failed; the RAM value is rolled back |
| `RATE_LIMITED` | jgbw | a second stored change within 1000 ms |
| `EDIT_IN_PROGRESS` | jgbw | `set` while the Profile Dose is edited on the grinder |
| `NOT_READY` | start | the screen or grinder state does not allow the request (7.1): not on the READY screen, a grind or motor run is active, another screen or dialog is shown; also a latched motor fault (see 7.2) |
| `UPDATING` | start | a firmware update is running or the grinder is locked out for one |
| `MOTOR_DISABLED` | start | the board is not established, so the motor is disabled |
| `LOAD_CELL_NOT_CONNECTED` | start | the load cell is not connected |
| `LOAD_CELL_NO_DATA` | start | the load cell sends no data |
| `LOAD_CELL_RATE_INVALID` | start | the load cell sample rate is invalid |
| `COMMAND_IN_FLIGHT` | start | a remote-start lead-in is running |

A client retries after `RATE_LIMITED` (no earlier than 1.1 s), `BUSY` and `UI_BUSY` (shortly) and, for a profile `set`,
after `NOT_READY`, `EDIT_IN_PROGRESS`, `COMMAND_IN_FLIGHT` and `UPDATING` once `devState` has changed. The grinder queues
nothing.

### 6.5 `blocked`

`periodInfo.blocked` is the code a `start` request would return for valid grams right now, judged on the grinder state
only (not on `OUT_OF_RANGE`, which depends on the request). The values are the codes of kind `start`; `null` means a
start would pass the state checks.

| `devState` | `blocked` |
|---|---|
| `IDLE` | `null` |
| `STARTING` | `COMMAND_IN_FLIGHT` |
| `GRINDING`, `DONE`, `SETTING`, `UNKNOWN` | `NOT_READY` |
| `UPDATING` | `UPDATING` |
| `WARNING` | `MOTOR_DISABLED`, `UPDATING`, `LOAD_CELL_NOT_CONNECTED`, `LOAD_CELL_NO_DATA`, `LOAD_CELL_RATE_INVALID` or, for a latched motor fault, `NOT_READY` |

## 7. State and write rules

### 7.1 What each state allows

The decision is made on the UI task from the real state. The rows are evaluated from the top: the first row that
applies decides. `accept` means the request continues to its own validation and is applied. Every other entry is the
error code returned. `get` covers `grindProfile` `get` and `grindResult` `get`; `set` covers `grindProfile` `set` with or
without `select:true` (same row, same answer). `stop` and `appHello` are not subject to this table.

| State | `get` | `set` | `start` |
|---|---|---|---|
| `LEAD_IN` | accept | `COMMAND_IN_FLIGHT` | `COMMAND_IN_FLIGHT` |
| `UPDATING` | `UPDATING` | `UPDATING` | `UPDATING` |
| `READY` | accept | accept | decide |
| `MENU` | accept | accept | `NOT_READY` |
| `EDIT` | accept | `EDIT_IN_PROGRESS` | `NOT_READY` |
| `GRINDING` | accept | `NOT_READY` | `NOT_READY` |
| `DONE` | accept | `NOT_READY` | `NOT_READY` |
| `OTHER` | accept | `NOT_READY` | `NOT_READY` |

`LEAD_IN` is a running remote start, `UPDATING` any firmware update or its prompt, `READY` the READY screen without a
dialog, `DONE` the grind-complete and timeout screens, `OTHER` calibration, dialogs and every other screen. A grind,
autotune or motor run in progress counts as `GRINDING` or `OTHER`. `select:true` is accepted exactly where `set` is: on the
READY screen and on a menu page (a push may pull the user out of a menu page to the PROFILE page), never during a grind,
on the grind-complete screen, on the edit screen (`EDIT_IN_PROGRESS`), in calibration or a dialog (`NOT_READY`), during a
lead-in or an update. Because `UPDATING` is decided on the UI task, a request that fails validation on the BLE task first
(section 4.1, step 5) gets that error instead. `set` is refused rather than stored for later; the client retries.

### 7.2 Order of the start refusals

On the UI task, after the BLE task has checked `grams` (`MISSING_FIELD`, `INVALID_PARAM`, `OUT_OF_RANGE`), the first
applicable refusal is returned. The state checks (1 to 3) are the ones of the web panel's start decision, where `NOT_READY`
also covers a running grind, autotune or motor output; 4 to 8 are the grinder's own start block, in its order:

1. `COMMAND_IN_FLIGHT`
2. `UPDATING` (an update is held)
3. `NOT_READY` (not on the READY screen, or busy)
4. `MOTOR_DISABLED`
5. `UPDATING` (the grinder is locked out for an update)
6. `LOAD_CELL_NOT_CONNECTED`
7. `LOAD_CELL_NO_DATA`
8. `LOAD_CELL_RATE_INVALID`

A latched motor fault (the grinder's deadman tripped; it lasts until restart) is the grinder's first start block, before
item 4. The protocol has no code for it: while the screen is READY a start is refused with `NOT_READY` and the message
"motor fault, restart the grinder".

### 7.3 Stored changes

A `set` that changes a stored value is refused with `RATE_LIMITED` when the previous stored change is less than
1000 ms (`JGBW_WRITE_MIN_INTERVAL_MS`) old. A request that changes nothing is never rate limited and never writes flash. A
profile entered by touch above 60 g can be started by touch only; a BLE start is limited to 5.0 to 60.0 g by its own
`grams`.

### 7.4 Disconnect and teardown

Every disconnect, whoever caused it, clears all per-connection state: the handshake, the TX subscription, the
reassembler (including the oversize discard state of 3.3 rule 5), the bad-fragment window, and any response or broadcast
not yet sent. A request that was already handed to the UI task:

- is claimed atomically by exactly one side. If the UI task claims it before the 1000 ms deadline, it is applied exactly
  as decided, even if the client has disconnected meanwhile (the response is then dropped). If the deadline passes first,
  the BLE task answers `UI_BUSY` and marks the request expired, and the UI task must **not** apply it afterwards;
- a lead-in already running continues or is cancelled by the normal rules (7.1, 5.5); a disconnect does not cancel it.

### 7.5 Client timeouts and retries

- Keep at most one request pending; the device answers a second one with `BUSY`.
- Wait up to 5 s for a response. `grindProfile` `get` and `set` and `grindResult` `get` are safe to repeat.
  `start` is not: after a timeout, look at `periodInfo` (`STARTING` or `GRINDING` means it was taken) before sending it
  again.
- After `RATE_LIMITED`, retry no earlier than 1.1 s later. After `UI_BUSY` or `BUSY`, retry shortly.
- Ignore a response whose object name does not match the pending request.
- A client that wants to push a profile sends `grindRun` `start` with priority: no `set` is sent from the `start` request
  until the result, and a `set` in flight delays a start by at most one response.

## 8. Cadence and MTU guidance

The cadence of `periodInfo` is device-defined and a client must not depend on it. The device sends `periodInfo`:

- immediately when `devState`, `phase`, `blocked`, `resultSeq` or `profileRev` changes. While `GRINDING` these immediate
  sends are still subject to a minimum interval of 250 ms (`JGBW_PERIOD_GRINDING_FAST_MS`) when the ATT MTU is at least 100,
  otherwise 1000 ms (`JGBW_PERIOD_GRINDING_SLOW_MS`), except for a change of `devState`, which is sent at once;
- while `GRINDING` also at that cadence, because the live weight changes (weight changes alone do **not** trigger a
  send in any other state);
- as a heartbeat every 2000 ms (`JGBW_PERIOD_HEARTBEAT_MS`) when nothing was sent (so "`periodInfo` within 5 s" always
  holds on a live link, and the live weight outside a grind is at most 2 s old).

Throughput at the default MTU of 23 (20-byte packets, 12 payload bytes): `baseInfo` (about 280 bytes) is 24
notifications, `periodInfo` (about 100 bytes) is 9, a `grindProfile` `set` response (about 160 bytes) is 14. At an
MTU of 185 or more each is one to two packets. The device uses the negotiated MTU if it learns it and assumes 23
otherwise. It sends at most 2 fragments per 20 ms and never blocks; if a notification fails it drops the rest of that
message and sends a fresh one later. The device never interleaves two messages, but it may replace a pending
`periodInfo` by a newer one.

## 9. Versioning

`proto` in `baseInfo` is the protocol version. Additive changes (new optional fields, new `devState` or `phase` values,
new error codes, new operations, new objects, new capability flags) keep `proto` at 1, so clients ignore what they do not
know; a capability that a client must detect before it uses it gets a flag in `caps`, which is why `caps` exists. A breaking
change gets a new service UUID and a new `proto`. A future authentication layer would be an extra business object (for
example an `auth` handshake) and would not change the frame or the existing objects.

## 10. Differences from Motto80

Re-read against the original Motto80 README and `mt80_gatt_client.py` (BooKooCode/OpenSource, `bookoo_motto80`); the
transport is unchanged.

| Topic | Motto80 | jaapp-gbw v1 |
|---|---|---|
| Service UUIDs | `4d543830-000N-4b80-8f00-424f4f4b4f4f` | `6a676277-000N-4aff-b7f7-6a6161707021` |
| Device name | `BOOKOO MT80 xxxxxxxx` | `jaapp-gbw` |
| Request size | `totalLength` 1 to 4096 | requests above 512 bytes get `PAYLOAD_TOO_LARGE` (4096 stays the frame limit); replies and broadcasts at most 1024 bytes |
| Handshake timeout | not specified | no `appHello` within 10 s: disconnect; other requests before it get `INVALID_STATE` except `stop` |
| Bad fragments | not specified | ten within 10 s disconnect the client |
| `periodInfo` | 5 Hz | on change, at most 4 Hz while grinding (1 Hz at a small MTU), heartbeat every 2 s |
| `baseInfo` | `releaseVer` (a version encoded as an integer), `snCode`, `wifiName` | `device`, `proto`, `fwVersion`, `releaseVer` (the firmware **build number**), `snCode`, `maxRequestBytes` and the capability block `caps`; no `wifiName` |
| `devState` | adds `HIGHSPEEDCLEAN`, `BOOTGUIDE`, `ADJUSTMENTPURGE` | adds `STARTING` and `DONE`; the three Motto80 extras are not used |
| Business objects | `geneSetting`, `grindSection`, `grindPreset` | `grindProfile`, `grindRun`, `grindResult` |
| Ops and selectors | `get set add delete restore update reorder`, selectors | `get set` / `start stop` / `get`; no selectors, no indices |
| Strictness | not specified | the reader of 4.2 (no escapes, duplicate keys refused, depth 4, no exponent, no arrays in requests, unknown keys refused in `grindProfile` and `grindRun`) |
| Unaddressable failures | not specified | answered under the pseudo-object `error` |
| Start and stop | not available ("under safety evaluation") | `grindRun`, `start` carries its own grams |
| Grind size | `bladeGap`: the stored burr-gap setting in integer um, range 0 to 999 | `grindSize` (one decimal, optional `grindUnit`), display only. A new name, because `bladeGap` is already defined as a burr-gap value in um and a driver would apply that meaning to a free label with another unit |
| Rpm | `grindRpm`: a real motor setting, clamped to 500 to 1500 | `rpm`: a free display label, whole number 0 to 9999, never applied to a motor; a new name for the same reason as `grindSize` |
| Profile | `grindPreset` list with indices | one Profile Dose, `set` replaces it whole, absent means none |
| Result | not available | `grindResult` with the final weight (the Motto80 has no scale) |
| Change tracking | none | `periodInfo.profileRev` |

Same as Motto80: fragment frame v1 (header, little-endian, no CRC, 2 s reassembly gap, offset 0 restarts, packet at most
`min(ATT MTU - 3, 512)`), the three envelopes, no request ids, success and failure shapes, first error only and whole
request rejected, `field` only when it applies, the common error codes, no pairing, no encryption, no authentication,
"every disconnect clears subscription and handshake", discovery by name or MAC without the service UUID in the
advertisement, `periodInfo` within 5 s as "channel ready", clients tolerate unknown `devState` strings.

## 11. Client checklist and conformance vectors

A client that follows this list works with any jaapp-gbw v1 grinder:

1. Find the device by name `jaapp-gbw` (and check the MAC); discover the service `6a676277-0001-4aff-b7f7-6a6161707021`.
2. Check RX is writable and TX has Notify; subscribe to TX; then send `appHello`.
3. Reassemble TX fragments with one reassembler (section 3.3); parse each message as JSON.
4. Wait for `baseInfo` (read it by the rules of 5.2: `device`, `proto`, the `caps` flags and limits) and `periodInfo` (within 5 s).
5. Send one request at a time and match the response by object name; handle `result` `fail` by `error.code`; follow 7.5.
6. Never rely on the `periodInfo` rate; ignore unknown fields and unknown `devState` / `phase` strings.
7. Re-read the profile when `profileRev` changes, treat the first `periodInfo` of every connection as changed (a rebooted
   grinder resets `profileRev` to 0), and never write the profile back because of a `profileRev` change.
8. To transfer a profile: send `grindProfile` `set` with the whole profile (dose, and size, unit and rpm only for the
   flags that are true and only inside the limits), with `select:true` when the grinder should show it; check `changed`;
   wait and retry as 6.4 says. To grind: send `grindRun` `start` with the grams, expect `leadInMs` 3000 and decide as
   described in 5.5 whether the grind started; send `stop` at any time. The two never depend on each other.
9. Read the result from the `grindResult` broadcast, or with `get` (compare `resultSeq`).

Conformance data (every implementation, C++ and Python, must run all `reader_cases` and all other vector lists):
`tools/tests/jgbw_vectors.json` has the golden frame bytes (including the 43-byte handshake of 3.5), single-packet and
multi-packet receiver cases, the bad-fragment window cases, the reader cases, the dose, grams, grind size, rpm, select and
unit cases (valid and invalid, with the expected error code and field), the hostile `baseInfo` cases with what a client must
conclude, and one request/response pair for every object, operation and error code, plus `periodInfo` and `grindResult`
broadcast examples.
