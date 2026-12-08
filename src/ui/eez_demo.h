#pragma once
#include "../config/constants.h"

#if DEBUG_EEZ_SCREEN_DEMO

class UIManager;

// Screen demo (...-eez-demo env only, chg029): shows a fixed list of scenarios of every screen so the look can be
// photographed before and after a screen moves to EEZ Studio. Display-only: it never starts a grind, a motor action,
// a calibration write, an update or an NVS write (see docs/DESIGN-NOTES.md "Screen demo (chg029)").
// Call once at the end of UIManager::init, after the controllers' events were deliberately NOT registered.
void eez_demo_start(UIManager* ui);

#endif
