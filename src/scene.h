#ifndef N64_SCENE_H
#define N64_SCENE_H

#include <stdbool.h>

typedef enum Scene {
    SPLASH,
    LOGO_SCENE,
    TITLE,
    LEVEL_SELECT,
    GAME,
    PAUSE,
    LEVEL_COMPLETE,
    CUTSCENE_DEMO,
    MAP_TEST,
    DEBUG_MAP,
    MENU_SCENE,
    DEMO_SCENE,
    MULTIPLAYER_SCENE,
    TOTAL_SCENES
} scene_t;

// Deferred until the end of the current update
void change_scene(scene_t scene);

// Switches immediately. Only the main loop should call this.
void change_scene_(scene_t scene);

void update_current_scene(void);

void draw_current_scene(void);

scene_t get_current_scene(void);

// Read by the main loop
extern bool should_change_scene;
extern scene_t next_scene;

#endif
