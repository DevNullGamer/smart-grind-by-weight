#pragma once
#include "../controllers/grind_mode.h"

// The forced weight mode of a remote (Bluetooth) start: pure, header only, host tested in test_native/test_glink_start.cpp.

// A GLink start grinds in WEIGHT mode whatever the grinder's grind mode is. arm() when such a session starts; on_ready()
// when the screen returns to READY says whether the user's stored mode must be put back (UIManager::current_mode and
// the grinding screen). Only an armed guard restores, so touch and web grinds are untouched.
class GlinkForcedMode {
public:
    void arm() { armed_ = true; }
    bool armed() const { return armed_; }
    // true (once) when armed; *restore_to is the stored mode of the user
    bool on_ready(GrindMode stored_mode, GrindMode* restore_to) {
        if (!armed_) return false;
        armed_ = false;
        *restore_to = stored_mode;
        return true;
    }

private:
    bool armed_ = false;
};

// Neutral spelling for the jaapp-gbw layer (chg006 step 7; see ble_vocab.h): the same class.
using BleForcedMode = GlinkForcedMode;
