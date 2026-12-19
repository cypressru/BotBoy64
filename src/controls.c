#include "controls.h"
#include <math.h>
#include "scenes/game.h"
#include "constants.h"

// Flush denormals to zero and mask FPU exceptions; the VR4300 traps on denormals otherwise.
static void fpu_flush_denormals(void) {
    uint32_t fcr31;
    __asm__ volatile("cfc1 %0, $31" : "=r"(fcr31));
    fcr31 |= (1 << 24);     // FS: flush denormals
    fcr31 &= ~(0x1F << 7);  // exception enables
    fcr31 &= ~(0x3F << 2);  // cause bits
    fcr31 &= ~(1 << 17);    // unimplemented-op cause
    fcr31 &= ~(0x1F << 12); // sticky flags
    __asm__ volatile("ctc1 %0, $31" : : "r"(fcr31));
}

bool debugFlyMode = false;

// Charge-jump-only modes (torso) turn the plain A jump off
bool disableNormalJump = false;

// Ground movement tuning, per frame at 30fps
#define GROUND_WALK_ACCEL 0.8f
#define GROUND_WALK_SPEED_CAP 6.0f
#define GROUND_FRICTION_NORMAL 0.50f     // velocity multiplier per frame, lower stops faster
#define GROUND_FRICTION_SLIPPERY 0.90f   // oil

void controls_init(ControlConfig* config) {
    config->moveSpeed = GROUND_WALK_SPEED_CAP;
    config->jumpForce = 7.0f * FPS_SCALE_SQRT;
    config->gravity = GRAVITY;
    config->totalJumps = 1;
    config->flySpeed = 5.0f * FPS_SCALE;
}

