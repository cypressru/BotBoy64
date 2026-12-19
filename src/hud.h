#ifndef HUD_H
#define HUD_H

#include <libdragon.h>
#include <stdbool.h>
#include <stdint.h>

// Sliding health bar, bolt counter, player info

// Health HUD

#define HEALTH_HUD_SPRITE_COUNT 4
#define HEALTH_HUD_SHOW_Y 8.0f
#define HEALTH_HUD_HIDE_Y -70.0f
#define HEALTH_HUD_SPEED 8.0f
#define HEALTH_FLASH_DURATION 0.8f
#define HEALTH_DISPLAY_DURATION 3.0f

typedef struct {
    sprite_t* sprites[HEALTH_HUD_SPRITE_COUNT];
    bool loaded;
    float y;
    float targetY;
    bool visible;
    float hideTimer;
    float flashTimer;
    int maxHealth;
} HealthHUD;

void hud_health_init(HealthHUD* hud, int maxHealth);

void hud_health_deinit(HealthHUD* hud);

void hud_health_update(HealthHUD* hud, float deltaTime);

void hud_health_show(HealthHUD* hud, bool withFlash);

void hud_health_hide(HealthHUD* hud);

void hud_health_draw(HealthHUD* hud, int currentHealth, float offsetX, float offsetY);

// Scaled variant for splitscreen
void hud_health_draw_scaled(HealthHUD* hud, int currentHealth, float offsetX, float offsetY, float scale);

// Bolt/screw HUD

#define SCREW_HUD_FRAME_COUNT 6
// Screw HUD X is relative to screen width, see hud.c
#define SCREW_HUD_RIGHT_MARGIN 26.0f  // From the right edge when shown
#define SCREW_HUD_HIDE_OFFSET 74.0f  // How far off-screen when hidden
#define SCREW_HUD_SPEED 8.0f
#define SCREW_ANIM_FPS 8.0f
#define SCREW_DISPLAY_DURATION 2.5f

typedef struct {
    sprite_t* sprites[SCREW_HUD_FRAME_COUNT];
    bool loaded;
    float x;
    float targetX;
    int animFrame;
    float animTimer;
    bool visible;
    float hideTimer;
} ScrewHUD;

void hud_screw_init(ScrewHUD* hud);

void hud_screw_deinit(ScrewHUD* hud);

void hud_screw_update(ScrewHUD* hud, float deltaTime);

// Called on bolt pickup
void hud_screw_show(ScrewHUD* hud, bool autoHide);

void hud_screw_hide(ScrewHUD* hud);

void hud_screw_draw(ScrewHUD* hud, int collected, int total, float offsetX, float offsetY);

// Part display

void hud_draw_part_name(int part, float x, float y);

void hud_draw_debug(int fps, int memUsed, int memFree);

#endif // HUD_H
