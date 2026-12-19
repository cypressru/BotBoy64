#ifndef CONSTANTS_H
#define CONSTANTS_H

#include <math.h>

// Tuning constants

// Timing
#define TARGET_FPS 30
#define DELTA_TIME (1.0f / TARGET_FPS)  // seconds per frame
#define FPS_SCALE 2.0f                  // 60/30, physics values are tuned at 60 FPS
#define FPS_SCALE_SQRT 1.41421356f      // sqrt(FPS_SCALE), for velocity scaling

// Player
#define PLAYER_RADIUS 8.0f              // collision cylinder
#define PLAYER_HEIGHT 20.0f             // collision cylinder
#define PLAYER_CAMERA_OFFSET_Y -100.0f  // camera Y offset from player

// Player physics: base values are tuned at 60 FPS, then scaled for 30
#define GRAVITY_BASE 0.3f                                   // 60 FPS
#define GRAVITY (GRAVITY_BASE * FPS_SCALE)
#define JUMP_VELOCITY_BASE 8.0f                             // 60 FPS
#define JUMP_VELOCITY (JUMP_VELOCITY_BASE * FPS_SCALE_SQRT)
#define TERMINAL_VELOCITY (-20.0f * FPS_SCALE)              // max fall speed

// Collision culling
#define COLLISION_CULL_DISTANCE 200.0f  // skip decos farther than this (XZ), sized for big ones like the conveyor
#define COLLISION_MARGIN 2.0f           // AABB early-out margin for triangles
#define GROUND_SEARCH_MARGIN 20.0f      // how far above the player to look for ground
#define WALL_NORMAL_THRESHOLD 0.7f      // abs(ny) > 0.7 = floor
#define WALL_PUSH_EPSILON 0.1f          // extra push so we don't stick in walls

// Slopes. Thresholds are floor normal.y (cos of angle from vertical), lower = steeper.
#define SLOPE_STEEP_THRESHOLD 0.707f       // cos(45 deg), below this sliding is forced
#define SLOPE_WALL_THRESHOLD 0.5f          // cos(60 deg), too steep to stand on at all

// Sliding, per frame at 30 FPS. High accel + low friction so the speed-up is noticeable.
#define SLIDE_ACCEL 25.0f                  // scaled by steepness
#define SLIDE_ACCEL_SLIPPERY 35.0f
#define SLIDE_FRICTION 0.97f               // lose 3% per frame on slopes
#define SLIDE_FRICTION_SLIPPERY 0.99f      // almost none on oil
#define SLIDE_FRICTION_FLAT 0.80f          // strong, so you actually stop on flat/gentle ground
#define SLIDE_MAX_SPEED 120.0f
#define SLIDE_STOP_THRESHOLD 5.0f          // stop sliding below this on gentle slopes
#define SLIDE_SPEED 4.0f                   // legacy, still used in a few places

// Animation timing
#define IDLE_WAIT_FRAMES 210            // 7 s at 30 FPS before the fidget anim
#define HURT_ANIMATION_DURATION 0.8f    // seconds

// Level transitions (seconds)
#define TRANSITION_FADE_OUT_TIME 0.5f   // fade to black
#define TRANSITION_HOLD_TIME 0.5f       // stay black while loading
#define TRANSITION_FADE_IN_TIME 0.5f    // fade back in

// Death and respawn (seconds)
#define DEATH_ANIMATION_TIME 1.5f       // death anim before the fade
#define DEATH_FADE_OUT_TIME 1.0f        // fade to black
#define RESPAWN_HOLD_TIME 1.5f          // stay black before respawning
#define RESPAWN_FADE_IN_TIME 1.0f       // fade back in after respawn

// Queried at runtime so we're not tied to one resolution
#define SCREEN_WIDTH  display_get_width()
#define SCREEN_HEIGHT display_get_height()
#define SCREEN_CENTER_X (SCREEN_WIDTH / 2)
#define SCREEN_CENTER_Y (SCREEN_HEIGHT / 2)

