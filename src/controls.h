#ifndef CONTROLS_H
#define CONTROLS_H

#include <libdragon.h>
#include <stdbool.h>

// Classified from the floor normal's Y
typedef enum {
    SLOPE_FLAT,       // normal.y >= 0.866 (<= 30 deg)
    SLOPE_STEEP,      // normal.y < 0.866, forces a slide
    SLOPE_WALL        // normal.y < 0.5, treated as a wall
} SlopeType;

typedef struct {
    float velX, velY, velZ;
    float playerAngle;
    bool isGrounded;
    int groundedFrames;   // consecutive
    bool isOnSlope;
    bool isSliding;
    SlopeType slopeType;
    float steepSlopeTimer; // you get a moment to struggle before sliding
    float slopeNormalX;   // ground normal
    float slopeNormalY;
    float slopeNormalZ;
    int currentJumps;
    bool canMove;
    bool canRotate;
    bool canJump;
    bool hasAirControl;   // arms/legs only
    bool isGliding;       // reduced gravity (arms spin in air)
    bool onOilPuddle;

    // Kept apart from velX/Z so entering/leaving a slide blends smoothly
    float slideVelX, slideVelZ;
    float slideYaw;       // radians

    // Wall kick
    bool hitWall;              // this frame
    float wallNormalX;
    float wallNormalZ;
    int wallHitTimer;          // frames since the hit, for the kick window
} PlayerState;

typedef struct {
    float moveSpeed;
    float jumpForce;
    float gravity;
    int totalJumps;
    float flySpeed;
} ControlConfig;

extern bool debugFlyMode;

// Set for charge-jump-only modes
extern bool disableNormalJump;

// Fraction of full stick travel
#define STICK_DEADZONE 0.15f

// Input/output in -1..1; rescales so the edge of the deadzone maps to 0
static inline float apply_deadzone(float value) {
    if (value > STICK_DEADZONE) {
        return (value - STICK_DEADZONE) / (1.0f - STICK_DEADZONE);
    } else if (value < -STICK_DEADZONE) {
        return (value + STICK_DEADZONE) / (1.0f - STICK_DEADZONE);
    }
    return 0.0f;
}

void controls_init(ControlConfig* config);

// Returns true if the player is moving
bool controls_update(PlayerState* state, ControlConfig* config, joypad_port_t port);

// Same as controls_update but fed from recorded replay/demo input
bool controls_update_replay(PlayerState* state, ControlConfig* config, int8_t stickX, int8_t stickY, uint16_t buttons);

#endif // CONTROLS_H
