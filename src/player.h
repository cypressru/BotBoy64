#ifndef PLAYER_H
#define PLAYER_H

#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include <t3d/t3dmodel.h>
#include <t3d/t3dskeleton.h>
#include <t3d/t3danim.h>
#include "controls.h"
#include "constants.h"
#include "mapLoader.h"

struct MapRuntime;

// Robot body parts - determines animation set and abilities
typedef enum {
    PLAYER_PART_HEAD,
    PLAYER_PART_TORSO,
    PLAYER_PART_ARMS,
    PLAYER_PART_LEGS,
    PLAYER_PART_COUNT
} PlayerPart;

typedef struct Player {
    // World position
    float x, y, z;
    float groundLevel;

    PlayerState physics;
    ControlConfig config;

    float angle;  // radians

    T3DModel* model;
    T3DSkeleton skeleton;
    T3DSkeleton skeletonBlend;
    T3DAnim* currentAnim;

    // Torso mode animations
    T3DAnim animIdle;
    T3DAnim animWalk;
    T3DAnim animJumpCharge;
    T3DAnim animJumpLaunch;
    T3DAnim animJumpLand;
    T3DAnim animWait;
    T3DAnim animPain1;
    T3DAnim animPain2;
    T3DAnim animDeath;
    T3DAnim animSlideFront;
    T3DAnim animSlideFrontRecover;
    T3DAnim animSlideBack;
    T3DAnim animSlideBackRecover;
    bool torsoHasAnims;

    // Arms mode animations
    T3DAnim animArmsIdle;
    T3DAnim animArmsWalk1;
    T3DAnim animArmsWalk2;
    T3DAnim animArmsJump;
    T3DAnim animArmsJumpLand;
    T3DAnim animArmsSpin;
    T3DAnim animArmsWhip;
    T3DAnim animArmsDeath;
    T3DAnim animArmsPain1;
    T3DAnim animArmsPain2;
    T3DAnim animArmsSlide;
    bool armsHasAnims;

    // Head mode animations
    T3DAnim animHeadIdle;
    T3DAnim animHeadWalk;
    bool headHasAnims;

    // Fullbody mode additional animations (beyond torso slots)
    T3DAnim fbAnimRun;
    T3DAnim fbAnimCrouch;
    T3DAnim fbAnimCrouchJump;
    T3DAnim fbAnimCrouchJumpHover;
    T3DAnim fbAnimSpinAir;
    T3DAnim fbAnimSpinAtk;
    T3DAnim fbAnimSpinCharge;
    T3DAnim fbAnimRunNinja;
    T3DAnim fbAnimCrouchAttack;
    bool fbHasAnims;

    // Body part mode
    PlayerPart currentPart;
    int partSwitchCooldown;
    bool isArmsMode;

    // Jump charge state (torso mode)
    bool isCharging;
    bool isJumping;
    bool isLanding;
    bool jumpAnimPaused;
    float jumpChargeTime;
    float jumpAimX, jumpAimY;
    float lastValidAimX, lastValidAimY;
    float aimGraceTimer;
    float jumpPeakY;
    float jumpArcEndX;  // camera targets this during charge

    // Arms mode combat state
    bool armsIsSpinning;
    bool armsIsWhipping;
    bool armsIsGliding;
    bool armsHasDoubleJumped;
    bool armsIsWallJumping;
    float armsSpinTime;
    float armsWhipTime;
    float armsWallJumpAngle;
    float spinHitCooldown;
    uint64_t spinHitEnemies;  // bitfield of decorations already hit this spin

    // Fullbody crouch mechanics
    bool fbIsCrouching;       // holding Z
    bool fbIsLongJumping;
    bool fbIsBackflipping;
    float fbLongJumpSpeed;
    bool fbIsHovering;        // B while crouching
    float fbHoverTime;
    bool fbCrouchJumpWindup;  // before launch
    float fbCrouchJumpWindupTime;
    bool fbCrouchJumpRising;  // plays fb_crouch_jump
    float fbHoverTiltX;       // degrees
    float fbHoverTiltZ;
    float fbHoverTiltVelX;
    float fbHoverTiltVelZ;

    // Fullbody attacks
    bool fbIsSpinning;
    bool fbIsSpinningAir;
    float fbSpinTime;
    bool fbIsCharging;        // Z+B hold
    float fbChargeTime;
    bool fbIsCrouchAttacking;
    float fbCrouchAttackTime;

    bool fbIsWallJumping;
    float fbWallJumpAngle;

    bool fbWasCrouchingPrev;
    bool fbWasAirborne;       // for landing detection
    bool fbJustLandedFromSpecial;  // blocks an instant jump after long jump/hover
    int fbFramesSinceGrounded; // wall jump grace

    // Wall jump state (torso mode)
    bool torsoIsWallJumping;
    float torsoWallJumpAngle;
    int wallJumpInputBuffer;  // frames since A was pressed

    // Squash and stretch
    float squashScale;
    float squashVelocity;
    float landingSquash;
    float chargeSquash;

    // Coyote time and jump buffering
    float coyoteTimer;
    float jumpBufferTimer;
    bool isBufferedCharge;

    // Triple jump combo (torso)
    int jumpComboCount;      // 0..2
    float jumpComboTimer;    // window to continue after landing

    // Idle fidget
    int idleFrames;
    bool playingFidget;
    float fidgetPlayTime;

    // Slide anim
    bool wasSliding;
    bool isSlidingFront;
    bool isSlideRecovering;
    float slideRecoverTime;

    // Health and damage
    int health;
    int maxHealth;
    bool isDead;
    bool isHurt;
    float hurtAnimTime;
    T3DAnim* currentPainAnim;
    float invincibilityTimer;
    int invincibilityFlashFrame;

    // Death and respawn
    float deathTimer;
    bool isRespawning;
    float respawnDelayTimer;

    float spawnX, spawnY, spawnZ;

    // Camera (per player for splitscreen)
    T3DVec3 camPos;
    T3DVec3 camTarget;
    float smoothCamX, smoothCamY;
    float smoothCamTargetX;  // arc preview offset
    float smoothCollisionCamX, smoothCollisionCamY, smoothCollisionCamZ;

    // Death iris
    float irisRadius;
    float irisCenterX, irisCenterY;
    float irisTargetX, irisTargetY;
    bool irisActive;
    float irisPauseTimer;
    bool irisPaused;
    float fadeAlpha;  // 0 = clear, 1 = black

    joypad_port_t port;
    joypad_buttons_t prevHeld;

    color_t tint;
    int playerIndex;

    T3DMat4FP* matFP;

    T3DAnim* attachedAnim;  // skip re-attaching the same anim, it's expensive
} Player;