bool controls_update(PlayerState* state, ControlConfig* config, joypad_port_t port) {
    // Tiny stick values can produce denormals in sqrtf/atan2f
    fpu_flush_denormals();

    joypad_poll();
    joypad_buttons_t pressed = joypad_get_buttons_pressed(port);
    joypad_buttons_t held = joypad_get_buttons_held(port);
    joypad_inputs_t inputs = joypad_get_inputs(port);

    // Z used to toggle debug fly mode
    if (pressed.z) {
        //debugFlyMode = !debugFlyMode;
    }

    // Stick X -> world X, stick Y -> world Z

    float stickX = apply_deadzone(inputs.stick_x / 128.0f);
    float stickY = apply_deadzone(inputs.stick_y / 128.0f);

    if (debugFlyMode) {
        // Debug fly: no gravity
        state->velX = -stickX * config->flySpeed;
        state->velZ = stickY * config->flySpeed;
        state->velY = 0.0f;

        // C-up/down to move vertically, A/B for faster
        if (held.c_up) {
            state->velY = config->flySpeed;
        } else if (held.c_down) {
            state->velY = -config->flySpeed;
        }

        if (held.a) {
            state->velY = config->flySpeed * 2.0f;
        } else if (held.b) {
            state->velY = -config->flySpeed * 2.0f;
        }

        return false;
    }

    // Accelerate toward the stick's target velocity, friction when released

    float inputMag = sqrtf(stickX * stickX + stickY * stickY);
    if (inputMag > 1.0f) inputMag = 1.0f;

    // X is inverted because the camera looks down -Z.
    // Chargepad speed buff doubles it (legs).
    extern float buff_get_speed_timer(void);
    float speedMult = buff_get_speed_timer() > 0.0f ? 2.0f : 1.0f;
    float targetVelX = -stickX * config->moveSpeed * speedMult;
    float targetVelZ = stickY * config->moveSpeed * speedMult;

    // On the ground, or in the air if this body part has air control
    bool hasAirControl = state->hasAirControl && !state->isGrounded;
    if (state->canMove && !state->isSliding && (state->isGrounded || hasAirControl)) {
        float friction = state->onOilPuddle ? GROUND_FRICTION_SLIPPERY : GROUND_FRICTION_NORMAL;

        if (inputMag > 0.1f) {
            // Accel tapers off as speed goes up
            float currentSpeed = sqrtf(state->velX * state->velX + state->velZ * state->velZ);
            float accel = GROUND_WALK_ACCEL - currentSpeed / 43.0f;
            if (accel < 0.1f) accel = 0.1f;

            // Slower uphill, a little faster downhill
            if (state->isOnSlope && state->slopeNormalY < 0.99f) {
                float steepness = sqrtf(state->slopeNormalX * state->slopeNormalX +
                                        state->slopeNormalZ * state->slopeNormalZ);

                if (steepness > 0.01f) {
                    float targetLen = sqrtf(targetVelX * targetVelX + targetVelZ * targetVelZ);
                    if (targetLen > 0.1f) {
                        float moveDirX = targetVelX / targetLen;
                        float moveDirZ = targetVelZ / targetLen;

                        // > 0 is treated as uphill
                        float uphillDot = (moveDirX * state->slopeNormalX + moveDirZ * state->slopeNormalZ) / steepness;

                        if (uphillDot > 0.0f) {
                            float uphillPenalty = 1.0f - steepness * uphillDot * 0.7f;
                            if (uphillPenalty < 0.3f) uphillPenalty = 0.3f;
                            targetVelX *= uphillPenalty;
                            targetVelZ *= uphillPenalty;
                        } else {
                            float downhillBoost = 1.0f - uphillDot * steepness * 0.3f;
                            if (downhillBoost > 1.5f) downhillBoost = 1.5f;
                            targetVelX *= downhillBoost;
                            targetVelZ *= downhillBoost;
                        }
                    }
                }
            }

            // Steering lerp; oil makes it sluggish
            float steerRate = state->onOilPuddle ? 0.05f : 0.5f;
            state->velX += (targetVelX - state->velX) * steerRate;
            state->velZ += (targetVelZ - state->velZ) * steerRate;

            // Ramp the speed up separately from the direction
            float targetSpeed = sqrtf(targetVelX * targetVelX + targetVelZ * targetVelZ);
            if (currentSpeed < targetSpeed) {
                currentSpeed += accel;
                if (currentSpeed > targetSpeed) currentSpeed = targetSpeed;
            }

            if (currentSpeed > 0.1f) {
                float velLen = sqrtf(state->velX * state->velX + state->velZ * state->velZ);
                if (velLen > 0.1f) {
                    state->velX = (state->velX / velLen) * currentSpeed;
                    state->velZ = (state->velZ / velLen) * currentSpeed;
                }
            }
        } else {
            state->velX *= friction;
            state->velZ *= friction;

            if (state->velX * state->velX + state->velZ * state->velZ < 0.5f) {
                state->velX = 0.0f;
                state->velZ = 0.0f;
            }
        }

        // Hard cap, otherwise slope boosts and lerps can stack into runaway speed
        float maxSpeed = config->moveSpeed * speedMult;
        float speedSq = state->velX * state->velX + state->velZ * state->velZ;
        if (speedSq > maxSpeed * maxSpeed) {
            float scale = maxSpeed / sqrtf(speedSq);
            state->velX *= scale;
            state->velZ *= scale;
        }
    }

    if (state->canRotate) {
        if (fabsf(stickX) > 0.1f || fabsf(stickY) > 0.1f) {
            state->playerAngle = atan2f(-targetVelX, targetVelZ);
        }
    }
    if(pressed.l){
        partsObtained--;
    }
    if(pressed.r){
        partsObtained++;
    }
    // No gravity while grounded; ground collision owns Y then.
    // Airborne slides still fall.
    if (!state->isGrounded) {
        // Gliding (arms spin) quarters gravity; the chargepad glide buff halves it again
        extern bool buff_get_glide_active(void);
        float gravityMult = 1.0f;
        if (state->isGliding) {
            gravityMult = buff_get_glide_active() ? 0.125f : 0.25f;
        }
        if (reverseGravity) {
            state->velY += config->gravity * gravityMult;
        } else {
            state->velY -= config->gravity * gravityMult;
        }
    }
    if (partsObtained == 3 && !disableNormalJump)
    {
        // A to jump, up to totalJumps in the air
        if (pressed.a && state->currentJumps < config->totalJumps)
        {
            state->velY = config->jumpForce;
            state->currentJumps++;
            state->isGrounded = false;
        }
    }

    bool isMoving = (fabsf(state->velX) > 0.1f || fabsf(state->velZ) > 0.1f) && state->canMove;
    return isMoving;
}