// Rendering
#define VISIBILITY_RANGE 1125.0f         // map chunk load/unload range
#define DECO_VISIBILITY_RANGE 900.0f
#define COG_VISIBILITY_RANGE 1575.0f    // further, cogs are always spinning
#define DEBUG_VISIBILITY_RANGE 2250.0f  // debug mode

// Enemies
#define ENEMY_RADIUS 8.0f               // collision cylinder
#define ENEMY_HEIGHT 15.0f              // collision cylinder
#define RAT_AGGRO_RANGE 100.0f          // rat aggros inside this
#define RAT_DEAGGRO_RANGE 200.0f        // and gives up outside this
#define RAT_ATTACK_RANGE 35.0f
#define RAT_WALK_SPEED 75.0f            // chasing, units/sec
#define RAT_PATROL_SPEED 60.0f          // patrolling, units/sec
#define RAT_ATTACK_COOLDOWN 1.0f        // seconds
#define RAT_ATTACK_DAMAGE_THRESHOLD 0.5f // anim progress where damage lands (0.5 = halfway)
#define RAT_POUNCE_RANGE 75.0f          // half of aggro range
#define RAT_POUNCE_MIN_RANGE 50.0f      // no pounce when closer than this
#define RAT_POUNCE_DURATION 0.833f      // seconds, matches the anim
#define RAT_POUNCE_DISTANCE 70.0f       // distance covered by a pounce
#define RAT_POUNCE_COOLDOWN 2.0f        // seconds
// Rat animation indices, in rat.glb order
#define RAT_WALK_ANIM 0                 // rat_running (0.375s)
#define RAT_ATTACK_ANIM 1               // rat_attack (0.833s)
#define RAT_POUNCE_ANIM 2               // rat_pounce (0.833s)
#define RAT_IDLE_ANIM 3                 // rat_idle (4.958s)
#define RAT_MAX_STEP_DOWN 20.0f         // won't walk off drops bigger than this

#define BOLT_COLLISION_SCALE 2.0f       // 2x radius so bolts are easier to grab

// Elevator
#define ELEVATOR_RISE_HEIGHT 100.0f     // units
#define ELEVATOR_SPEED 30.0f            // units/sec
#define ELEVATOR_STOP_THRESHOLD 0.5f    // snap to target within this

// Ground/ceiling
#define FALLBACK_GROUND_Y -100.0f       // used if no collision is found
#define INVALID_GROUND_Y -105.0f       // sentinel: no ground found
#define INVALID_CEILING_Y 99999.0f     // sentinel: no ceiling found
#define CEILING_SEARCH_MARGIN 200.0f   // how far above the player to look for a ceiling

// Sin lookup table, trades a bit of RAM for CPU
#define SIN_TABLE_SIZE 256  // 256 entries = 1.4 deg resolution

