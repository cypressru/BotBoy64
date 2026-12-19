#ifndef DEMO_SCENE_H
#define DEMO_SCENE_H

#include <stdbool.h>

void init_demo_scene(void);
void deinit_demo_scene(void);
void update_demo_scene(void);
void draw_demo_scene(void);

// Set before init_game_scene to play back ROM demo data
extern bool g_demoMode;

// Called by game.c during the 2D pass (Press Start sprite etc.)
typedef void (*DemoOverlayDrawFunc)(void);
extern DemoOverlayDrawFunc g_demoOverlayDraw;

typedef void (*DemoOverlayUpdateFunc)(float dt);
extern DemoOverlayUpdateFunc g_demoOverlayUpdate;

// Called by game.c after all UI, right before rdpq_detach_show
typedef void (*DemoIrisDrawFunc)(void);
extern DemoIrisDrawFunc g_demoIrisDraw;

// Set by game.c when the demo reaches the goal
extern bool g_demoGoalReached;

// Index of a specific demo to play next (-1 = random). Cleared once used.
extern int g_requestedDemoIndex;

// Scene to return to when the demo ends (-1 = keep cycling demos)
extern int g_demoReturnScene;

// Body part tutorials: play a demo of the new moves, explain the controls,
// then drop the player back where they picked the part up.

typedef enum {
    TUTORIAL_NONE = 0,
    TUTORIAL_TORSO,
    TUTORIAL_ARMS,
    TUTORIAL_HEAD,
    TUTORIAL_LEGS,
} TutorialType;

extern TutorialType g_tutorialType;
extern float g_tutorialReturnX;
extern float g_tutorialReturnY;
extern float g_tutorialReturnZ;
extern int g_tutorialReturnLevel;

void demo_start_tutorial(TutorialType type, float returnX, float returnY, float returnZ, int returnLevel);

#endif // DEMO_SCENE_H
