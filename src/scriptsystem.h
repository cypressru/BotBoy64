#ifndef N64JAM_SCRIPTSYSTEM_H
#define N64JAM_SCRIPTSYSTEM_H

#include <stdbool.h>

// Restarts from step 0
void cutscene_start(void);

// Call once per frame. Returns false when done.
bool cutscene_update(void);

bool cutscene_is_active(void);

void cutscene_skip(void);

#endif
