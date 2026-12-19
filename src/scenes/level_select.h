#ifndef LEVEL_SELECT_H
#define LEVEL_SELECT_H

void init_level_select_scene(void);
void update_level_select_scene(void);
void draw_level_select_scene(void);
void cleanup_level_select_scene(void);

// Set by level select/menu, read by the game scene
extern int selectedLevelID;

// Game scene opens with the iris effect
extern bool startWithIrisOpen;

// Menu opens with the iris effect (coming back from a level)
extern bool menuStartWithIrisOpen;

#endif // LEVEL_SELECT_H
