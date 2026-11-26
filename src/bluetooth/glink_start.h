#pragma once
#include <stddef.h>
#include <stdint.h>
#include "glink_decide.h"
#include "glink_messages.h"

// The pure rule of a GLink start that depends on the GLink start decision (docs/GLINK-PROTOCOL.md 5.5): when a refusal at
// GO opens the start-block dialog. The lead-in, the origin of a result and the forced weight mode are in ble_lead_in.*,
// ble_result.* and ble_forced_mode.h. No Arduino/LVGL/NVS, host tested in test_native/test_glink_start.cpp.

// 5.5: when the decision at GO fails because of a start block, the grinder opens its confirmation dialog for it; every
// other refusal shows nothing. `failure` is what glink_decide_start returned for `inputs` on `screen`.
bool glink_refusal_shows_dialog(GlinkScreen screen, const GlinkStartInputs& inputs, const GlinkFailure& failure);
