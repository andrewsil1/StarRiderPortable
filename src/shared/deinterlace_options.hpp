#pragma once

namespace sr {
enum class DeinterlaceMode { matched_weave, rolling_weave };

struct DeinterlaceOptions {
    DeinterlaceMode mode = DeinterlaceMode::matched_weave;
    float rolling_gain = 0.8f;
    bool adaptive_fade = false;
};
}
