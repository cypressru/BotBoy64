#ifndef EFFECTS_H
#define EFFECTS_H

#include <libdragon.h>
#include <stdbool.h>
#include <stdint.h>

// Screen shake, hit flash, fade, iris wipe

void effects_init(void);

void effects_update(float deltaTime);

// Doesn't stack: keeps the larger intensity
void effects_screen_shake(float intensity);

// Add to camera or viewport position
void effects_get_shake_offset(float* outX, float* outY);

// Red, on damage
void effects_hit_flash(float duration);

// White, on bolt pickup
void effects_bolt_flash(void);

// Alpha is 0 when nothing is flashing
color_t effects_get_flash_color(void);

bool effects_flash_active(void);

void effects_hitstop(float duration);

// Gameplay should freeze while this is true
bool effects_hitstop_active(void);

// 0 = clear, 1 = black
void effects_set_fade(float alpha);

float effects_get_fade(void);

// Call in the 2D pass
void effects_draw_fade(void);

// Iris wipe (one per player in splitscreen)

typedef struct {
    float radius;       // screen px, starts fully open
    float centerX;
    float centerY;
    float targetX;      // player's screen position
    float targetY;
    bool active;
    float pauseTimer;   // the short hold just before it closes
    bool paused;
} IrisState;

#define IRIS_PAUSE_RADIUS 25.0f
#define IRIS_PAUSE_DURATION 0.33f
#define IRIS_SEGMENTS 16
#define IRIS_CLOSE_SPEED 5.0f
#define IRIS_OPEN_SPEED 8.0f

void effects_iris_init(IrisState* iris);

// Start closing (death/transition)
void effects_iris_start(IrisState* iris, float targetX, float targetY);

// Returns true once fully closed
bool effects_iris_update(IrisState* iris, float deltaTime, float newTargetX, float newTargetY);

// Returns true once fully open
bool effects_iris_open(IrisState* iris, float deltaTime);

void effects_iris_draw(IrisState* iris);

bool effects_iris_closed(IrisState* iris);

bool effects_iris_active(IrisState* iris);

#endif // EFFECTS_H