// Replay button bits, must match the encoding in game.c
#define REPLAY_BTN_A       0x0001
#define REPLAY_BTN_B       0x0002
#define REPLAY_BTN_Z       0x0004
#define REPLAY_BTN_START   0x0008
#define REPLAY_BTN_DU      0x0010
#define REPLAY_BTN_DD      0x0020
#define REPLAY_BTN_DL      0x0040
#define REPLAY_BTN_DR      0x0080
#define REPLAY_BTN_L       0x0100
#define REPLAY_BTN_R       0x0200
#define REPLAY_BTN_CU      0x0400
#define REPLAY_BTN_CD      0x0800
#define REPLAY_BTN_CL      0x1000
#define REPLAY_BTN_CR      0x2000

// Previous frame's buttons, to derive "pressed" from recorded "held"
static uint16_t prevReplayButtons = 0;

bool controls_update_replay(PlayerState* state, ControlConfig* config, int8_t stickX, int8_t stickY, uint16_t buttons) {
    // These have come in as garbage during level transitions before;
    if (state == NULL || config == NULL) {
        return false;
    }
    // bail unless they point into 8MB of RDRAM.
    uintptr_t statePtr = (uintptr_t)state;
    uintptr_t configPtr = (uintptr_t)config;
    if (statePtr < 0x80000000 || statePtr >= 0x80800000 ||
        configPtr < 0x80000000 || configPtr >= 0x80800000) {
        return false;
    }

    // Same denormal guard as controls_update
    fpu_flush_denormals();

    bool heldA = (buttons & REPLAY_BTN_A) != 0;
    bool heldB = (buttons & REPLAY_BTN_B) != 0;
    bool heldL = (buttons & REPLAY_BTN_L) != 0;
    bool heldR = (buttons & REPLAY_BTN_R) != 0;
    bool heldCU = (buttons & REPLAY_BTN_CU) != 0;
    bool heldCD = (buttons & REPLAY_BTN_CD) != 0;

    // Pressed = held now but not last frame
    bool pressedA = heldA && !(prevReplayButtons & REPLAY_BTN_A);
    bool pressedL = heldL && !(prevReplayButtons & REPLAY_BTN_L);
    bool pressedR = heldR && !(prevReplayButtons & REPLAY_BTN_R);

    prevReplayButtons = buttons;

    float stickXf = apply_deadzone(stickX / 128.0f);
    float stickYf = apply_deadzone(stickY / 128.0f);

    if (debugFlyMode) {
        // Debug fly: no gravity
        state->velX = -stickXf * config->flySpeed;
        state->velZ = stickYf * config->flySpeed;
        state->velY = 0.0f;

        if (heldCU) {
            state->velY = config->flySpeed;
        } else if (heldCD) {
            state->velY = -config->flySpeed;
        }

        if (heldA) {
            state->velY = config->flySpeed * 2.0f;
        } else if (heldB) {
            state->velY = -config->flySpeed * 2.0f;
        }

        return false;
    }

    float inputMag = sqrtf(stickXf * stickXf + stickYf * stickYf);
    if (inputMag > 1.0f) inputMag = 1.0f;

    float targetVelX = -stickXf * config->moveSpeed;
    float targetVelZ = stickYf * config->moveSpeed;

    bool hasAirControl = state->hasAirControl && !state->isGrounded;
    if (state->canMove && !state->isSliding && (state->isGrounded || hasAirControl)) {
        float friction = state->onOilPuddle ? GROUND_FRICTION_SLIPPERY : GROUND_FRICTION_NORMAL;

        if (inputMag > 0.1f) {
            float currentSpeed = sqrtf(state->velX * state->velX + state->velZ * state->velZ);
            float accel = GROUND_WALK_ACCEL - currentSpeed / 43.0f;
            if (accel < 0.1f) accel = 0.1f;

            if (state->isOnSlope && state->slopeNormalY < 0.99f) {
                float steepness = sqrtf(state->slopeNormalX * state->slopeNormalX +
                                        state->slopeNormalZ * state->slopeNormalZ);

                if (steepness > 0.01f) {
                    float targetLen = sqrtf(targetVelX * targetVelX + targetVelZ * targetVelZ);
                    if (targetLen > 0.1f) {
                        float moveDirX = targetVelX / targetLen;
                        float moveDirZ = targetVelZ / targetLen;
                        float uphillDot = (moveDirX * state->slopeNormalX + moveDirZ * state->slopeNormalZ) / steepness;

                        if (uphillDot > 0.0f) {
                            float uphillPenalty = 1.0f - steepness * uphillDot * 0.7f;
                            if (uphillPenalty < 0.3f) uphillPenalty = 0.3f;
                            targetVelX *= uphillPenalty;
                            targetVelZ *= uphillPenalty;
                        } else {
                            float downhillBoost = 1.0f - uphillDot * steepness * 0.3f;
                            if (downhillBoost > 1.5f) downhillBoost = 1.5f;
                            targetVelX *= downhillBoost;
                            targetVelZ *= downhillBoost;
                        }
                    }
                }
            }

            float steerRate = state->onOilPuddle ? 0.05f : 0.5f;
            state->velX += (targetVelX - state->velX) * steerRate;
            state->velZ += (targetVelZ - state->velZ) * steerRate;

            float targetSpeed = sqrtf(targetVelX * targetVelX + targetVelZ * targetVelZ);
            if (currentSpeed < targetSpeed) {
                currentSpeed += accel;
                if (currentSpeed > targetSpeed) currentSpeed = targetSpeed;
            }

            if (currentSpeed > 0.1f) {
                float velLen = sqrtf(state->velX * state->velX + state->velZ * state->velZ);
                if (velLen > 0.1f) {
                    state->velX = (state->velX / velLen) * currentSpeed;
                    state->velZ = (state->velZ / velLen) * currentSpeed;
                }
            }
        } else {
            state->velX *= friction;
            state->velZ *= friction;

            if (state->velX * state->velX + state->velZ * state->velZ < 0.5f) {
                state->velX = 0.0f;
                state->velZ = 0.0f;
            }
        }

        // Hard cap, otherwise slope boosts and lerps can stack into runaway speed
        float maxSpeed = config->moveSpeed;
        float speedSq = state->velX * state->velX + state->velZ * state->velZ;
        if (speedSq > maxSpeed * maxSpeed) {
            float scale = maxSpeed / sqrtf(speedSq);
            state->velX *= scale;
            state->velZ *= scale;
        }
    }

    if (state->canRotate) {
        if (fabsf(stickXf) > 0.1f || fabsf(stickYf) > 0.1f) {
            state->playerAngle = atan2f(-targetVelX, targetVelZ);
        }
    }

    if (pressedL) {
        partsObtained--;
    }
    if (pressedR) {
        partsObtained++;
    }

    if (!state->isGrounded) {
        extern bool buff_get_glide_active(void);
        float gravityMult = 1.0f;
        if (state->isGliding) {
            gravityMult = buff_get_glide_active() ? 0.125f : 0.25f;
        }
        if (reverseGravity) {
            state->velY += config->gravity * gravityMult;
        } else {
            state->velY -= config->gravity * gravityMult;
        }
    }

    if (partsObtained == 3 && !disableNormalJump) {
        if (pressedA && state->currentJumps < config->totalJumps) {
            state->velY = config->jumpForce;
            state->currentJumps++;
            state->isGrounded = false;
        }
    }

    bool isMoving = (fabsf(state->velX) > 0.1f || fabsf(state->velZ) > 0.1f) && state->canMove;
    return isMoving;
}
