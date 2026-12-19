// Level complete fireworks + results UI, used by game.c and multiplayer.c

#ifndef CELEBRATE_H
#define CELEBRATE_H

#include <libdragon.h>
#include <stdbool.h>
#include <stdint.h>

#define CELEBRATE_MAX_FIREWORKS 6
#define CELEBRATE_MAX_SPARKS 48
#define CELEBRATE_FIREWORK_INTERVAL 0.35f
#define CELEBRATE_FIREWORK_DURATION 2.5f
#define CELEBRATE_NUM_COLORS 7

typedef enum {
    CELEBRATE_PHASE_INACTIVE,
    CELEBRATE_PHASE_FIREWORKS,  // Gameplay paused
    CELEBRATE_PHASE_UI_SHOWING,  // Waiting for A
    CELEBRATE_PHASE_DONE  // Ready for the iris transition
} CelebratePhase;

typedef struct {
    float x, y, z;
    float velY;
    bool active;
    bool exploded;
    uint8_t colorIdx;  // 0-6
} CelebrateFirework;

typedef struct {
    float x, y, z;
    float velX, velY, velZ;
    float life;
    float maxLife;
    uint8_t colorIdx;
    bool active;
} CelebrateSpark;

typedef struct {
    CelebratePhase phase;
    float timer;
    float fireworkSpawnTimer;
    float worldX, worldY, worldZ;  // Where the fireworks go off
    int blinkTimer;
    uint32_t rng;

    CelebrateFirework fireworks[CELEBRATE_MAX_FIREWORKS];
    CelebrateSpark sparks[CELEBRATE_MAX_SPARKS];

    // For the results UI
    int boltsCollected;
    int totalBolts;
    int deaths;
    float completionTime;
    char rank;

    // Lazy loaded
    sprite_t* rankSprite;
    char rankSpriteChar;  // Rank the loaded sprite is for

    int targetLevel;
    int targetSpawn;

    bool soundsLoaded;
    int setoffChannel;  // -1 if none
} CelebrateState;

void celebrate_init(CelebrateState* cs);

// bolts/totalBolts/deaths/time feed the UI, targetLevel/targetSpawn the transition
void celebrate_start(CelebrateState* cs, float worldX, float worldY, float worldZ,
                     int boltsCollected, int totalBolts, int deaths, float completionTime,
                     int targetLevel, int targetSpawn);

char celebrate_calculate_rank(int deaths, int boltsCollected, int totalBolts, float time);

// Returns true once A is pressed in the UI phase
bool celebrate_update(CelebrateState* cs, float deltaTime, bool aPressed);

// screenCenterX/Y for splitscreen (160,120 for full screen)
void celebrate_draw(CelebrateState* cs, int screenCenterX, int screenCenterY);

bool celebrate_is_active(CelebrateState* cs);

// Done = A pressed, ready to transition
bool celebrate_is_done(CelebrateState* cs);

int celebrate_get_target_level(CelebrateState* cs);

int celebrate_get_target_spawn(CelebrateState* cs);

void celebrate_reset(CelebrateState* cs);

color_t celebrate_get_color(int idx);

// Call once at scene init/deinit
void celebrate_load_sounds(void);
void celebrate_unload_sounds(void);

#endif // CELEBRATE_H
