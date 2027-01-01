// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <algorithm>
#include <cstdint>

// The game asks how many fields passed since its last update. Pictures leave on
// an even beat, but the moment of asking moves with the load, so in a busy room
// it asked twice within one field and then skipped one: 0, 2, 0, 2 while the
// screen got a picture every 16.7 ms. People stood still and then jumped, with
// a perfect frame rate on the counter.
// While the game keeps up, give it exactly one picture's worth per update. What
// was given too much or too little is carried over, at most one picture's worth,
// so game time still follows real time and a real delay is still caught up.
struct EvenStep {
    int carry = 0;   // fields that passed but were not given yet; negative: given ahead
    void Reset() { carry = 0; }
    uint32_t Give(uint32_t passed, uint32_t picture) {
        const int n = int(picture), owed = carry + int(std::min(passed, 1000000u));
        const int give = std::max(0, std::clamp(n, owed - n, owed + n));
        carry = owed - give;
        return uint32_t(give);
    }
};