// model is shared between players
void player_init(Player* p, int index, T3DModel* model, float x, float y, float z, PlayerPart bodyPart);

void player_deinit(Player* p);

void player_reset(Player* p);

// inputEnabled is false during countdown, cutscenes, etc.
void player_update(Player* p, MapLoader* map, struct MapRuntime* runtime,
                   float dt, bool inputEnabled);

// HEAD/TORSO load torso_* + head_*, ARMS loads arms_*, LEGS loads fb_* (fullbody)
void player_load_animations(Player* p, T3DModel* model, PlayerPart bodyPart);

// Returns false if invincible. Prefixed to avoid clashing with the old game.c version.
bool player_apply_damage(Player* p, int damage);

void player_apply_knockback(Player* p, float fromX, float fromZ, float strength);

void player_respawn(Player* p);

// No player_is_dead() (clashes with mapData.h): check p->isDead directly.

void player_draw(Player* p, T3DViewport* vp);

// Jump arc preview while charging (torso)
void player_draw_arc(Player* p, MapLoader* map, T3DModel* arcModel, T3DMat4FP* arcMat);

// Hurt, dead, cutscene, etc.
bool player_is_input_blocked(Player* p);

void player_attach_anim(Player* p, T3DAnim* anim);

float player_get_speed(Player* p);

void player_update_camera(Player* p, float dt);

// Timing
#define PLAYER_COYOTE_TIME 0.3f          // can still jump this long after leaving ground
#define PLAYER_JUMP_BUFFER_TIME 0.25f    // jump pressed this early before landing still counts
#define PLAYER_AIM_GRACE_THRESHOLD 0.15f  // stick threshold

// Triple jump combo (torso)
#define PLAYER_JUMP_COMBO_WINDOW 0.4f    // seconds after landing
#define PLAYER_JUMP_COMBO_CHARGE_MULT_1 1.0f   // charge rate per combo step
#define PLAYER_JUMP_COMBO_CHARGE_MULT_2 1.5f
#define PLAYER_JUMP_COMBO_CHARGE_MULT_3 2.0f
#define PLAYER_JUMP_COMBO_POWER_MULT_1 1.0f    // launch velocity per combo step
#define PLAYER_JUMP_COMBO_POWER_MULT_2 1.3f
#define PLAYER_JUMP_COMBO_POWER_MULT_3 1.6f
#define PLAYER_AIM_GRACE_DURATION 0.1f
#define PLAYER_INVINCIBILITY_DURATION 1.5f // seconds
#define PLAYER_INVINCIBILITY_FLASH_RATE 4  // frames

// Torso jump physics
#define PLAYER_HOP_THRESHOLD 0.15f               // shorter press = hop
#define PLAYER_MAX_CHARGE_TIME 1.5f

// FPS-scaled
#define PLAYER_CHARGE_JUMP_EARLY_BASE (3.0f * FPS_SCALE_SQRT)
#define PLAYER_CHARGE_JUMP_EARLY_MULT (2.0f * FPS_SCALE_SQRT)

#define PLAYER_HOP_VELOCITY_Y (5.0f * FPS_SCALE_SQRT)
#define PLAYER_HOP_FORWARD_SPEED (1.0f * FPS_SCALE)

// Damp sideways movement
#define PLAYER_HORIZONTAL_SCALE 0.4f

#define PLAYER_WALL_KICK_VEL_Y 8.0f
#define PLAYER_WALL_KICK_VEL_XZ 4.0f

#define PLAYER_SQUASH_SPRING_K 24.0f
#define PLAYER_SQUASH_DAMPING 8.0f

// Rescales so output starts at 0 just past the deadzone
static inline float player_apply_deadzone(float value) {
    const float deadzone = 0.15f;
    if (value > deadzone) return (value - deadzone) / (1.0f - deadzone);
    if (value < -deadzone) return (value + deadzone) / (1.0f - deadzone);
    return 0.0f;
}

#endif // PLAYER_H
