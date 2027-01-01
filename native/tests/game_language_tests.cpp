// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
#include "../runtime/game_language.hpp"
#include <cstdio>
int main() {
    const char* codes[] = {"en","fr","de","es","it",nullptr,"","fr-FR","DE","ja"," fr","99"};
    const unsigned values[] = {1,4,3,5,6,1,1,1,1,1,1,1};
    for (unsigned i=0;i<sizeof(codes)/sizeof(codes[0]);++i) {
        if (game_language::Parse(codes[i]).xbox_value!=values[i]) return 1;
    }
    std::puts("PASS: five supported Xbox XC_LANGUAGE values and unsupported-to-English fallback");
}
