#ifndef LEVELS_H
#define LEVELS_H

// Level registry helpers. The registry itself is generated:
// add src/levels/levelN.h (N = 1..12) with a LevelData, then run make.

#include "levels_generated.h"

static inline const char* get_level_name(int levelId) {
    if (levelId < 0 || levelId >= LEVEL_COUNT) return "Unknown";
    return ALL_LEVELS[levelId]->name;
}

// "Level 1: Playground". Static buffer, copy it if you need to keep it.
static inline const char* get_level_name_with_number(int levelId) {
    static char buffer[64];
    if (levelId < 0 || levelId >= LEVEL_COUNT) {
        return "Unknown";
    }
    snprintf(buffer, sizeof(buffer), "Level %d: %s", levelId, ALL_LEVELS[levelId]->name);
    return buffer;
}

static inline int get_level_bolt_count(int levelId) {
    if (levelId < 0 || levelId >= LEVEL_COUNT) return 0;
    return BOLTS_PER_LEVEL[levelId];
}

static inline int get_real_level_count(void) {
    return REAL_LEVEL_COUNT;
}

#endif // LEVELS_H
