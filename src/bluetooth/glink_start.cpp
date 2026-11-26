#include "glink_start.h"

bool glink_refusal_shows_dialog(GlinkScreen screen, const GlinkStartInputs& inputs, const GlinkFailure& failure) {
    if (screen != GlinkScreen::READY || inputs.block == GlinkStartBlock::NONE) return false;
    const char* message = "";
    const GlinkError block_error = glink_start_block_error(inputs.block, &message);
    // The profile checks come before the block in 7.2: a refusal of one of them shows nothing
    return failure.code != GlinkError::NONE && failure.code == block_error;
}
