// 3-2-1-GO! countdown, used by game.c and multiplayer.c

#ifndef COUNTDOWN_H
#define COUNTDOWN_H

#include <libdragon.h>
#include <stdbool.h>

#define COUNTDOWN_TIME_PER_NUMBER 0.8f  // Seconds per number
#define COUNTDOWN_GO_TIME 0.6f  // Seconds "GO!" stays up

typedef enum {
    COUNTDOWN_INACTIVE,
    COUNTDOWN_3,
    COUNTDOWN_2,
    COUNTDOWN_1,
    COUNTDOWN_GO,
    COUNTDOWN_DONE
} CountdownState;

typedef struct {
    CountdownState state;
    float timer;  // Time in current state
    float scale;
    float alpha;
    bool pending;  // Waiting for the iris to finish before starting
    sprite_t* sprites[4];  // Three, Two, One, Go (lazy loaded)
    int screenCenterX;  // Per-viewport center for splitscreen
    int screenCenterY;
} Countdown;

void countdown_init(Countdown* cd);

// Frees sprites and resets state
void countdown_reset(Countdown* cd);

void countdown_start(Countdown* cd);

// Start once the iris/respawn has finished
void countdown_queue(Countdown* cd);

// True while the player should be frozen
bool countdown_is_active(Countdown* cd);

void countdown_update(Countdown* cd, float deltaTime, bool paused, bool respawning, bool irisOn);

// centerX/centerY of 0 means full screen center (160x120)
void countdown_draw(Countdown* cd, int centerX, int centerY);

void countdown_deinit(Countdown* cd);

#endif // COUNTDOWN_H