// One full period, 0 to 2*PI
static const float SIN_TABLE[SIN_TABLE_SIZE] = {
    0.000000f, 0.024541f, 0.049068f, 0.073565f, 0.098017f, 0.122411f, 0.146730f, 0.170962f,
    0.195090f, 0.219101f, 0.242980f, 0.266713f, 0.290285f, 0.313682f, 0.336890f, 0.359895f,
    0.382683f, 0.405241f, 0.427555f, 0.449611f, 0.471397f, 0.492898f, 0.514103f, 0.534998f,
    0.555570f, 0.575808f, 0.595699f, 0.615232f, 0.634393f, 0.653173f, 0.671559f, 0.689541f,
    0.707107f, 0.724247f, 0.740951f, 0.757209f, 0.773010f, 0.788346f, 0.803208f, 0.817585f,
    0.831470f, 0.844854f, 0.857729f, 0.870087f, 0.881921f, 0.893224f, 0.903989f, 0.914210f,
    0.923880f, 0.932993f, 0.941544f, 0.949528f, 0.956940f, 0.963776f, 0.970031f, 0.975702f,
    0.980785f, 0.985278f, 0.989177f, 0.992480f, 0.995185f, 0.997290f, 0.998795f, 0.999699f,
    1.000000f, 0.999699f, 0.998795f, 0.997290f, 0.995185f, 0.992480f, 0.989177f, 0.985278f,
    0.980785f, 0.975702f, 0.970031f, 0.963776f, 0.956940f, 0.949528f, 0.941544f, 0.932993f,
    0.923880f, 0.914210f, 0.903989f, 0.893224f, 0.881921f, 0.870087f, 0.857729f, 0.844854f,
    0.831470f, 0.817585f, 0.803208f, 0.788346f, 0.773010f, 0.757209f, 0.740951f, 0.724247f,
    0.707107f, 0.689541f, 0.671559f, 0.653173f, 0.634393f, 0.615232f, 0.595699f, 0.575808f,
    0.555570f, 0.534998f, 0.514103f, 0.492898f, 0.471397f, 0.449611f, 0.427555f, 0.405241f,
    0.382683f, 0.359895f, 0.336890f, 0.313682f, 0.290285f, 0.266713f, 0.242980f, 0.219101f,
    0.195090f, 0.170962f, 0.146730f, 0.122411f, 0.098017f, 0.073565f, 0.049068f, 0.024541f,
    0.000000f,-0.024541f,-0.049068f,-0.073565f,-0.098017f,-0.122411f,-0.146730f,-0.170962f,
   -0.195090f,-0.219101f,-0.242980f,-0.266713f,-0.290285f,-0.313682f,-0.336890f,-0.359895f,
   -0.382683f,-0.405241f,-0.427555f,-0.449611f,-0.471397f,-0.492898f,-0.514103f,-0.534998f,
   -0.555570f,-0.575808f,-0.595699f,-0.615232f,-0.634393f,-0.653173f,-0.671559f,-0.689541f,
   -0.707107f,-0.724247f,-0.740951f,-0.757209f,-0.773010f,-0.788346f,-0.803208f,-0.817585f,
   -0.831470f,-0.844854f,-0.857729f,-0.870087f,-0.881921f,-0.893224f,-0.903989f,-0.914210f,
   -0.923880f,-0.932993f,-0.941544f,-0.949528f,-0.956940f,-0.963776f,-0.970031f,-0.975702f,
   -0.980785f,-0.985278f,-0.989177f,-0.992480f,-0.995185f,-0.997290f,-0.998795f,-0.999699f,
   -1.000000f,-0.999699f,-0.998795f,-0.997290f,-0.995185f,-0.992480f,-0.989177f,-0.985278f,
   -0.980785f,-0.975702f,-0.970031f,-0.963776f,-0.956940f,-0.949528f,-0.941544f,-0.932993f,
   -0.923880f,-0.914210f,-0.903989f,-0.893224f,-0.881921f,-0.870087f,-0.857729f,-0.844854f,
   -0.831470f,-0.817585f,-0.803208f,-0.788346f,-0.773010f,-0.757209f,-0.740951f,-0.724247f,
   -0.707107f,-0.689541f,-0.671559f,-0.653173f,-0.634393f,-0.615232f,-0.595699f,-0.575808f,
   -0.555570f,-0.534998f,-0.514103f,-0.492898f,-0.471397f,-0.449611f,-0.427555f,-0.405241f,
   -0.382683f,-0.359895f,-0.336890f,-0.313682f,-0.290285f,-0.266713f,-0.242980f,-0.219101f,
   -0.195090f,-0.170962f,-0.146730f,-0.122411f,-0.098017f,-0.073565f,-0.049068f,-0.024541f,
};

// angle in radians
static inline float fast_sin(float angle) {
    const float TWO_PI = 6.28318530718f;
    while (angle < 0.0f) angle += TWO_PI;
    while (angle >= TWO_PI) angle -= TWO_PI;
    int idx = (int)(angle * (SIN_TABLE_SIZE / TWO_PI)) & (SIN_TABLE_SIZE - 1);
    return SIN_TABLE[idx];
}

// cos(x) = sin(x + PI/2)
static inline float fast_cos(float angle) {
    return fast_sin(angle + 1.57079632679f);
}

#endif // CONSTANTS_H
