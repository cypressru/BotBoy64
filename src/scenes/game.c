#include <libdragon.h>
#include <rdpq_tri.h>
#include <rdpq_sprite.h>
#include <fgeom.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include <t3d/t3dmodel.h>
#include <t3d/t3dskeleton.h>
#include <t3d/t3danim.h>
#include <t3d/tpx.h>
#include "game.h"
#include "../scene.h"
#include "../controls.h"
#include "../player.h"
#include "../mapLoader.h"
#include "../mapData.h"
#define LEVELS_AUDIO_IMPLEMENTATION
#include "../levels.h"
#define LEVEL3_SPECIAL_IMPLEMENTATION
#define DECO_RENDER_OWNER
#include "../deco_render.h"
#include "../PsyopsCode.h"
#include "../constants.h"
#include "../save.h"
#include "../ui.h"
#include "../debug_menu.h"
#include "level_select.h"
#include "level_complete.h"
#include "demo_scene.h"
#include "../demo_data.h"
#include <stddef.h>
#include <stdbool.h>
#include <math.h>
#include <malloc.h>

#define FB_COUNT 3

// shared across everything that includes mapData.h
bool g_activationState[MAX_ACTIVATION_IDS] = {false};

// uncomment for heap checks every frame (slow)
// #define DEBUG_RSP_VALIDATION

#ifdef DEBUG_RSP_VALIDATION
static uint32_t heap_check_counter = 0;
#define HEAP_CHECK_CANARY 0xDEADC0DE

static void heap_check(const char* location) {
    heap_check_counter++;
    uint32_t* test = (uint32_t*)malloc(32);
    if (!test) { debugf("[HEAP] FAIL %s: NULL\n", location); return; }
    for (int i = 0; i < 8; i++) test[i] = HEAP_CHECK_CANARY;
    for (int i = 0; i < 8; i++) {
        if (test[i] != HEAP_CHECK_CANARY) {
            debugf("[HEAP] CORRUPT %s: [%d]=0x%08lX\n", location, i, (unsigned long)test[i]);
        }
    }
    free(test);
    debugf("[H]%s\n", location);
}
#define HEAP_CHECK(loc) heap_check(loc)
#else
#define HEAP_CHECK(loc) ((void)0)
#endif

// cheap checks, always on
static bool skeleton_matrices_valid(const T3DSkeleton* skel, const char* name) {
    (void)name;  // Unused when not debugging
    if (!skel || !skel->boneMatricesFP || !skel->skeletonRef) return false;
    uint16_t boneCount = skel->skeletonRef->boneCount;
    if (boneCount == 0 || boneCount > 256) return false;
    for (uint16_t i = 0; i < boneCount; i++) {
        T3DMat4FP* mat = &skel->boneMatricesFP[i];
        uint32_t* vals32 = (uint32_t*)mat;
        for (int j = 0; j < 8; j++) {
            if (vals32[j] == 0xFEFEFEFE || vals32[j] == 0xDEADBEEF ||
                vals32[j] == 0xCAFEBABE || vals32[j] == 0xDEADC0DE) {
                return false;
            }
        }
    }
    return true;
}

typedef enum {
    PART_HEAD,
    PART_TORSO,
    PART_ARMS,
    PART_LEGS,
    PART_COUNT
} RobotParts;

static RobotParts currentPart = PART_TORSO;
static int partSwitchCooldown = 0;

int partsObtained = 3; // 0 = head, 1 = torso, 2 = arms, 3 = legs

// extern'd in mapData.h
bool g_checkpointActive = false;
float g_checkpointX = 0.0f;
float g_checkpointY = 0.0f;
float g_checkpointZ = 0.0f;

// mirrors player.isRespawning for mapData.h
bool g_playerIsRespawning = false;

// used by chargepad to pick a buff
int get_current_body_part(void) {
    return (int)currentPart;
}

// each body part is a separate model with its own anims
static const char* BODY_PART_MODEL_PATHS[PART_COUNT] = {
    "rom:/Robo_torso.t3dm",  // PART_HEAD - uses torso model with head_ animations
    "rom:/Robo_torso.t3dm",  // PART_TORSO - uses torso model
    "rom:/Robo_arms.t3dm",   // PART_ARMS - uses arms model
    "rom:/Robo_fb.t3dm",     // PART_LEGS (fullbody) - uses fullbody model
};

static inline const char* get_body_part_model_path(RobotParts part) {
    if (part >= 0 && part < PART_COUNT) {
        return BODY_PART_MODEL_PATHS[part];
    }
    return BODY_PART_MODEL_PATHS[PART_TORSO];  // Fallback
}

wav64_t sfxBoltCollect;
wav64_t sfxTurretFire;
wav64_t sfxTurretZap;
wav64_t sfxJumpSound;

// slime profiling counters
uint32_t g_slimeGroundTicks = 0;
uint32_t g_slimeDecoGroundTicks = 0;
uint32_t g_slimeWallTicks = 0;
uint32_t g_slimeMathTicks = 0;
uint32_t g_slimeSpringTicks = 0;
int g_slimeUpdateCount = 0;

// render profiling
static uint32_t g_renderMapTicks = 0;
static uint32_t g_renderDecoTicks = 0;
static uint32_t g_renderPlayerTicks = 0;
static uint32_t g_renderShadowTicks = 0;
static uint32_t g_renderHUDTicks = 0;
static uint32_t g_renderTotalTicks = 0;
static uint32_t g_audioTicks = 0;
static uint32_t g_inputTicks = 0;
static uint32_t g_cameraTicks = 0;
__attribute__((unused)) static uint32_t g_physicsTicks = 0;
static int g_lastFrameUs = 0;  // Average frame time in microseconds (for HUD)

// frame time graph
#define PERF_GRAPH_WIDTH 64    // Number of samples to display
#define PERF_GRAPH_HEIGHT 40   // Height in pixels
#define PERF_GRAPH_TARGET_US 33333  // Target frame time (30 FPS = 33.3ms)
static int perfGraphData[PERF_GRAPH_WIDTH] = {0};  // Frame time history in microseconds
static int perfGraphHead = 0;          // Circular buffer head
static bool perfGraphEnabled = false;  // Toggle with C-Left+C-Right (disabled - causes rdpq_debug crashes)
static bool gameSceneInitialized = false;

static sprite_t *test_sprite = NULL;
static sprite_t *shadowSprite = NULL;

// health HUD, sprites loaded on first hit
static sprite_t *healthSprites[4] = {NULL, NULL, NULL, NULL};  // health1-4.sprite
static bool healthSpritesLoaded = false;
static float healthHudY = -40.0f;      // Y position (negative = off screen)
static float healthHudTargetY = -40.0f; // Target Y position
static float healthFlashTimer = 0.0f;  // Flash effect timer
static bool healthHudVisible = false;
static float healthHudHideTimer = 0.0f; // Timer to auto-hide after damage
#define HEALTH_HUD_SHOW_Y 3.0f         // Y position when visible (raised 5px)
#define HEALTH_HUD_HIDE_Y -70.0f       // Y position when hidden (64px sprite at 2x scale)
#define HEALTH_HUD_SPEED 8.0f          // Animation speed
#define HEALTH_FLASH_DURATION 0.8f     // How long to flash
#define HEALTH_DISPLAY_DURATION 2.0f   // How long to show after damage

// bolt HUD, sprites loaded on first pickup
#define SCREW_HUD_FRAME_COUNT 6
static sprite_t *screwSprites[SCREW_HUD_FRAME_COUNT] = {NULL};
static bool screwSpritesLoaded = false;
static float screwHudX = 270.0f;       // X position (positive = off screen right, for 256px width)
static float screwHudTargetX = 270.0f; // Target X position
static int screwAnimFrame = 0;         // Current animation frame (0-12)
static float screwAnimTimer = 0.0f;    // Timer for animation
static bool screwHudVisible = false;
static float screwHudHideTimer = 0.0f; // Timer to auto-hide after collection

// TMEM debug print timer (1s)
#define SCREW_HUD_SHOW_X 180.0f        // X position when visible (right side, for 256px width)
#define SCREW_HUD_HIDE_X 270.0f        // X position when hidden (off screen right, for 256px width)
#define SCREW_HUD_SPEED 8.0f           // Slide animation speed
#define SCREW_ANIM_FPS 8.0f            // Animation frames per second (slower spin)
#define SCREW_DISPLAY_DURATION 2.5f    // How long to show after collection

// golden screw HUD, sprites loaded on first pickup
#define GOLDEN_HUD_FRAME_COUNT 8
static sprite_t *goldenSprites[GOLDEN_HUD_FRAME_COUNT] = {NULL};
static bool goldenSpritesLoaded = false;
static float goldenHudX = -50.0f;         // X position (negative = off screen left)
static float goldenHudTargetX = -50.0f;   // Target X position
static int goldenAnimFrame = 0;           // Current animation frame
static float goldenAnimTimer = 0.0f;      // Timer for animation
static bool goldenHudVisible = false;
static float goldenHudHideTimer = 0.0f;   // Timer to auto-hide after collection
#define GOLDEN_HUD_SHOW_X 8.0f            // X position when visible (left side)
#define GOLDEN_HUD_HIDE_X -50.0f          // X position when hidden (off screen left)
#define GOLDEN_HUD_SHOW_Y 8.0f            // Y position (same as bolt HUD)
#define GOLDEN_HUD_SPEED 8.0f             // Slide animation speed
#define GOLDEN_ANIM_FPS 10.0f             // Animation FPS (slightly faster spin for golden)
#define GOLDEN_DISPLAY_DURATION 3.0f      // How long to show after collection

// shown after the last collectible is picked up
static bool rewardPopupActive = false;
static float rewardPopupTimer = 0.0f;
#define REWARD_POPUP_DURATION 4.0f     // How long to show the reward popup (4 seconds)

static sprite_t *countdownSprites[4] = {NULL, NULL, NULL, NULL};  // Three, Two, One, Go

// level complete rank sprite (D..S)
static sprite_t *rankSprite = NULL;
static char rankSpriteChar = 0;

static T3DVertPacked *shadowVerts = NULL;

// slime oil trail decal (4 verts = 2 packed)
static T3DVertPacked *decalVerts = NULL;
static T3DMat4FP *decalMatFP = NULL;

static MapLoader mapLoader;
static LevelID currentLevel;

static MapRuntime mapRuntime;
static T3DMat4FP* decoMatFP;

// Lighting. Map light is static and only hits level geometry; the entity
// light (player + decos) can be changed at runtime by checkpoints and
// DECO_LIGHT_TRIGGER.
static struct {
    // current values
    uint8_t ambientR, ambientG, ambientB;           // Ambient (affects everything)
    uint8_t directionalR, directionalG, directionalB;  // Map directional (stage only)
    // entity light (player & decos only)
    uint8_t entityDirectR, entityDirectG, entityDirectB;
    float entityLightDirX, entityLightDirY, entityLightDirZ;  // Entity light direction
    // lerp targets
    uint8_t targetAmbientR, targetAmbientG, targetAmbientB;
    uint8_t targetDirectionalR, targetDirectionalG, targetDirectionalB;
    uint8_t targetEntityDirectR, targetEntityDirectG, targetEntityDirectB;
    float targetEntityDirX, targetEntityDirY, targetEntityDirZ;
    // lerp start values
    uint8_t fromAmbientR, fromAmbientG, fromAmbientB;
    uint8_t fromDirectionalR, fromDirectionalG, fromDirectionalB;
    uint8_t fromEntityDirectR, fromEntityDirectG, fromEntityDirectB;
    float fromEntityDirX, fromEntityDirY, fromEntityDirZ;
    // 0 = from, 1 = target
    float lerpProgress;
    bool isLerping;
    // restored on respawn
    uint8_t checkpointAmbientR, checkpointAmbientG, checkpointAmbientB;
    uint8_t checkpointDirectionalR, checkpointDirectionalG, checkpointDirectionalB;
    uint8_t checkpointEntityDirectR, checkpointEntityDirectG, checkpointEntityDirectB;
    float checkpointEntityDirX, checkpointEntityDirY, checkpointEntityDirZ;
    bool hasCheckpointLighting;
} lightingState;

// party fog: color cycling fog while a jukebox plays
static float partyFogIntensity = 0.0f;  // 0 = no fog, 1 = full fog
static float partyFogHue = 0.0f;        // Color cycling (0-360)

// h: 0-360, s/v: 0-1
static void hsv_to_rgb(float h, float s, float v, uint8_t* r, uint8_t* g, uint8_t* b) {
    float c = v * s;
    float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
    float m = v - c;
    float rf, gf, bf;

    if (h < 60)       { rf = c; gf = x; bf = 0; }
    else if (h < 120) { rf = x; gf = c; bf = 0; }
    else if (h < 180) { rf = 0; gf = c; bf = x; }
    else if (h < 240) { rf = 0; gf = x; bf = c; }
    else if (h < 300) { rf = x; gf = 0; bf = c; }
    else              { rf = c; gf = 0; bf = x; }

    *r = (uint8_t)((rf + m) * 255.0f);
    *g = (uint8_t)((gf + m) * 255.0f);
    *b = (uint8_t)((bf + m) * 255.0f);
}

// single player instance, shares the Player struct with multiplayer
static Player player;

// Old code used loose statics; these macros map them onto the Player struct
// so game.c and multiplayer share the same state. Drop them as code gets
// moved over to player.* directly.

#define cubeX player.x
#define cubeY player.y
#define cubeZ player.z

// torso jump/charge
#define isCharging player.isCharging
#define isJumping player.isJumping
#define isLanding player.isLanding
#define jumpAnimPaused player.jumpAnimPaused
#define jumpChargeTime player.jumpChargeTime
#define jumpAimX player.jumpAimX
#define jumpAimY player.jumpAimY
#define lastValidAimX player.lastValidAimX
#define lastValidAimY player.lastValidAimY
#define aimGraceTimer player.aimGraceTimer
#define jumpPeakY player.jumpPeakY
#define jumpArcEndX player.jumpArcEndX
#define torsoIsWallJumping player.torsoIsWallJumping
#define torsoWallJumpAngle player.torsoWallJumpAngle
#define wallJumpInputBuffer player.wallJumpInputBuffer
#define isBufferedCharge player.isBufferedCharge

// arms
#define isArmsMode player.isArmsMode
#define armsIsSpinning player.armsIsSpinning
#define armsIsWhipping player.armsIsWhipping
#define armsIsGliding player.armsIsGliding
#define armsHasDoubleJumped player.armsHasDoubleJumped
#define armsIsWallJumping player.armsIsWallJumping
#define armsSpinTime player.armsSpinTime
#define armsWhipTime player.armsWhipTime
#define armsWallJumpAngle player.armsWallJumpAngle
#define spinHitCooldown player.spinHitCooldown
#define spinHitEnemies player.spinHitEnemies

// fullbody (crouch etc)
#define fbIsCrouching player.fbIsCrouching
#define fbIsLongJumping player.fbIsLongJumping
#define fbIsBackflipping player.fbIsBackflipping
#define fbLongJumpSpeed player.fbLongJumpSpeed
#define fbIsHovering player.fbIsHovering
#define fbHoverTime player.fbHoverTime
#define fbHoverTiltX player.fbHoverTiltX
#define fbHoverTiltZ player.fbHoverTiltZ
#define fbHoverTiltVelX player.fbHoverTiltVelX
#define fbHoverTiltVelZ player.fbHoverTiltVelZ
#define fbIsSpinning player.fbIsSpinning
#define fbIsSpinningAir player.fbIsSpinningAir
#define fbSpinTime player.fbSpinTime
#define fbIsCharging player.fbIsCharging
#define fbChargeTime player.fbChargeTime
#define fbIsCrouchAttacking player.fbIsCrouchAttacking
#define fbCrouchAttackTime player.fbCrouchAttackTime
#define fbCrouchJumpWindup player.fbCrouchJumpWindup
#define fbCrouchJumpWindupTime player.fbCrouchJumpWindupTime
#define fbCrouchJumpRising player.fbCrouchJumpRising
#define fbIsWallJumping player.fbIsWallJumping
#define fbWallJumpAngle player.fbWallJumpAngle

#define squashScale player.squashScale
#define squashVelocity player.squashVelocity
#define landingSquash player.landingSquash
#define chargeSquash player.chargeSquash

#define coyoteTimer player.coyoteTimer
#define jumpBufferTimer player.jumpBufferTimer

#define idleFrames player.idleFrames
#define playingFidget player.playingFidget
#define fidgetPlayTime player.fidgetPlayTime

#define wasSliding player.wasSliding
#define isSlidingFront player.isSlidingFront
#define isSlideRecovering player.isSlideRecovering
#define slideRecoverTime player.slideRecoverTime

// health/damage. prefixed names because things like 'health' or
// 'deathTimer' clash with deco state fields
#define playerHealth player.health
#define maxPlayerHealth player.maxHealth
#define playerIsDead player.isDead
#define playerIsHurt player.isHurt
#define playerHurtAnimTime player.hurtAnimTime
#define playerCurrentPainAnim player.currentPainAnim
#define playerInvincibilityTimer player.invincibilityTimer
#define playerInvincibilityFlashFrame player.invincibilityFlashFrame

#define playerDeathTimer player.deathTimer
#define playerIsRespawning player.isRespawning
#define playerRespawnDelayTimer player.respawnDelayTimer

#define smoothCamX player.smoothCamX
#define smoothCamY player.smoothCamY
#define smoothCamTargetX player.smoothCamTargetX
#define smoothCollisionCamX player.smoothCollisionCamX
#define smoothCollisionCamY player.smoothCollisionCamY
#define smoothCollisionCamZ player.smoothCollisionCamZ

#define irisRadius player.irisRadius
#define irisCenterX player.irisCenterX
#define irisCenterY player.irisCenterY
#define irisTargetX player.irisTargetX
#define irisTargetY player.irisTargetY
#define irisActive player.irisActive
#define irisPauseTimer player.irisPauseTimer
#define irisPaused player.irisPaused
#define fadeAlpha player.fadeAlpha

// Chargepad buffs, depends on body part:
//   torso: 2x jump height on next charge jump
//   arms: 2x glide distance
//   legs: 5s of double speed + invincibility

static bool buffJumpActive = false;        // Torso: 2x jump height on next jump
static bool buffGlideActive = false;       // Arms: 2x glide distance
static float buffSpeedTimer = 0.0f;        // Legs: remaining time for speed buff
static bool buffInvincible = false;        // Active during speed buff (legs mode)

// accessors for mapData.h (chargepad)
bool buff_get_jump_active(void) { return buffJumpActive; }
void buff_set_jump_active(bool active) { buffJumpActive = active; }
bool buff_get_glide_active(void) { return buffGlideActive; }
void buff_set_glide_active(bool active) { buffGlideActive = active; }
float buff_get_speed_timer(void) { return buffSpeedTimer; }
void buff_set_speed_timer(float timer) { buffSpeedTimer = timer; buffInvincible = timer > 0.0f; }
bool buff_get_invincible(void) { return buffInvincible; }

// 0=HEAD, 1=TORSO, 2=ARMS, 3=LEGS
int get_current_body_part(void);  // defined after currentPart

static ControlConfig controlConfig;
static PlayerState playerState;

float playerRadius = PLAYER_RADIUS;
float playerHeight = PLAYER_HEIGHT;
T3DVec3 camTarget = {{0, PLAYER_CAMERA_OFFSET_Y, 0}};

// 0 = close, 1 = normal, 2 = far
static int cameraZoomLevel = 1;  // Start at normal zoom
static float smoothCamZoom = -150.0f;  // Smoothly lerps toward target zoom
#define CAM_ZOOM_CLOSE -110.0f   // Closer than normal
#define CAM_ZOOM_NORMAL -150.0f  // Current default
#define CAM_ZOOM_FAR -200.0f     // More zoomed out
#define CAM_ZOOM_LERP_SPEED 0.08f  // How fast zoom transitions (0-1, lower = smoother)

T3DModel *playerModel;

// player model + anims (Robo_torso, Robo_arms or Robo_fb depending on part)
T3DModel *torsoModel;
T3DSkeleton torsoSkel;

// buff FX texture swap
static sprite_t* buffFxSprite = NULL;        // FX texture for buff glow
static float buffFlashTimer = 0.0f;          // Timer for slow flash effect
static bool buffFlashState = false;          // Current flash state (normal/FX)

// cube used for the jump arc dots
T3DModel *arcDotModel;
T3DVertPacked* arcDotVerts;  // Flat-shaded arc dots (brighter than model-based)
T3DSkeleton torsoSkelBlend;
T3DAnim torsoAnimIdle;
T3DAnim torsoAnimWalk;
T3DAnim torsoAnimWalkSlow;
T3DAnim torsoAnimJumpCharge;
T3DAnim torsoAnimJumpLaunch;
T3DAnim torsoAnimJumpDouble;   // Double jump animation (second in combo)
T3DAnim torsoAnimJumpTriple;   // Triple jump animation (third in combo)
T3DAnim torsoAnimJumpLand;
T3DAnim torsoAnimWait;
T3DAnim torsoAnimPain1;
T3DAnim torsoAnimPain2;
T3DAnim torsoAnimDeath;
T3DAnim torsoAnimSlideFront;
T3DAnim torsoAnimSlideFrontRecover;
T3DAnim torsoAnimSlideBack;
T3DAnim torsoAnimSlideBackRecover;
bool torsoHasAnims = false;

// arms anims
T3DAnim armsAnimIdle;
T3DAnim armsAnimWalk1;
T3DAnim armsAnimWalk2;
T3DAnim armsAnimJump;
T3DAnim armsAnimJumpLand;
T3DAnim armsAnimAtkSpin;
T3DAnim armsAnimAtkWhip;
T3DAnim armsAnimDeath;
T3DAnim armsAnimPain1;
T3DAnim armsAnimPain2;
T3DAnim armsAnimSlide;
bool armsHasAnims = false;

// fullbody anims
T3DAnim fbAnimIdle;
T3DAnim fbAnimWalk;
T3DAnim fbAnimRun;
T3DAnim fbAnimJump;
T3DAnim fbAnimWait;
T3DAnim fbAnimCrouch;
T3DAnim fbAnimCrouchJump;
T3DAnim fbAnimCrouchJumpHover;
T3DAnim fbAnimLongJump;
T3DAnim fbAnimDeath;
T3DAnim fbAnimPain1;
T3DAnim fbAnimPain2;
T3DAnim fbAnimSlide;
T3DAnim fbAnimSpinAir;
T3DAnim fbAnimSpinAtk;
T3DAnim fbAnimSpinCharge;
T3DAnim fbAnimRunNinja;
T3DAnim fbAnimCrouchAttack;
bool fbHasAnims = false;

// falloff cutscene, loaded on demand
static T3DModel* cutsceneModel = NULL;
static T3DSkeleton cutsceneSkel;
static T3DAnim cutsceneAnim;
static bool cutsceneModelLoaded = false;
static bool cutsceneFalloffPlaying = false;
static float cutsceneFalloffTimer = 0.0f;
static float cutsceneFalloffX = 0.0f;
static float cutsceneFalloffY = 0.0f;
static float cutsceneFalloffZ = 0.0f;
static float cutsceneFalloffRotY = 0.0f;
static bool cutscenePlayerHidden = false;

// Cutscene 2 slideshow (double-buffered so frame swaps don't glitch)
#define CS2_FRAME_COUNT 37
bool g_cs2Triggered = false;  // extern'd in mapData.h
static bool cs2Playing = false;
static int cs2CurrentFrame = 0;
static float cs2FrameTimer = 0.0f;
static sprite_t* cs2CurrentSprite = NULL;
static sprite_t* cs2NextSprite = NULL;  // Pre-loaded next frame to prevent glitches

// in 30fps game frames (24fps blender frames * 1.25)
static const uint8_t CS2_FRAME_DURATIONS[CS2_FRAME_COUNT] = {
    33, 9, 5, 19, 5, 14, 5, 30, 38, 11,   // CS2_1 to CS2_10
    6, 8, 6, 6, 14, 6, 8, 6, 6, 25,       // CS2_11 to CS2_20
    10, 6, 19, 8, 8, 6, 5, 15, 8, 8,      // CS2_21 to CS2_30
    8, 8, 19, 21, 21, 14, 60              // CS2_31 to CS2_37
};

static void cs2_preload_next(int nextFrameNum) {
    if (nextFrameNum >= CS2_FRAME_COUNT) return;
    if (cs2NextSprite) return;

    char path[32];
    snprintf(path, sizeof(path), "rom:/CS2_%d.sprite", nextFrameNum + 1);
    cs2NextSprite = sprite_load(path);
    debugf("CS2: Pre-loaded frame %d\n", nextFrameNum + 1);
}

static void cs2_load_frame(int frameNum) {
    // let the RDP finish with the old textures before freeing them
    rspq_wait();

    if (cs2CurrentSprite) {
        sprite_free(cs2CurrentSprite);
        cs2CurrentSprite = NULL;
    }
    if (cs2NextSprite) {
        sprite_free(cs2NextSprite);
        cs2NextSprite = NULL;
    }

    // filenames are 1-indexed
    char path[32];
    snprintf(path, sizeof(path), "rom:/CS2_%d.sprite", frameNum + 1);
    cs2CurrentSprite = sprite_load(path);
    debugf("CS2: Loaded frame %d\n", frameNum + 1);

    cs2_preload_next(frameNum + 1);
}

static void cs2_advance_frame(void) {
    rspq_wait();

    if (cs2CurrentSprite) {
        sprite_free(cs2CurrentSprite);
    }

    cs2CurrentSprite = cs2NextSprite;
    cs2NextSprite = NULL;

    cs2_preload_next(cs2CurrentFrame + 1);
}

// Cutscene 3 (ending slideshow), 40 segments, double-buffered

#define CS3_SEGMENT_COUNT 40
bool g_cs3Triggered = false;  // extern'd in mapData.h
static bool cs3Playing = false;
static int cs3CurrentSegment = 0;
static float cs3FrameTimer = 0.0f;
static sprite_t* cs3CurrentSprite = NULL;
static sprite_t* cs3NextSprite = NULL;  // Pre-loaded next frame to prevent glitches

// in 30fps game frames
static const uint16_t CS3_FRAME_DURATIONS[CS3_SEGMENT_COUNT] = {
    19, 7, 17, 16, 27, 21, 7, 32, 33, 9,     // CS_3_1 to CS_3_10
    6, 19, 25, 24, 7, 17, 14, 16, 7, 5,      // CS_3_11 to CS_3_20
    16, 6, 15, 19, 13, 21, 9, 11, 7, 7,      // CS_3_21 to CS_3_30
    14, 8, 14, 18, 18, 7, 8, 8, 33, 220      // CS_3_31 to CS_3_40
};

static void cs3_preload_next(int nextSegmentNum) {
    if (nextSegmentNum >= CS3_SEGMENT_COUNT) return;
    if (cs3NextSprite) return;

    char path[32];
    snprintf(path, sizeof(path), "rom:/CS_3_%d.sprite", nextSegmentNum + 1);
    cs3NextSprite = sprite_load(path);
    debugf("CS3: Pre-loaded segment %d\n", nextSegmentNum + 1);
}

static void cs3_load_frame(int segmentNum) {
    // let the RDP finish with the old textures before freeing them
    rspq_wait();

    if (cs3CurrentSprite) {
        sprite_free(cs3CurrentSprite);
        cs3CurrentSprite = NULL;
    }
    if (cs3NextSprite) {
        sprite_free(cs3NextSprite);
        cs3NextSprite = NULL;
    }

    // filenames are 1-indexed
    char path[32];
    snprintf(path, sizeof(path), "rom:/CS_3_%d.sprite", segmentNum + 1);
    cs3CurrentSprite = sprite_load(path);
    debugf("CS3: Loaded segment %d\n", segmentNum + 1);

    cs3_preload_next(segmentNum + 1);
}

static void cs3_advance_frame(void) {
    rspq_wait();

    if (cs3CurrentSprite) {
        sprite_free(cs3CurrentSprite);
    }

    cs3CurrentSprite = cs3NextSprite;
    cs3NextSprite = NULL;

    cs3_preload_next(cs3CurrentSegment + 1);
}

// Cutscene 4: arms intro, 2 frames at 2.5s each

#define CS4_SEGMENT_COUNT 2
bool g_cs4Triggered = false;
static bool cs4Playing = false;
static int cs4CurrentSegment = 0;
static float cs4FrameTimer = 0.0f;
static sprite_t* cs4CurrentSprite = NULL;
static sprite_t* cs4NextSprite = NULL;

static const uint16_t CS4_FRAME_DURATIONS[CS4_SEGMENT_COUNT] = { 75, 75 };

static void cs4_preload_next(int nextSegmentNum) {
    if (nextSegmentNum >= CS4_SEGMENT_COUNT) return;
    if (cs4NextSprite) return;

    char path[32];
    snprintf(path, sizeof(path), "rom:/CS_4_%d.sprite", nextSegmentNum + 1);
    cs4NextSprite = sprite_load(path);
    debugf("CS4: Pre-loaded segment %d\n", nextSegmentNum + 1);
}

static void cs4_load_frame(int segmentNum) {
    rspq_wait();
    if (cs4CurrentSprite) { sprite_free(cs4CurrentSprite); cs4CurrentSprite = NULL; }
    if (cs4NextSprite) { sprite_free(cs4NextSprite); cs4NextSprite = NULL; }

    char path[32];
    snprintf(path, sizeof(path), "rom:/CS_4_%d.sprite", segmentNum + 1);
    cs4CurrentSprite = sprite_load(path);
    debugf("CS4: Loaded segment %d\n", segmentNum + 1);
    cs4_preload_next(segmentNum + 1);
}

static void cs4_advance_frame(void) {
    rspq_wait();
    if (cs4CurrentSprite) { sprite_free(cs4CurrentSprite); }
    cs4CurrentSprite = cs4NextSprite;
    cs4NextSprite = NULL;
    cs4_preload_next(cs4CurrentSegment + 1);
}

// fog override (DECO_FOGCOLOR)
static bool fogOverrideActive = false;
static uint8_t fogOverrideR = 0, fogOverrideG = 0, fogOverrideB = 0;
static float fogOverrideNear = 0.0f, fogOverrideFar = 0.0f;
static float fogOverrideBlend = 0.0f;
static uint8_t currentFogR = 0, currentFogG = 0, currentFogB = 0;
static float currentFogNear = 0.0f, currentFogFar = 0.0f;

// background color follows fog color
static float bgLerpR = 0.0f, bgLerpG = 0.0f, bgLerpB = 0.0f;
static bool bgLerpInitialized = false;
#define BG_LERP_SPEED 2.0f  // Same speed as fog color lerp

void game_get_current_fog(uint8_t* fogR, uint8_t* fogG, uint8_t* fogB, float* fogNear, float* fogFar) {
    *fogR = currentFogR;
    *fogG = currentFogG;
    *fogB = currentFogB;
    *fogNear = currentFogNear;
    *fogFar = currentFogFar;
}

void game_set_fog_override(uint8_t fogR, uint8_t fogG, uint8_t fogB, float fogNear, float fogFar, float blend) {
    fogOverrideActive = true;
    fogOverrideR = fogR;
    fogOverrideG = fogG;
    fogOverrideB = fogB;
    fogOverrideNear = fogNear;
    fogOverrideFar = fogFar;
    fogOverrideBlend = blend;
}

void game_clear_fog_override(void) {
    fogOverrideActive = false;
    bgLerpInitialized = false;
}

static const float AIM_GRACE_THRESHOLD = 0.15f;  // Stick magnitude threshold for "significant" input
static const float AIM_GRACE_DURATION = 0.1f;    // Grace period duration in seconds (100ms)

static const float COYOTE_TIME = 0.3f;
static const float JUMP_BUFFER_TIME = 0.25f; // was 0.13, bumped to cover input lag

// torso triple jump combo
static int jumpComboCount = 0;           // 0=first, 1=second, 2=third jump
static float jumpComboTimer = 0.0f;      // Grace period to continue combo after landing
static const float JUMP_COMBO_WINDOW = 0.5f;  // Seconds after landing to continue combo (if not buffering)
static bool lastJumpWasAimed = false;    // True if player aimed (moved stick) on last jump - required for combo
static T3DAnim* currentLaunchAnim = NULL; // Currently active launch animation (single/double/triple)
static const float JUMP_COMBO_CHARGE_MULT_1 = 1.0f;   // First jump: normal charge rate
static const float JUMP_COMBO_CHARGE_MULT_2 = 1.5f;   // Second jump: 1.5x charge rate
static const float JUMP_COMBO_CHARGE_MULT_3 = 2.0f;   // Third jump: 2x charge rate
static const float JUMP_COMBO_POWER_MULT_1 = 1.0f;    // First jump: normal velocity
static const float JUMP_COMBO_POWER_MULT_2 = 1.3f;    // Second jump: 1.3x velocity
static const float JUMP_COMBO_POWER_MULT_3 = 1.6f;    // Third jump: 1.6x velocity
// how far into each jump anim we go before freezing it mid-air
static const float JUMP_ANIM_PROGRESS_1 = 0.5f;       // First jump: pause at 50% (simple hop)
static const float JUMP_ANIM_PROGRESS_2 = 0.95f;      // Second jump: pause at 95% (barrel roll)
static const float JUMP_ANIM_PROGRESS_3 = 0.95f;      // Third jump: pause at 95% (backflip)

// cached so we don't re-attach every frame (attach is expensive)
static T3DAnim* currentlyAttachedAnim = NULL;

static inline bool anim_is_safe_to_attach(T3DAnim* anim, T3DSkeleton* skel) {
    if (!anim || !anim->animRef || !skel) return false;

    uint16_t totalChannels = anim->animRef->channelsQuat + anim->animRef->channelsScalar;
    uint16_t boneCount = skel->skeletonRef->boneCount;

    for (uint16_t i = 0; i < totalChannels; i++) {
        uint16_t targetIdx = anim->animRef->channelMappings[i].targetIdx;
        if (targetIdx >= boneCount && targetIdx != 0xFFFF) {
            debugf("ANIM INVALID: channel %d targets bone %d but skeleton has %d bones\n",
                   i, targetIdx, boneCount);
            return false;
        }
        if (targetIdx == 255 || targetIdx == 0xFFFF) {
            // 255 is the "unmapped" sentinel, but it crashes t3d so treat it as invalid
            debugf("ANIM INVALID: channel %d has sentinel target %d\n", i, targetIdx);
            return false;
        }
    }
    return true;
}

// true if the anim was attached with valid targets
static inline bool anim_is_safe_to_update(T3DAnim* anim) {
    if (!anim || !anim->animRef) return false;
    uint16_t quatChannels = anim->animRef->channelsQuat;
    uint16_t scalarChannels = anim->animRef->channelsScalar;
    // has channels but no targets -> never attached
    if (quatChannels > 0 && !anim->targetsQuat) return false;
    if (scalarChannels > 0 && !anim->targetsScalar) return false;
    return true;
}

// attaching is expensive, skip if it's already attached
static inline void attach_anim_if_different(T3DAnim* anim, T3DSkeleton* skel) {
    bool isLaunchAnim = (anim == &torsoAnimJumpLaunch || anim == &torsoAnimJumpDouble || anim == &torsoAnimJumpTriple);
    if (isLaunchAnim) {
        const char* animName = (anim == &torsoAnimJumpLaunch) ? "launch" :
                               (anim == &torsoAnimJumpDouble) ? "DOUBLE" : "TRIPLE";
        debugf("ATTACH: %s - current=%p new=%p same=%d\n", animName, currentlyAttachedAnim, anim, currentlyAttachedAnim == anim);
    }

    if (currentlyAttachedAnim != anim) {
        if (!anim || !anim->animRef || !skel) {
            if (isLaunchAnim) debugf("  -> SKIP: null check failed (anim=%p animRef=%p skel=%p)\n", anim, anim ? anim->animRef : NULL, skel);
            return;
        }
        // catches "Unknown animation target N" asserts before they happen
        uint16_t skelBoneCount = skel->skeletonRef ? skel->skeletonRef->boneCount : 0;
        uint16_t totalChannels = anim->animRef->channelsQuat + anim->animRef->channelsScalar;
        for (uint16_t i = 0; i < totalChannels; i++) {
            uint16_t targetIdx = anim->animRef->channelMappings[i].targetIdx;
            if (targetIdx >= skelBoneCount && targetIdx < 255) {
                debugf("WARN: Anim target %d exceeds skeleton bones %d - skipping attach\n",
                       targetIdx, skelBoneCount);
                return;
            }
        }
        t3d_anim_attach(anim, skel);
        currentlyAttachedAnim = anim;
        if (isLaunchAnim) debugf("  -> ATTACHED OK\n");
    } else {
        if (isLaunchAnim) debugf("  -> SKIP: same animation already attached\n");
    }
}

#define INVINCIBILITY_DURATION 1.5f       // Seconds of invincibility after damage
#define INVINCIBILITY_FLASH_RATE 4        // Flash every N frames (lower = faster)

#define IRIS_PAUSE_RADIUS 25.0f         // Radius at which to pause
#define IRIS_PAUSE_DURATION 0.33f       // How long to hold the small circle (seconds)

static bool isTransitioning = false;
static float transitionTimer = 0.0f;
static int targetTransitionLevel = 0;
static int targetTransitionSpawn = 0;
static bool celebrateReturnToMenu = false;  // User chose "Return to Menu" on level complete

// pre-transition (immediate transitions with the Psyops logo)
static bool isPreTransitioning = false;
static float preTransitionTimer = 0.0f;
static int preTransitionTargetLevel = 0;
static int preTransitionTargetSpawn = 0;
#define PRE_TRANSITION_WAIT_TIME 2.0f      // Wait/fade to black before whistle
#define PRE_TRANSITION_THUD_TIME 1.5f      // Time after whistle to play crash thud
#define PRE_TRANSITION_LOGO_DELAY 0.5f     // Delay after thud before showing logo
#define PRE_TRANSITION_LOGO_TIME 1.5f      // How long to show game logo
static wav64_t sfxSlideWhistle;
static wav64_t sfxMetallicThud;
static bool preTransitionSoundsLoaded = false;
static sprite_t* preTransitionLogo = NULL;  // Game logo sprite

// Level complete: fireworks + overlay, then iris out

typedef enum {
    CELEBRATE_INACTIVE,
    CELEBRATE_FIREWORKS,      // Fireworks playing, gameplay paused
    CELEBRATE_UI_SHOWING,     // UI overlay visible, waiting for A press
    CELEBRATE_DONE,           // A was pressed, ready for iris transition
    CELEBRATE_CS2_SLIDESHOW   // Playing CS2 slideshow (after level 3 completion)
} CelebratePhase;

#define MAX_CELEBRATE_FIREWORKS 6
#define MAX_CELEBRATE_SPARKS 48
#define CELEBRATE_FIREWORK_INTERVAL 0.35f
#define CELEBRATE_FIREWORK_DURATION 2.5f  // How long fireworks play before UI appears

typedef struct {
    float x, y, z;           // World position
    float velY;              // Upward velocity
    bool active;
    bool exploded;
    uint8_t colorIdx;        // Color index (0-6)
} CelebrateFirework;

typedef struct {
    float x, y, z;
    float velX, velY, velZ;
    float life;
    float maxLife;
    uint8_t colorIdx;
    bool active;
} CelebrateSpark;

static CelebratePhase celebratePhase = CELEBRATE_INACTIVE;
static float celebrateTimer = 0.0f;
static float celebrateFireworkSpawnTimer = 0.0f;
static float celebrateWorldX = 0.0f;   // World position where celebration happens
static float celebrateWorldY = 0.0f;
static float celebrateWorldZ = 0.0f;
static CelebrateFirework celebrateFireworks[MAX_CELEBRATE_FIREWORKS];
static CelebrateSpark celebrateSparks[MAX_CELEBRATE_SPARKS];
static int celebrateBlinkTimer = 0;
static uint32_t celebrateRng = 54321;

static const color_t CELEBRATE_COLORS[] = {
    {0xFF, 0x44, 0x44, 0xFF},  // Red
    {0x44, 0xFF, 0x44, 0xFF},  // Green
    {0x44, 0x88, 0xFF, 0xFF},  // Blue
    {0xFF, 0xFF, 0x44, 0xFF},  // Yellow
    {0xFF, 0x44, 0xFF, 0xFF},  // Magenta
    {0x44, 0xFF, 0xFF, 0xFF},  // Cyan
    {0xFF, 0x88, 0x44, 0xFF},  // Orange
};
#define NUM_CELEBRATE_COLORS 7

static uint32_t celebrate_rand(void) {
    celebrateRng = celebrateRng * 1103515245 + 12345;
    return (celebrateRng >> 16) & 0x7FFF;
}

static float celebrate_randf(void) {
    return (float)celebrate_rand() / 32767.0f;
}

static char celebrateRank = 'D';

// Rank:
//   S: no deaths, all bolts, under the time limit
//   A: no deaths, or all bolts and fast
//   B: few deaths, decent completion
//   C: finished with some struggle
//   D: finished
static char calculate_level_rank(int deaths, int boltsCollected, int totalBolts, float time) {
    bool allBolts = (boltsCollected == totalBolts);
    float boltRatio = totalBolts > 0 ? (float)boltsCollected / (float)totalBolts : 1.0f;

    if (deaths == 0 && allBolts && time < 300.0f) {
        return 'S';
    }

    if ((deaths == 0 && boltRatio >= 0.75f) ||
        (allBolts && deaths <= 1 && time < 420.0f)) {
        return 'A';
    }

    if ((deaths <= 2 && boltRatio >= 0.5f) || (deaths == 0)) {
        return 'B';
    }

    if (deaths <= 5 && boltRatio >= 0.25f) {
        return 'C';
    }

    return 'D';
}

// level stats for the complete screen
static int levelDeaths = 0;           // Deaths in current level attempt
static float levelTime = 0.0f;        // Time spent in current level
static int levelBoltsCollected = 0;   // Bolts collected in this level

// set when watching a replay from the menu
bool g_replayMode = false;

// virtual input fed from replay data
static uint16_t g_replayButtonsHeld = 0;      // Current frame's held buttons
static uint16_t g_replayButtonsPrev = 0;      // Previous frame's buttons (for pressed detection)
static int8_t g_replayStickX = 0;
static int8_t g_replayStickY = 0;

// must match controls.c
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

// tutorial state, declared up here because the input helpers need it
static bool tutorialActive = false;
static bool tutorialJustDismissed = false; // Block input for rest of frame after dismissal
static int tutorialBodyPart = -1;        // Which body part tutorial (1=torso, 2=arms, 3=fullbody)
static int tutorialPage = 0;             // Current page of multi-page tutorial
static int tutorialPageCount = 1;        // Total pages for current tutorial

// these input helpers return replay/demo input when playing back
static joypad_buttons_t get_game_buttons_held(void) {
    joypad_buttons_t btns = {0};
    // eat input while the tutorial is up and for the frame after it closes
    if (tutorialActive || tutorialJustDismissed) {
        return btns;
    }
    if ((g_replayMode && replay_is_playing()) || (g_demoMode && demo_is_playing())) {
        btns.a = (g_replayButtonsHeld & REPLAY_BTN_A) != 0;
        btns.b = (g_replayButtonsHeld & REPLAY_BTN_B) != 0;
        btns.z = (g_replayButtonsHeld & REPLAY_BTN_Z) != 0;
        btns.start = (g_replayButtonsHeld & REPLAY_BTN_START) != 0;
        btns.d_up = (g_replayButtonsHeld & REPLAY_BTN_DU) != 0;
        btns.d_down = (g_replayButtonsHeld & REPLAY_BTN_DD) != 0;
        btns.d_left = (g_replayButtonsHeld & REPLAY_BTN_DL) != 0;
        btns.d_right = (g_replayButtonsHeld & REPLAY_BTN_DR) != 0;
        btns.l = (g_replayButtonsHeld & REPLAY_BTN_L) != 0;
        btns.r = (g_replayButtonsHeld & REPLAY_BTN_R) != 0;
        btns.c_up = (g_replayButtonsHeld & REPLAY_BTN_CU) != 0;
        btns.c_down = (g_replayButtonsHeld & REPLAY_BTN_CD) != 0;
        btns.c_left = (g_replayButtonsHeld & REPLAY_BTN_CL) != 0;
        btns.c_right = (g_replayButtonsHeld & REPLAY_BTN_CR) != 0;
    } else {
        btns = joypad_get_buttons_held(JOYPAD_PORT_1);
    }
    return btns;
}

static joypad_buttons_t get_game_buttons_pressed(void) {
    joypad_buttons_t btns = {0};
    if (tutorialActive || tutorialJustDismissed) {
        return btns;
    }
    if ((g_replayMode && replay_is_playing()) || (g_demoMode && demo_is_playing())) {
        uint16_t pressed = g_replayButtonsHeld & ~g_replayButtonsPrev;
        btns.a = (pressed & REPLAY_BTN_A) != 0;
        btns.b = (pressed & REPLAY_BTN_B) != 0;
        btns.z = (pressed & REPLAY_BTN_Z) != 0;
        btns.start = (pressed & REPLAY_BTN_START) != 0;
        btns.d_up = (pressed & REPLAY_BTN_DU) != 0;
        btns.d_down = (pressed & REPLAY_BTN_DD) != 0;
        btns.d_left = (pressed & REPLAY_BTN_DL) != 0;
        btns.d_right = (pressed & REPLAY_BTN_DR) != 0;
        btns.l = (pressed & REPLAY_BTN_L) != 0;
        btns.r = (pressed & REPLAY_BTN_R) != 0;
        btns.c_up = (pressed & REPLAY_BTN_CU) != 0;
        btns.c_down = (pressed & REPLAY_BTN_CD) != 0;
        btns.c_left = (pressed & REPLAY_BTN_CL) != 0;
        btns.c_right = (pressed & REPLAY_BTN_CR) != 0;
    } else {
        btns = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    }
    return btns;
}

static joypad_inputs_t get_game_inputs(void) {
    joypad_inputs_t inputs = {0};
    if ((g_replayMode && replay_is_playing()) || (g_demoMode && demo_is_playing())) {
        inputs.stick_x = g_replayStickX;
        inputs.stick_y = g_replayStickY;
    } else {
        inputs = joypad_get_inputs(JOYPAD_PORT_1);
    }
    return inputs;
}

static OptionPrompt pauseMenu;
static OptionPrompt optionsMenu;  // Submenu for options
static bool isPaused = false;
static bool pauseMenuInitialized = false;
static bool optionsMenuInitialized = false;
static bool isInOptionsMenu = false;  // True when options submenu is open
static bool isQuittingToMenu = false;  // Iris out then go to menu

// dialogue for interact triggers
static DialogueBox dialogueBox;
static DialogueScript activeScript;
static bool scriptRunning = false;
static DecoInstance* activeInteractTrigger = NULL;  // Currently interacting trigger

// level name banner
static LevelBanner levelBanner;

// Controls tutorial, shown the first time you play each body part

static const char* TUTORIAL_TORSO_PAGES[] = {
    "TORSO CONTROLS\n\n"
    "Hold A to charge jump.\n"
    "Release for single, double,\n"
    "or triple jump (shown by\n"
    "different arc colors).\n\n"
    "Tap A for a quick hop."
};
#define TUTORIAL_TORSO_PAGE_COUNT 1

static const char* TUTORIAL_ARMS_PAGES[] = {
    "ARMS CONTROLS\n\n"
    "A - Jump\n"
    "B - Spin Attack\n\n"
    "Spin in the air to\n"
    "'hover' short distances!",

    "ARMS CONTROLS (2/2)\n\n"
    "Wall Jump: Jump into a\n"
    "wall, then press A again\n"
    "to bounce off!"
};
#define TUTORIAL_ARMS_PAGE_COUNT 2

static const char* TUTORIAL_FULLBODY_PAGES[] = {
    "FULL BODY CONTROLS\n\n"
    "A - Jump\n"
    "Z - Crouch\n"
    "B - Spin Attack\n"
    "Z + C-Left - Kick Attack",

    "FULL BODY (2/2)\n\n"
    "Running + Z + A = Long Jump\n"
    "Standing + Z + A = Hover Jump"
};
#define TUTORIAL_FULLBODY_PAGE_COUNT 2

static void tutorial_check_and_show(int levelId, int bodyPart) {
    debugf("Tutorial check: levelId=%d, bodyPart=%d, demoMode=%d\n", levelId, bodyPart, g_demoMode);

    if (g_demoMode) return;

    // torso: level 2 (index 1)
    if (levelId == 1 && bodyPart == 1) {
        debugf("Tutorial: Torso level detected, seen=%d\n", save_has_seen_tutorial_torso());
        if (!save_has_seen_tutorial_torso()) {
            tutorialActive = true;
            tutorialBodyPart = 1;
            tutorialPage = 0;
            tutorialPageCount = TUTORIAL_TORSO_PAGE_COUNT;
            debugf("Tutorial: Showing Torso controls tutorial (%d pages)\n", tutorialPageCount);
            return;
        }
    }

    // arms: level 4 (index 3)
    if (levelId == 3 && bodyPart == 2) {
        debugf("Tutorial: Arms level detected, seen=%d\n", save_has_seen_tutorial_arms());
        if (!save_has_seen_tutorial_arms()) {
            tutorialActive = true;
            tutorialBodyPart = 2;
            tutorialPage = 0;
            tutorialPageCount = TUTORIAL_ARMS_PAGE_COUNT;
            debugf("Tutorial: Showing Arms controls tutorial (%d pages)\n", tutorialPageCount);
            return;
        }
    }

    // fullbody: level 6 (index 5)
    if (levelId == 5 && bodyPart == 3) {
        debugf("Tutorial: Fullbody level detected, seen=%d\n", save_has_seen_tutorial_fullbody());
        if (!save_has_seen_tutorial_fullbody()) {
            tutorialActive = true;
            tutorialBodyPart = 3;
            tutorialPage = 0;
            tutorialPageCount = TUTORIAL_FULLBODY_PAGE_COUNT;
            debugf("Tutorial: Showing Fullbody controls tutorial (%d pages)\n", tutorialPageCount);
            return;
        }
    }
}

// returns true while the tutorial is eating input
static bool tutorial_update(joypad_port_t port) {
    if (!tutorialActive) return false;

    joypad_buttons_t pressed = joypad_get_buttons_pressed(port);

    if (pressed.a) {
        ui_play_press_a_sound();

        if (tutorialPage < tutorialPageCount - 1) {
            tutorialPage++;
            debugf("Tutorial: Advanced to page %d/%d\n", tutorialPage + 1, tutorialPageCount);
            return true;
        }

        // last page: mark as seen and close
        switch (tutorialBodyPart) {
            case 1: save_mark_tutorial_torso_seen(); break;
            case 2: save_mark_tutorial_arms_seen(); break;
            case 3: save_mark_tutorial_fullbody_seen(); break;
        }
        tutorialActive = false;
        tutorialJustDismissed = true;  // Block input for rest of this frame
        tutorialBodyPart = -1;
        tutorialPage = 0;
        tutorialPageCount = 1;

        playerState.canMove = true;
        playerState.canJump = true;
        playerState.canRotate = true;

        debugf("Tutorial: Dismissed, controls enabled\n");
        return true;
    }

    return true; // eat input while the tutorial is up
}

static void tutorial_draw(void) {
    if (!tutorialActive) return;

    const char* text = NULL;
    switch (tutorialBodyPart) {
        case 1: text = TUTORIAL_TORSO_PAGES[tutorialPage]; break;
        case 2: text = TUTORIAL_ARMS_PAGES[tutorialPage]; break;
        case 3: text = TUTORIAL_FULLBODY_PAGES[tutorialPage]; break;
        default: return;
    }

    int boxWidth = 230;
    int boxHeight = 145;
    int boxX = (SCREEN_WIDTH - boxWidth) / 2;
    int boxY = (SCREEN_HEIGHT - boxHeight) / 2;
    int padding = 14;
    int lineHeight = 12;

    ui_draw_box(boxX, boxY, boxWidth, boxHeight, UI_COLOR_BG, UI_COLOR_BORDER);

    rdpq_sync_pipe();
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(UI_COLOR_TEXT);

    int textX = boxX + padding;
    int textY = boxY + padding + 8;
    int maxWidth = boxWidth - padding * 2;

    ui_draw_text_wrapped(text, (int)strlen(text), textX, textY, maxWidth, lineHeight);

    // blinking A icon, bottom right
    static int blinkTimer = 0;
    blinkTimer++;
    if (blinkTimer >= 40) blinkTimer = 0;

    if (blinkTimer < 20) {
        int indicatorX = boxX + boxWidth - 30;
        int indicatorY = boxY + boxHeight - 18;
        rdpq_text_printf(NULL, 2, indicatorX, indicatorY, "a");  // A button icon
    }
}

// Countdown (3-2-1-GO). Multiplayer only, stubbed out for single player.
#define COUNTDOWN_TIME_PER_NUMBER 0.8f  // Time each number stays on screen
#define COUNTDOWN_GO_TIME 0.6f          // Time "GO!" stays on screen

typedef enum {
    COUNTDOWN_INACTIVE,
    COUNTDOWN_3,
    COUNTDOWN_2,
    COUNTDOWN_1,
    COUNTDOWN_GO,
    COUNTDOWN_DONE
} CountdownState;

static CountdownState countdownState = COUNTDOWN_INACTIVE;
static float countdownTimer = 0.0f;     // Time in current state
static float countdownScale = 1.0f;     // Current scale for bounce effect
static float countdownAlpha = 1.0f;     // Fade out alpha
static bool countdownPending = false;   // Waiting for iris to finish before starting

static void countdown_start(void) {
    return;
}

static bool countdown_is_active(void) {
    return false;
}

static float countdown_ease_out_elastic(float t) {
    if (t == 0.0f) return 0.0f;
    if (t == 1.0f) return 1.0f;
    float p = 0.3f;
    return powf(2.0f, -10.0f * t) * sinf((t - p / 4.0f) * (2.0f * 3.14159f) / p) + 1.0f;
}

static void countdown_update(float deltaTime, bool paused, bool respawning, bool irisOn) {
    return;

    if (countdownPending) {
        if (!respawning && !irisOn) {
            countdownPending = false;
            countdown_start();
        }
        return;
    }

    if (countdownState == COUNTDOWN_INACTIVE || countdownState == COUNTDOWN_DONE) {
        return;
    }

    countdownTimer += deltaTime;

    float stateTime = (countdownState == COUNTDOWN_GO) ? COUNTDOWN_GO_TIME : COUNTDOWN_TIME_PER_NUMBER;
    float progress = countdownTimer / stateTime;

    if (progress < 0.4f) {
        // elastic pop-in for the first 40%
        float popProgress = progress / 0.4f;
        countdownScale = countdown_ease_out_elastic(popProgress) * 1.5f;
        countdownAlpha = 1.0f;
    } else if (progress < 0.7f) {
        countdownScale = 1.5f;
        countdownAlpha = 1.0f;
    } else {
        // shrink + fade over the last 30%
        float fadeProgress = (progress - 0.7f) / 0.3f;
        countdownScale = 1.5f * (1.0f - fadeProgress * 0.5f);
        countdownAlpha = 1.0f - fadeProgress;
    }

    if (countdownTimer >= stateTime) {
        countdownTimer = 0.0f;
        switch (countdownState) {
            case COUNTDOWN_3:
                countdownState = COUNTDOWN_2;
                break;
            case COUNTDOWN_2:
                countdownState = COUNTDOWN_1;
                break;
            case COUNTDOWN_1:
                countdownState = COUNTDOWN_GO;
                break;
            case COUNTDOWN_GO:
                countdownState = COUNTDOWN_DONE;
                for (int i = 0; i < 4; i++) {
                    if (countdownSprites[i]) {
                        sprite_free(countdownSprites[i]);
                        countdownSprites[i] = NULL;
                    }
                }
                break;
            default:
                break;
        }
    }
}

static void countdown_draw(void) {
    return;

    if (countdownSprites[0] == NULL) {
        countdownSprites[0] = sprite_load("rom:/Three.sprite");
        countdownSprites[1] = sprite_load("rom:/Two.sprite");
        countdownSprites[2] = sprite_load("rom:/One.sprite");
        countdownSprites[3] = sprite_load("rom:/Go.sprite");
    }

    sprite_t* sprite = NULL;
    float baseScale = 4.0f;  // Base scale for 16x16 sprites to look good
    int spriteWidth = 16;
    int spriteHeight = 16;

    switch (countdownState) {
        case COUNTDOWN_3:
            sprite = countdownSprites[0];
            break;
        case COUNTDOWN_2:
            sprite = countdownSprites[1];
            break;
        case COUNTDOWN_1:
            sprite = countdownSprites[2];
            break;
        case COUNTDOWN_GO:
            sprite = countdownSprites[3];
            spriteWidth = 32;  // Go is 32x16
            baseScale = 2.0f;  // Scale Go at 2x so it appears same height as others
            break;
        default:
            return;
    }

    if (!sprite) return;

    int centerX = 160;
    int centerY = 120;

    float wobble = sinf(countdownTimer * 20.0f) * 0.03f * countdownScale;
    float displayScale = (countdownScale + wobble) * baseScale;

    float scaledWidth = spriteWidth * displayScale;
    float scaledHeight = spriteHeight * displayScale;
    int spriteX = centerX - (int)(scaledWidth / 2.0f);
    int spriteY = centerY - (int)(scaledHeight / 2.0f);

    rdpq_set_mode_standard();
    rdpq_mode_alphacompare(1);

    rdpq_sprite_blit(sprite, spriteX, spriteY, &(rdpq_blitparms_t){
        .scale_x = displayScale,
        .scale_y = displayScale
    });
}

// Screen shake / hit flash
static float shakeIntensity = 0.0f;   // Current shake strength (decays over time)
static float shakeOffsetX = 0.0f;     // Current frame's X offset
static float shakeOffsetY = 0.0f;     // Current frame's Y offset
static float hitFlashTimer = 0.0f;    // Time remaining for hit flash (0 = no flash)
static float boltFlashTimer = 0.0f;   // Time remaining for bolt collect flash (white)
static float hitstopTimer = 0.0f;     // Time remaining for hitstop freeze frame (0 = no freeze)

static inline void trigger_screen_shake(float intensity) {
    if (intensity > shakeIntensity) {
        shakeIntensity = intensity;
    }
}

static inline void trigger_hit_flash(float duration) {
    hitFlashTimer = duration;
}

static inline void trigger_bolt_flash(void) {
    boltFlashTimer = 0.1f;  // Brief white flash
}

static inline void trigger_hitstop(float duration) {
    hitstopTimer = duration;
}

// for mapData.h (enemy kills)
void game_trigger_hitstop(float duration) {
    trigger_hitstop(duration);
}

static inline void update_screen_shake(float deltaTime) {
    if (shakeIntensity > 0.1f) {
        shakeOffsetX = ((rand() % 200) - 100) / 100.0f * shakeIntensity;
        shakeOffsetY = ((rand() % 200) - 100) / 100.0f * shakeIntensity;
        shakeIntensity *= 0.85f;
    } else {
        shakeIntensity = 0.0f;
        shakeOffsetX = 0.0f;
        shakeOffsetY = 0.0f;
    }

    if (hitFlashTimer > 0.0f) {
        hitFlashTimer -= deltaTime;
        if (hitFlashTimer < 0.0f) hitFlashTimer = 0.0f;
    }

    if (boltFlashTimer > 0.0f) {
        boltFlashTimer -= deltaTime;
        if (boltFlashTimer < 0.0f) boltFlashTimer = 0.0f;
    }
}

// Particles (no collision)
#define MAX_PARTICLES 24

typedef struct {
    float x, y, z;           // World position
    float velX, velY, velZ;  // Velocity
    float life;              // Remaining lifetime (0 = dead)
    float maxLife;           // Initial lifetime (for fade calc)
    uint8_t r, g, b;
    float size;              // Particle size
    bool active;
} Particle;

static Particle g_particles[MAX_PARTICLES];

// death decals: ground splats left by dead slimes
#define MAX_DEATH_DECALS 8
typedef struct {
    float x, y, z;
    float scale;
    float alpha;
    bool active;
    bool isLava;  // True for lava slime (orange), false for regular slime (dark)
} DeathDecal;
static DeathDecal g_deathDecals[MAX_DEATH_DECALS];

static inline void spawn_death_decal(float x, float y, float z, float scale, bool isLava) {
    // reuse an inactive slot, otherwise the most faded one
    int slot = 0;
    float lowestAlpha = 999.0f;
    for (int i = 0; i < MAX_DEATH_DECALS; i++) {
        if (!g_deathDecals[i].active) {
            slot = i;
            break;
        }
        if (g_deathDecals[i].alpha < lowestAlpha) {
            lowestAlpha = g_deathDecals[i].alpha;
            slot = i;
        }
    }
    g_deathDecals[slot].x = x;
    g_deathDecals[slot].y = y;
    g_deathDecals[slot].z = z;
    g_deathDecals[slot].scale = scale;
    g_deathDecals[slot].alpha = 1.0f;
    g_deathDecals[slot].active = true;
    g_deathDecals[slot].isLava = isLava;
}

static inline void update_death_decals(float deltaTime) {
    for (int i = 0; i < MAX_DEATH_DECALS; i++) {
        if (g_deathDecals[i].active) {
            g_deathDecals[i].alpha -= deltaTime * 0.3f;  // Fade over ~3 seconds
            if (g_deathDecals[i].alpha <= 0.0f) {
                g_deathDecals[i].active = false;
            }
        }
    }
}

// impact stars: orbit the head after damage / hard landings
#define IMPACT_STAR_COUNT 4
#define IMPACT_STAR_RADIUS 12.0f   // Orbit radius around head
#define IMPACT_STAR_HEIGHT 25.0f   // Height above player base
#define IMPACT_STAR_DURATION 2.0f  // How long stars show

static float g_impactStarsTimer = 0.0f;  // Time remaining for stars
static float g_impactStarsAngle = 0.0f;  // Rotation angle for orbit

static inline void spawn_impact_stars(void) {
    g_impactStarsTimer = IMPACT_STAR_DURATION;
    g_impactStarsAngle = 0.0f;
}

static inline void update_impact_stars(float deltaTime) {
    if (g_impactStarsTimer > 0.0f) {
        g_impactStarsTimer -= deltaTime;
        g_impactStarsAngle += 5.0f * deltaTime;
    }
}

static inline void init_particles(void) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        g_particles[i].active = false;
        g_particles[i].life = 0.0f;
    }
    for (int i = 0; i < MAX_DEATH_DECALS; i++) {
        g_deathDecals[i].active = false;
    }
}

// slime splash
static inline void spawn_splash_particles(float x, float y, float z, int count,
                                          uint8_t r, uint8_t g, uint8_t b) {
    int spawned = 0;
    for (int i = 0; i < MAX_PARTICLES && spawned < count; i++) {
        if (!g_particles[i].active) {
            Particle* p = &g_particles[i];
            p->active = true;
            p->x = x;
            p->y = y + 2.0f;
            p->z = z;

            float angle = (float)(rand() % 628) / 100.0f;
            float speed = 1.5f + (float)(rand() % 100) / 50.0f;
            p->velX = cosf(angle) * speed;
            p->velZ = sinf(angle) * speed;
            p->velY = 3.0f + (float)(rand() % 100) / 50.0f;

            p->maxLife = 1.0f + (float)(rand() % 30) / 100.0f;
            p->life = p->maxLife;
            p->r = r;
            p->g = g;
            p->b = b;
            p->size = 2.0f + (float)(rand() % 15) / 10.0f;
            spawned++;
        }
    }
}

// landing dust
static inline void spawn_dust_particles(float x, float y, float z, int count) {
    int spawned = 0;
    for (int i = 0; i < MAX_PARTICLES && spawned < count; i++) {
        if (!g_particles[i].active) {
            Particle* p = &g_particles[i];
            p->active = true;
            p->x = x + ((rand() % 20) - 10);  // Slight random offset
            p->y = y + 3.0f;
            p->z = z + ((rand() % 20) - 10);

            float angle = (float)(rand() % 628) / 100.0f;
            float speed = 0.3f + (float)(rand() % 50) / 100.0f;
            p->velX = cosf(angle) * speed;
            p->velZ = sinf(angle) * speed;
            p->velY = 0.8f + (float)(rand() % 50) / 100.0f;  // Gentle upward

            p->maxLife = 0.25f + (float)(rand() % 15) / 100.0f;
            p->life = p->maxLife;
            p->r = 140 + (rand() % 30);
            p->g = 120 + (rand() % 30);
            p->b = 100 + (rand() % 30);
            p->size = 4.0f + (float)(rand() % 30) / 10.0f;  // Big puffs
            spawned++;
        }
    }
}

// oil splatter for slime hits
static inline void spawn_oil_particles(float x, float y, float z, int count) {
    int spawned = 0;
    for (int i = 0; i < MAX_PARTICLES && spawned < count; i++) {
        if (!g_particles[i].active) {
            Particle* p = &g_particles[i];
            p->active = true;
            p->x = x + ((rand() % 16) - 8);
            p->y = y + 5.0f;
            p->z = z + ((rand() % 16) - 8);

            float angle = (float)(rand() % 628) / 100.0f;
            float speed = 2.5f + (float)(rand() % 150) / 50.0f;
            p->velX = cosf(angle) * speed;
            p->velZ = sinf(angle) * speed;
            p->velY = 4.0f + (float)(rand() % 200) / 50.0f;

            p->maxLife = 0.6f + (float)(rand() % 30) / 100.0f;
            p->life = p->maxLife;
            p->r = 60 + (rand() % 40);
            p->g = 40 + (rand() % 30);
            p->b = 20 + (rand() % 20);
            p->size = 3.0f + (float)(rand() % 20) / 10.0f;
            spawned++;
        }
    }
}

// bolt pickup sparks: half radial starburst, half random scatter
static inline void spawn_spark_particles(float x, float y, float z, int count) {
    int spawned = 0;
    int starburstCount = count / 2;
    for (int i = 0; i < MAX_PARTICLES && spawned < starburstCount; i++) {
        if (!g_particles[i].active) {
            Particle* p = &g_particles[i];
            p->active = true;
            p->x = x;
            p->y = y;
            p->z = z;

            float angle = (float)spawned / (float)starburstCount * 6.283f;
            float speed = 5.0f + (float)(rand() % 100) / 50.0f;
            p->velX = cosf(angle) * speed;
            p->velZ = sinf(angle) * speed;
            p->velY = 3.0f + (float)(rand() % 100) / 50.0f;  // Upward arc

            p->maxLife = 0.5f + (float)(rand() % 20) / 100.0f;
            p->life = p->maxLife;
            p->r = 255;
            p->g = 230 + (rand() % 25);
            p->b = 100 + (rand() % 100);
            p->size = 2.0f + (float)(rand() % 15) / 10.0f;  // Slightly bigger
            spawned++;
        }
    }

    int scatterCount = count - starburstCount;
    int scattered = 0;
    for (int i = 0; i < MAX_PARTICLES && scattered < scatterCount; i++) {
        if (!g_particles[i].active) {
            Particle* p = &g_particles[i];
            p->active = true;
            p->x = x;
            p->y = y;
            p->z = z;

            float angle = (float)(rand() % 628) / 100.0f;
            float speed = 2.0f + (float)(rand() % 150) / 50.0f;
            p->velX = cosf(angle) * speed;
            p->velZ = sinf(angle) * speed;
            p->velY = 2.0f + (float)(rand() % 200) / 50.0f;

            p->maxLife = 0.4f + (float)(rand() % 20) / 100.0f;
            p->life = p->maxLife;
            p->r = 255;
            p->g = 200 + (rand() % 55);
            p->b = 50 + (rand() % 100);
            p->size = 1.5f + (float)(rand() % 10) / 10.0f;
            scattered++;
        }
    }
}

// spin attack electricity
static inline void spawn_electric_particles(float x, float y, float z, int count) {
    int spawned = 0;
    for (int i = 0; i < MAX_PARTICLES && spawned < count; i++) {
        if (!g_particles[i].active) {
            Particle* p = &g_particles[i];
            p->active = true;

            float angle = (float)(rand() % 628) / 100.0f;
            float radius = 8.0f + (float)(rand() % 100) / 10.0f;  // 8-18 units from center
            p->x = x + cosf(angle) * radius;
            p->y = y + (float)(rand() % 200) / 10.0f;  // 0-20 units up
            p->z = z + sinf(angle) * radius;

            float zigzag = ((rand() % 2) * 2 - 1) * 3.0f;  // -3 or +3
            p->velX = ((float)(rand() % 100) / 50.0f - 1.0f) * 2.0f + zigzag;
            p->velZ = ((float)(rand() % 100) / 50.0f - 1.0f) * 2.0f - zigzag;
            p->velY = 1.0f + (float)(rand() % 100) / 50.0f;  // Small upward drift

            p->maxLife = 0.15f + (float)(rand() % 10) / 100.0f;  // Very short lived (0.15-0.25s)
            p->life = p->maxLife;

            int colorType = rand() % 3;
            if (colorType == 0) {
                p->r = 100 + (rand() % 50);
                p->g = 200 + (rand() % 55);
                p->b = 255;
            } else if (colorType == 1) {
                p->r = 230 + (rand() % 25);
                p->g = 240 + (rand() % 15);
                p->b = 255;
            } else {
                p->r = 80 + (rand() % 40);
                p->g = 150 + (rand() % 50);
                p->b = 255;
            }
            p->size = 1.0f + (float)(rand() % 10) / 10.0f;  // Small sparks
            spawned++;
        }
    }
}

// rail turret vapor trail, barely moves
static inline void spawn_trail_particles(float x, float y, float z, int count) {
    int spawned = 0;
    for (int i = 0; i < MAX_PARTICLES && spawned < count; i++) {
        if (!g_particles[i].active) {
            Particle* p = &g_particles[i];
            p->active = true;
            
            float offsetX = ((float)(rand() % 100) / 100.0f - 0.5f) * 2.0f;
            float offsetY = ((float)(rand() % 100) / 100.0f - 0.5f) * 2.0f;
            float offsetZ = ((float)(rand() % 100) / 100.0f - 0.5f) * 2.0f;
            p->x = x + offsetX;
            p->y = y + offsetY;
            p->z = z + offsetZ;
            
            p->velX = ((float)(rand() % 100) / 100.0f - 0.5f) * 0.5f;
            p->velY = 0.2f + (float)(rand() % 50) / 100.0f;  // Slight upward drift
            p->velZ = ((float)(rand() % 100) / 100.0f - 0.5f) * 0.5f;
            
            p->maxLife = 0.3f + (float)(rand() % 20) / 100.0f;  // Short lived (0.3-0.5s)
            p->life = p->maxLife;
            
            int colorType = rand() % 2;
            if (colorType == 0) {
                p->r = 240 + (rand() % 15);
                p->g = 245 + (rand() % 10);
                p->b = 255;
            } else {
                p->r = 180 + (rand() % 50);
                p->g = 220 + (rand() % 35);
                p->b = 255;
            }
            p->size = 1.5f + (float)(rand() % 10) / 10.0f;  // Small puffs
            spawned++;
        }
    }
}

static inline void update_particles(float deltaTime) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle* p = &g_particles[i];
        if (!p->active) continue;

        p->velY -= 0.4f;
        p->x += p->velX;
        p->y += p->velY;
        p->z += p->velZ;

        p->life -= deltaTime;

        if (p->life <= 0.0f) {
            p->active = false;
        }
    }
}

// Slope physics

#define GROUND_WALK_ACCEL 0.8f           // Acceleration per frame
#define GROUND_WALK_SPEED_CAP 6.0f       // Normal max walk speed
#define GROUND_RUN_SPEED_CAP 10.0f       // Absolute max speed
#define GROUND_FRICTION_NORMAL 0.50f     // Ground friction (lower = stops faster, tighter)
#define GROUND_FRICTION_SLIPPERY 0.85f   // Slippery surface friction
#define GROUND_FRICTION_VERY_SLIPPERY 0.92f  // Oil/ice friction

// Sliding accel scales continuously with steepness, no discrete slope buckets.

static inline float slope_get_steepness(float nx, float ny, float nz) {
    (void)ny;
    return sqrtf(nx * nx + nz * nz);
}

// steepness = horizontal length of the normal, downhillX/Z = normalized
// direction gravity pulls you
static void slope_apply_slide_physics(PlayerState* state, float downhillX, float downhillZ, float steepness) {
    float accel = state->onOilPuddle ? SLIDE_ACCEL_SLIPPERY : SLIDE_ACCEL;
    float friction = state->onOilPuddle ? SLIDE_FRICTION_SLIPPERY : SLIDE_FRICTION;

    // below this we're allowed to stop sliding
    const float GENTLE_THRESHOLD = 0.4f;

    // on gentle slopes fade gravity out so friction can win
    if (steepness > 0.01f) {
        float effectiveAccel = accel;
        if (steepness < GENTLE_THRESHOLD) {
            float t = steepness / GENTLE_THRESHOLD;
            effectiveAccel = accel * t * t;  // Quadratic falloff for smoother stop
        }
        state->slideVelX += effectiveAccel * steepness * downhillX;
        state->slideVelZ += effectiveAccel * steepness * downhillZ;
    }

    // friction ramps up toward flat-ground friction on gentle slopes
    float effectiveFriction = friction;
    if (steepness < GENTLE_THRESHOLD) {
        float t = steepness / GENTLE_THRESHOLD;
        effectiveFriction = SLIDE_FRICTION_FLAT + t * (friction - SLIDE_FRICTION_FLAT);
    }
    state->slideVelX *= effectiveFriction;
    state->slideVelZ *= effectiveFriction;

    float speed = sqrtf(state->slideVelX * state->slideVelX + state->slideVelZ * state->slideVelZ);
    if (speed > 1.0f) {
        state->slideYaw = atan2f(state->slideVelZ, state->slideVelX);
    }
}

// returns true when sliding should stop
static bool slope_update_sliding(PlayerState* state, float inputX, float inputZ, float downhillX, float downhillZ, float steepness) {
    float inputMag = sqrtf(inputX * inputX + inputZ * inputZ);
    float speed = sqrtf(state->slideVelX * state->slideVelX + state->slideVelZ * state->slideVelZ);

    if (inputMag > 0.1f && speed > 1.0f) {
        float steerFactor = inputMag * 0.05f;
        float oldVelX = state->slideVelX;
        float oldVelZ = state->slideVelZ;

        state->slideVelX += oldVelZ * inputX * steerFactor;
        state->slideVelZ -= oldVelX * inputZ * steerFactor;

        // keep speed after steering
        float newSpeed = sqrtf(state->slideVelX * state->slideVelX + state->slideVelZ * state->slideVelZ);
        if (newSpeed > 0.1f) {
            state->slideVelX = state->slideVelX * speed / newSpeed;
            state->slideVelZ = state->slideVelZ * speed / newSpeed;
        }
    }

    slope_apply_slide_physics(state, downhillX, downhillZ, steepness);

    speed = sqrtf(state->slideVelX * state->slideVelX + state->slideVelZ * state->slideVelZ);
    if (speed > SLIDE_MAX_SPEED) {
        float scale = SLIDE_MAX_SPEED / speed;
        state->slideVelX *= scale;
        state->slideVelZ *= scale;
        speed = SLIDE_MAX_SPEED;
    }

    // stop on gentle slopes once slow enough; steep slopes keep sliding.
    // 0.4 steepness is ~22 deg, same as GENTLE_THRESHOLD
    bool isGentleSlope = steepness < 0.4f;
    if (isGentleSlope && speed < SLIDE_STOP_THRESHOLD) {
        state->slideVelX = 0.0f;
        state->slideVelZ = 0.0f;
        return true;  // Stopped
    }

    return false;  // Still sliding
}

// returns target forward speed from input, adjusted for slope
__attribute__((unused))
static float slope_update_walking_speed(PlayerState* state, float inputMagnitude, float nx, float ny, float nz) {
    float forwardSpeed = sqrtf(state->velX * state->velX + state->velZ * state->velZ);

    float targetSpeed = inputMagnitude * GROUND_WALK_SPEED_CAP;

    float accel = GROUND_WALK_ACCEL - forwardSpeed / 43.0f;
    if (accel < 0.1f) accel = 0.1f;

    if (forwardSpeed < targetSpeed) {
        forwardSpeed += accel;
        if (forwardSpeed > targetSpeed) forwardSpeed = targetSpeed;
    } else if (forwardSpeed > targetSpeed) {
        forwardSpeed -= accel * 2.0f;  // Decel faster than accel
        if (forwardSpeed < targetSpeed) forwardSpeed = targetSpeed;
    }

    float steepness = slope_get_steepness(nx, ny, nz);
    if (steepness > 0.1f && forwardSpeed > 1.0f) {
        float moveDirX = sinf(state->playerAngle);
        float moveDirZ = cosf(state->playerAngle);

        // positive = uphill
        float uphillDot = (moveDirX * nx + moveDirZ * nz) / steepness;

        if (uphillDot > 0.0f) {
            float uphillPenalty = 1.0f - steepness * uphillDot * 0.7f;
            if (uphillPenalty < 0.3f) uphillPenalty = 0.3f;
            forwardSpeed *= uphillPenalty;
        } else {
            float downhillBoost = 1.0f - uphillDot * steepness * 0.3f;  // uphillDot is negative
            if (downhillBoost > 1.5f) downhillBoost = 1.5f;
            forwardSpeed *= downhillBoost;
        }
    }

    if (forwardSpeed > GROUND_RUN_SPEED_CAP) forwardSpeed = GROUND_RUN_SPEED_CAP;

    return forwardSpeed;
}

__attribute__((unused))
static void ground_apply_friction(PlayerState* state) {
    float friction;
    if (state->onOilPuddle) {
        friction = GROUND_FRICTION_VERY_SLIPPERY;
    } else {
        friction = GROUND_FRICTION_NORMAL;
    }

    state->velX *= friction;
    state->velZ *= friction;

    if (state->velX * state->velX + state->velZ * state->velZ < 0.5f) {
        state->velX = 0.0f;
        state->velZ = 0.0f;
    }
}

T3DViewport viewport;
T3DMat4FP* playerMatFP;
T3DMat4FP* roboMatFP;
T3DMat4FP* arcMatFP;  // Matrices for jump arc dots

int frameIdx = 0;
rspq_block_t *dplDraw = NULL;

T3DVec3 camPos = {{0, -71.0f, -120.0f}};

// previous positions, for render interpolation
static float prevCubeX = 0.0f;
static float prevCubeY = 100.0f;
static float prevCubeZ = 0.0f;
static float renderCubeX = 0.0f;  // Interpolated position for rendering
static float renderCubeY = 100.0f;
static float renderCubeZ = 0.0f;
static float frameLerpFactor = 0.5f;  // How much to blend (0.5 = halfway between frames)
#define FRAME_PACING_ENABLED 1  // Set to 0 to disable interpolation

// below the -500 death plane so falling off still kills you
float groundLevel = -600.0f;
float bestGroundY = -9999.0f;

static float debugCamX = 0.0f;
static float debugCamY = 100.0f;
static float debugCamZ = -120.0f;
static float debugCamYaw = 0.0f;
static float debugCamPitch = 0.0f;

static float savedCamZ = -120.0f;

static bool debugPlacementMode = false;
static DecoType debugDecoType = DECO_BARREL;
static float debugDecoX = 0.0f;
static float debugDecoY = 0.0f;
static float debugDecoZ = 0.0f;
static float debugDecoRotY = 0.0f;
static float debugDecoScaleX = 1.0f;
static float debugDecoScaleY = 1.0f;
static float debugDecoScaleZ = 1.0f;
static int debugTriggerCooldown = 0;

static bool patrolPlacementMode = false; // true while placing patrol route for a rat (or other future decorations)
static DecoType patrolDecoHolder; // holds whichever decoration is being placed while patrol route is being defined
static int patrolPointCount = 0; // number of patrol points placed for current decoration being placed
static T3DVec3* patrolPoints = NULL; // dynamic array of patrol points for current decoration being placed

// debug delete mode (raycast pick in camera mode)
static int debugHighlightedDecoIndex = -1;  // Index of decoration currently highlighted for deletion
static float debugDeleteCooldown = 0.0f;    // Cooldown to prevent accidental rapid deletion

static bool debugShowCollision = false;  // Toggle with D-Left in debug mode

bool reverseGravity = false;

// 1.0 = normal, 2.0 = giant, 0.5 = tiny
float g_playerScaleCheat = 1.0f;

// charge jump tuning, scaled for 30fps
static float chargeJumpMaxBase = 4.0f * FPS_SCALE_SQRT;
static float chargeJumpMaxMultiplier = 1.5f * FPS_SCALE_SQRT;
static float chargeJumpEarlyBase = 3.0f * FPS_SCALE_SQRT;
static float chargeJumpEarlyMultiplier = 2.0f * FPS_SCALE_SQRT;
static float maxChargeTime = 1.5f;

// quick tap hop
static float hopThreshold = 0.15f;                      // Time threshold for hop vs charge (seconds)
static float hopVelocityY = 3.0f * FPS_SCALE_SQRT;      // Small hop vertical velocity
float holdX = 0.0f;
float holdZ = 0.0f;

// demo_scene.c checks this before updating/drawing
bool is_game_scene_initialized(void) {
    return gameSceneInitialized;
}

static void init_lighting_state(LevelID level) {
    level_get_ambient_color(level, &lightingState.ambientR, &lightingState.ambientG, &lightingState.ambientB);
    level_get_directional_color(level, &lightingState.directionalR, &lightingState.directionalG, &lightingState.directionalB);

    // entity light starts out matching the map light
    lightingState.entityDirectR = lightingState.directionalR;
    lightingState.entityDirectG = lightingState.directionalG;
    lightingState.entityDirectB = lightingState.directionalB;

    level_get_light_direction(level, &lightingState.entityLightDirX,
                              &lightingState.entityLightDirY, &lightingState.entityLightDirZ);

    // no lerp at start
    lightingState.targetAmbientR = lightingState.ambientR;
    lightingState.targetAmbientG = lightingState.ambientG;
    lightingState.targetAmbientB = lightingState.ambientB;
    lightingState.targetDirectionalR = lightingState.directionalR;
    lightingState.targetDirectionalG = lightingState.directionalG;
    lightingState.targetDirectionalB = lightingState.directionalB;
    lightingState.targetEntityDirectR = lightingState.entityDirectR;
    lightingState.targetEntityDirectG = lightingState.entityDirectG;
    lightingState.targetEntityDirectB = lightingState.entityDirectB;
    lightingState.targetEntityDirX = lightingState.entityLightDirX;
    lightingState.targetEntityDirY = lightingState.entityLightDirY;
    lightingState.targetEntityDirZ = lightingState.entityLightDirZ;

    lightingState.hasCheckpointLighting = false;
    lightingState.isLerping = false;
    lightingState.lerpProgress = 1.0f;
}

// Called from checkpoints and DECO_LIGHT_TRIGGER. A 0 color means "leave it",
// 999.0f for direction means "leave it". The colors here are the entity light;
// the map light is fixed per level.
void game_trigger_lighting_change_ex(uint8_t ambientR, uint8_t ambientG, uint8_t ambientB,
                                      uint8_t entityDirectR, uint8_t entityDirectG, uint8_t entityDirectB,
                                      float entityDirX, float entityDirY, float entityDirZ) {
    bool hasAmbient = (ambientR != 0 || ambientG != 0 || ambientB != 0);
    bool hasEntityColor = (entityDirectR != 0 || entityDirectG != 0 || entityDirectB != 0);
    bool hasEntityDir = (entityDirX < 900.0f && entityDirY < 900.0f && entityDirZ < 900.0f);  // 999 means "no change"

    if (!hasAmbient && !hasEntityColor && !hasEntityDir) {
        return;  // No lighting change specified
    }

    lightingState.fromAmbientR = lightingState.ambientR;
    lightingState.fromAmbientG = lightingState.ambientG;
    lightingState.fromAmbientB = lightingState.ambientB;
    lightingState.fromEntityDirectR = lightingState.entityDirectR;
    lightingState.fromEntityDirectG = lightingState.entityDirectG;
    lightingState.fromEntityDirectB = lightingState.entityDirectB;
    lightingState.fromEntityDirX = lightingState.entityLightDirX;
    lightingState.fromEntityDirY = lightingState.entityLightDirY;
    lightingState.fromEntityDirZ = lightingState.entityLightDirZ;

    if (hasAmbient) {
        lightingState.targetAmbientR = ambientR;
        lightingState.targetAmbientG = ambientG;
        lightingState.targetAmbientB = ambientB;
    } else {
        lightingState.targetAmbientR = lightingState.ambientR;
        lightingState.targetAmbientG = lightingState.ambientG;
        lightingState.targetAmbientB = lightingState.ambientB;
    }
    if (hasEntityColor) {
        lightingState.targetEntityDirectR = entityDirectR;
        lightingState.targetEntityDirectG = entityDirectG;
        lightingState.targetEntityDirectB = entityDirectB;
    } else {
        lightingState.targetEntityDirectR = lightingState.entityDirectR;
        lightingState.targetEntityDirectG = lightingState.entityDirectG;
        lightingState.targetEntityDirectB = lightingState.entityDirectB;
    }
    if (hasEntityDir) {
        lightingState.targetEntityDirX = entityDirX;
        lightingState.targetEntityDirY = entityDirY;
        lightingState.targetEntityDirZ = entityDirZ;
    } else {
        lightingState.targetEntityDirX = lightingState.entityLightDirX;
        lightingState.targetEntityDirY = lightingState.entityLightDirY;
        lightingState.targetEntityDirZ = lightingState.entityLightDirZ;
    }

    // remember for respawn
    lightingState.checkpointAmbientR = lightingState.targetAmbientR;
    lightingState.checkpointAmbientG = lightingState.targetAmbientG;
    lightingState.checkpointAmbientB = lightingState.targetAmbientB;
    lightingState.checkpointEntityDirectR = lightingState.targetEntityDirectR;
    lightingState.checkpointEntityDirectG = lightingState.targetEntityDirectG;
    lightingState.checkpointEntityDirectB = lightingState.targetEntityDirectB;
    lightingState.checkpointEntityDirX = lightingState.targetEntityDirX;
    lightingState.checkpointEntityDirY = lightingState.targetEntityDirY;
    lightingState.checkpointEntityDirZ = lightingState.targetEntityDirZ;
    lightingState.hasCheckpointLighting = true;

    lightingState.isLerping = true;
    lightingState.lerpProgress = 0.0f;

    debugf("Entity lighting change: color(%d,%d,%d)->(%d,%d,%d) dir(%.1f,%.1f,%.1f)->(%.1f,%.1f,%.1f)\n",
           lightingState.fromEntityDirectR, lightingState.fromEntityDirectG, lightingState.fromEntityDirectB,
           lightingState.targetEntityDirectR, lightingState.targetEntityDirectG, lightingState.targetEntityDirectB,
           lightingState.fromEntityDirX, lightingState.fromEntityDirY, lightingState.fromEntityDirZ,
           lightingState.targetEntityDirX, lightingState.targetEntityDirY, lightingState.targetEntityDirZ);
}

// old checkpoint API, color only
void game_trigger_lighting_change(uint8_t ambientR, uint8_t ambientG, uint8_t ambientB,
                                   uint8_t directionalR, uint8_t directionalG, uint8_t directionalB) {
    game_trigger_lighting_change_ex(ambientR, ambientG, ambientB,
                                     directionalR, directionalG, directionalB,
                                     999.0f, 999.0f, 999.0f);  // 999 = no direction change
}

// light triggers use this to save/restore
void game_get_current_lighting(uint8_t* ambientR, uint8_t* ambientG, uint8_t* ambientB,
                                uint8_t* entityDirectR, uint8_t* entityDirectG, uint8_t* entityDirectB,
                                float* entityDirX, float* entityDirY, float* entityDirZ) {
    *ambientR = lightingState.ambientR;
    *ambientG = lightingState.ambientG;
    *ambientB = lightingState.ambientB;
    *entityDirectR = lightingState.entityDirectR;
    *entityDirectG = lightingState.entityDirectG;
    *entityDirectB = lightingState.entityDirectB;
    *entityDirX = lightingState.entityLightDirX;
    *entityDirY = lightingState.entityLightDirY;
    *entityDirZ = lightingState.entityLightDirZ;
}

// for distance-based blending, skips the lerp
void game_set_lighting_direct(uint8_t ambientR, uint8_t ambientG, uint8_t ambientB,
                               uint8_t entityDirectR, uint8_t entityDirectG, uint8_t entityDirectB,
                               float entityDirX, float entityDirY, float entityDirZ) {
    lightingState.ambientR = ambientR;
    lightingState.ambientG = ambientG;
    lightingState.ambientB = ambientB;
    lightingState.entityDirectR = entityDirectR;
    lightingState.entityDirectG = entityDirectG;
    lightingState.entityDirectB = entityDirectB;
    // 999 = leave direction alone
    if (entityDirX < 900.0f) lightingState.entityLightDirX = entityDirX;
    if (entityDirY < 900.0f) lightingState.entityLightDirY = entityDirY;
    if (entityDirZ < 900.0f) lightingState.entityLightDirZ = entityDirZ;
    // keep targets in sync or the lerp will fight us
    lightingState.targetAmbientR = ambientR;
    lightingState.targetAmbientG = ambientG;
    lightingState.targetAmbientB = ambientB;
    lightingState.targetEntityDirectR = entityDirectR;
    lightingState.targetEntityDirectG = entityDirectG;
    lightingState.targetEntityDirectB = entityDirectB;
    if (entityDirX < 900.0f) lightingState.targetEntityDirX = entityDirX;
    if (entityDirY < 900.0f) lightingState.targetEntityDirY = entityDirY;
    if (entityDirZ < 900.0f) lightingState.targetEntityDirZ = entityDirZ;
    lightingState.isLerping = false;
    lightingState.lerpProgress = 1.0f;
}

static void restore_checkpoint_lighting(void) {
    if (lightingState.hasCheckpointLighting) {
        // instant on respawn, no lerp
        lightingState.ambientR = lightingState.checkpointAmbientR;
        lightingState.ambientG = lightingState.checkpointAmbientG;
        lightingState.ambientB = lightingState.checkpointAmbientB;
        lightingState.entityDirectR = lightingState.checkpointEntityDirectR;
        lightingState.entityDirectG = lightingState.checkpointEntityDirectG;
        lightingState.entityDirectB = lightingState.checkpointEntityDirectB;
        lightingState.entityLightDirX = lightingState.checkpointEntityDirX;
        lightingState.entityLightDirY = lightingState.checkpointEntityDirY;
        lightingState.entityLightDirZ = lightingState.checkpointEntityDirZ;
        lightingState.targetAmbientR = lightingState.ambientR;
        lightingState.targetAmbientG = lightingState.ambientG;
        lightingState.targetAmbientB = lightingState.ambientB;
        lightingState.targetEntityDirectR = lightingState.entityDirectR;
        lightingState.targetEntityDirectG = lightingState.entityDirectG;
        lightingState.targetEntityDirectB = lightingState.entityDirectB;
        lightingState.targetEntityDirX = lightingState.entityLightDirX;
        lightingState.targetEntityDirY = lightingState.entityLightDirY;
        lightingState.targetEntityDirZ = lightingState.entityLightDirZ;
        lightingState.isLerping = false;
        lightingState.lerpProgress = 1.0f;
    }
}

static void update_lighting(float deltaTime) {
    if (!lightingState.isLerping) return;

    // 2.0 = half a second
    const float LIGHTING_LERP_SPEED = 2.0f;

    lightingState.lerpProgress += deltaTime * LIGHTING_LERP_SPEED;
    if (lightingState.lerpProgress >= 1.0f) {
        lightingState.lerpProgress = 1.0f;
        lightingState.isLerping = false;
        lightingState.ambientR = lightingState.targetAmbientR;
        lightingState.ambientG = lightingState.targetAmbientG;
        lightingState.ambientB = lightingState.targetAmbientB;
        lightingState.entityDirectR = lightingState.targetEntityDirectR;
        lightingState.entityDirectG = lightingState.targetEntityDirectG;
        lightingState.entityDirectB = lightingState.targetEntityDirectB;
        lightingState.entityLightDirX = lightingState.targetEntityDirX;
        lightingState.entityLightDirY = lightingState.targetEntityDirY;
        lightingState.entityLightDirZ = lightingState.targetEntityDirZ;
    } else {
        float t = lightingState.lerpProgress;
        float smooth = t * t * (3.0f - 2.0f * t);  // smoothstep

        lightingState.ambientR = (uint8_t)(lightingState.fromAmbientR +
            (lightingState.targetAmbientR - lightingState.fromAmbientR) * smooth);
        lightingState.ambientG = (uint8_t)(lightingState.fromAmbientG +
            (lightingState.targetAmbientG - lightingState.fromAmbientG) * smooth);
        lightingState.ambientB = (uint8_t)(lightingState.fromAmbientB +
            (lightingState.targetAmbientB - lightingState.fromAmbientB) * smooth);
        lightingState.entityDirectR = (uint8_t)(lightingState.fromEntityDirectR +
            (lightingState.targetEntityDirectR - lightingState.fromEntityDirectR) * smooth);
        lightingState.entityDirectG = (uint8_t)(lightingState.fromEntityDirectG +
            (lightingState.targetEntityDirectG - lightingState.fromEntityDirectG) * smooth);
        lightingState.entityDirectB = (uint8_t)(lightingState.fromEntityDirectB +
            (lightingState.targetEntityDirectB - lightingState.fromEntityDirectB) * smooth);
        lightingState.entityLightDirX = lightingState.fromEntityDirX +
            (lightingState.targetEntityDirX - lightingState.fromEntityDirX) * smooth;
        lightingState.entityLightDirY = lightingState.fromEntityDirY +
            (lightingState.targetEntityDirY - lightingState.fromEntityDirY) * smooth;
        lightingState.entityLightDirZ = lightingState.fromEntityDirZ +
            (lightingState.targetEntityDirZ - lightingState.fromEntityDirZ) * smooth;
    }
}

void init_game_scene(void) {
    // seeds pain anim choice
    srand(TICKS_READ());

    init_particles();

    replay_init();

    // UI sprites/sounds live in main.c

    // falls back to LEVEL_1 if selectedLevelID is out of range
    currentLevel = (LevelID)selectedLevelID;
    if (currentLevel >= LEVEL_COUNT) {
        currentLevel = LEVEL_1;
    }

    levelDeaths = 0;
    levelTime = 0.0f;
    levelBoltsCollected = 0;

    // new level, fresh checkpoint
    g_checkpointActive = false;
    g_checkpointX = 0.0f;
    g_checkpointY = 0.0f;
    g_checkpointZ = 0.0f;

    // must be reset when re-entering the scene
    isTransitioning = false;
    transitionTimer = 0.0f;
    targetTransitionLevel = 0;
    targetTransitionSpawn = 0;
    celebrateReturnToMenu = false;
    isPreTransitioning = false;
    preTransitionTimer = 0.0f;
    celebratePhase = CELEBRATE_INACTIVE;

    g_cs2Triggered = false;
    g_cs3Triggered = false;
    cs3Playing = false;
    cs3CurrentSegment = 0;
    g_cs4Triggered = false;
    cs4Playing = false;
    cs4CurrentSegment = 0;

    partyFogIntensity = 0.0f;
    partyFogHue = 0.0f;
    game_clear_fog_override();

    activation_reset_all();

    healthHudY = HEALTH_HUD_HIDE_Y;
    healthHudTargetY = HEALTH_HUD_HIDE_Y;
    healthFlashTimer = 0.0f;
    healthHudVisible = false;
    healthHudHideTimer = 0.0f;
    screwHudX = SCREW_HUD_HIDE_X;
    screwHudTargetX = SCREW_HUD_HIDE_X;
    screwAnimFrame = 0;
    screwAnimTimer = 0.0f;
    screwHudVisible = false;
    screwHudHideTimer = 0.0f;

    // so buffs don't carry over between scene loads
    buffJumpActive = false;
    buffGlideActive = false;
    buffSpeedTimer = 0.0f;
    buffInvincible = false;

    shakeIntensity = 0.0f;
    shakeOffsetX = 0.0f;
    shakeOffsetY = 0.0f;
    hitFlashTimer = 0.0f;
    boltFlashTimer = 0.0f;
    hitstopTimer = 0.0f;

    rewardPopupActive = false;
    rewardPopupTimer = 0.0f;

    playerHealth = 3;
    maxPlayerHealth = 3;
    playerIsDead = false;
    playerIsHurt = false;
    playerIsRespawning = false; g_playerIsRespawning = false;
    playerInvincibilityTimer = 0.0f;
    playerHurtAnimTime = 0.0f;
    playerDeathTimer = 0.0f;
    playerRespawnDelayTimer = 0.0f;
    irisActive = false;
    irisRadius = 320.0f;
    fadeAlpha = 0;

    frameIdx = 0;
    debugFlyMode = false;

    cubeX = 0.0f;
    cubeY = 100.0f;
    cubeZ = 0.0f;
    prevCubeX = cubeX;
    prevCubeY = cubeY;
    prevCubeZ = cubeZ;
    renderCubeX = cubeX;
    renderCubeY = cubeY;
    renderCubeZ = cubeZ;
    bestGroundY = -9999.0f;

    camPos = (T3DVec3){{0, -71.0f, -120.0f}};
    camTarget = (T3DVec3){{0, -100.0f, 0}};
    smoothCamX = 0.0f;
    smoothCamY = 49.0f;
    smoothCollisionCamX = 0.0f;
    smoothCollisionCamY = 49.0f;
    smoothCollisionCamZ = -120.0f;

    debugCamX = 0.0f;
    debugCamY = 100.0f;
    debugCamZ = -120.0f;
    debugCamYaw = 0.0f;
    debugCamPitch = 0.0f;

    debugPlacementMode = false;
    debugDecoType = DECO_BARREL;
    debugDecoX = 0.0f;
    debugDecoY = 0.0f;
    debugDecoZ = 0.0f;
    debugDecoRotY = 0.0f;
    debugDecoScaleX = 1.0f;
    debugDecoScaleY = 1.0f;
    debugDecoScaleZ = 1.0f;
    debugTriggerCooldown = 0;
    debugHighlightedDecoIndex = -1;
    debugDeleteCooldown = 0.0f;

    debug_menu_init("PHYSICS DEBUG");
    debug_menu_add_float("Move Speed", &controlConfig.moveSpeed, 0.1f, 20.0f, 0.1f);
    debug_menu_add_float("Jump Force", &controlConfig.jumpForce, 0.1f, 50.0f, 0.1f);
    debug_menu_add_float("Gravity", &controlConfig.gravity, 0.01f, 2.0f, 0.01f);
    debug_menu_add_float("Player Radius", &playerRadius, 1.0f, 50.0f, 1.0f);
    debug_menu_add_float("Player Height", &playerHeight, 1.0f, 100.0f, 1.0f);
    debug_menu_add_float("ChgJmp MaxBase", &chargeJumpMaxBase, 0.1f, 50.0f, 0.1f);
    debug_menu_add_float("ChgJmp MaxMult", &chargeJumpMaxMultiplier, 0.1f, 10.0f, 0.1f);
    debug_menu_add_float("ChgJmp ErlBase", &chargeJumpEarlyBase, 0.1f, 50.0f, 0.1f);
    debug_menu_add_float("ChgJmp ErlMult", &chargeJumpEarlyMultiplier, 0.1f, 10.0f, 0.1f);
    debug_menu_add_float("Max Charge", &maxChargeTime, 0.1f, 5.0f, 0.1f);

    controls_init(&controlConfig);
    playerState.velX = 0.0f;
    playerState.velY = 0.0f;
    playerState.velZ = 0.0f;
    playerState.playerAngle = T3D_DEG_TO_RAD(-90.0f);
    playerState.isGrounded = false;
    playerState.isOnSlope = false;
    playerState.isSliding = false;
    playerState.slopeType = SLOPE_FLAT;
    playerState.slopeNormalX = 0.0f;
    playerState.slopeNormalY = 1.0f;
    playerState.slopeNormalZ = 0.0f;
    playerState.currentJumps = 0;
    playerState.groundedFrames = 0;
    playerState.canMove = true;
    playerState.canRotate = true;
    playerState.canJump = true;
    playerState.slideVelX = 0.0f;
    playerState.slideVelZ = 0.0f;
    playerState.slideYaw = 0.0f;
    playerState.hitWall = false;
    playerState.wallNormalX = 0.0f;
    playerState.wallNormalZ = 0.0f;
    playerState.wallHitTimer = 0;

    // audio itself is set up in main.c
    wav64_open(&sfxBoltCollect, "rom:/BoltCollected.wav64");
    wav64_open(&sfxTurretFire, "rom:/Turret_Fire.wav64");
    wav64_open(&sfxTurretZap, "rom:/Misc_Zap_1.wav64");
    wav64_open(&sfxJumpSound, "rom:/JumpSound.wav64");

    // only loaded once, kept across scene loads
    if (!preTransitionSoundsLoaded) {
        wav64_open(&sfxSlideWhistle, "rom:/SlideWhistle.wav64");
        wav64_open(&sfxMetallicThud, "rom:/MetallicThud2.wav64");
        preTransitionSoundsLoaded = true;
    }

    maploader_init(&mapLoader, FB_COUNT, VISIBILITY_RANGE);
    map_runtime_init(&mapRuntime, FB_COUNT, VISIBILITY_RANGE);

    activation_reset_all();

    // anims get freed on reload, don't keep a stale pointer
    currentlyAttachedAnim = NULL;

    level_load(currentLevel, &mapLoader, &mapRuntime);
    mapRuntime.mapLoader = &mapLoader;  // turret raycasts need it

    init_lighting_state(currentLevel);

    currentPart = (RobotParts)level_get_body_part(currentLevel);
    debugf("Level body part: %d\n", currentPart);

    // spawn at the first PlayerSpawn
    bool foundSpawn = false;
    for (int i = 0; i < mapRuntime.decoCount; i++) {
        DecoInstance* deco = &mapRuntime.decorations[i];
        if (deco->type == DECO_PLAYERSPAWN && deco->active) {
            cubeX = deco->posX;
            cubeY = deco->posY;
            cubeZ = deco->posZ;
            foundSpawn = true;
            debugf("Player spawn found at: (%.1f, %.1f, %.1f)\n", cubeX, cubeY, cubeZ);

            // snap to ground now
            float groundY = maploader_get_ground_height(&mapLoader, cubeX, cubeY + 100.0f, cubeZ);
            debugf("  Ground check at spawn: groundY=%.1f (loader segments=%d)\n", groundY, mapLoader.count);
            if (groundY > -9000.0f) {
                cubeY = groundY + 2.0f;
                debugf("  SNAPPED spawn to Y=%.1f\n", cubeY);
            }
            break;
        }
    }
    if (!foundSpawn) {
        debugf("No PlayerSpawn found, using default position\n");
    }

    // demos can start somewhere other than the level spawn
    if (g_demoMode) {
        float demoStartX, demoStartY, demoStartZ;
        if (demo_get_start_position(&demoStartX, &demoStartY, &demoStartZ)) {
            cubeX = demoStartX;
            cubeY = demoStartY;
            cubeZ = demoStartZ;
            debugf("Demo: Using custom start position (%.1f, %.1f, %.1f)\n", cubeX, cubeY, cubeZ);
        }
    }

    // coming back from a body part tutorial: restore position and give the part.
    // not in demo mode, that's the demo -> gameplay return path
    if (!g_demoMode && g_tutorialType != TUTORIAL_NONE && g_tutorialReturnLevel >= 0) {
        debugf("Returning from tutorial type %d to (%.1f, %.1f, %.1f)\n",
               g_tutorialType, g_tutorialReturnX, g_tutorialReturnY, g_tutorialReturnZ);

        cubeX = g_tutorialReturnX;
        cubeY = g_tutorialReturnY;
        cubeZ = g_tutorialReturnZ;

        if (g_tutorialType == TUTORIAL_TORSO) {
            currentPart = PART_TORSO;
            if (partsObtained < 1) partsObtained = 1;
            debugf("Tutorial: Torso unlocked!\n");
        } else if (g_tutorialType == TUTORIAL_ARMS) {
            currentPart = PART_ARMS;
            if (partsObtained < 2) partsObtained = 2;
            debugf("Tutorial: Arms unlocked!\n");
        } else if (g_tutorialType == TUTORIAL_HEAD) {
            currentPart = PART_HEAD;
            if (partsObtained < 3) partsObtained = 3;
            debugf("Tutorial: Head unlocked!\n");
        } else if (g_tutorialType == TUTORIAL_LEGS) {
            currentPart = PART_LEGS;
            if (partsObtained < 4) partsObtained = 4;
            debugf("Tutorial: Legs unlocked!\n");
        }

        g_tutorialType = TUTORIAL_NONE;
        g_tutorialReturnLevel = -1;
    }

    if (g_replayMode) {
        if (!replay_start_playback(currentLevel)) {
            debugf("Warning: No replay data for level %d\n", currentLevel);
            g_replayMode = false;
        }
    } else if (!g_demoMode) {
        // auto-record from level start for the ghost; D-right can start a mid-level
        // recording instead
        replay_start_recording(currentLevel, cubeX, cubeY, cubeZ);
        debugf("Auto-recording started at (%.1f, %.1f, %.1f)\n", cubeX, cubeY, cubeZ);
    }

    // MAX_DECORATIONS + 60 spare slots for projectiles / multi-part objects
    decoMatFP = malloc_uncached(sizeof(T3DMat4FP) * FB_COUNT * (MAX_DECORATIONS + 60));

    playerMatFP = malloc_uncached(sizeof(T3DMat4FP) * FB_COUNT);
    roboMatFP = malloc_uncached(sizeof(T3DMat4FP) * FB_COUNT);
    arcMatFP = malloc_uncached(sizeof(T3DMat4FP) * 15);  // Max arc dots

    shadowSprite = sprite_load("rom:/shadow.sprite");
    shadowVerts = malloc_uncached(sizeof(T3DVertPacked) * 2);  // 4 verts = 2 packed

    // player glow texture for buffs
    buffFxSprite = sprite_load("rom:/robot_player_fx.sprite");
    buffFlashTimer = 0.0f;
    buffFlashState = false;

    healthSpritesLoaded = false;
    healthHudY = HEALTH_HUD_HIDE_Y;
    healthHudTargetY = HEALTH_HUD_HIDE_Y;
    healthHudVisible = false;
    healthFlashTimer = 0.0f;
    healthHudHideTimer = 0.0f;

    screwSpritesLoaded = false;
    screwHudX = SCREW_HUD_HIDE_X;
    screwHudTargetX = SCREW_HUD_HIDE_X;
    screwHudVisible = false;
    screwAnimFrame = 0;
    screwAnimTimer = 0.0f;
    screwHudHideTimer = 0.0f;

    goldenSpritesLoaded = false;
    goldenHudX = GOLDEN_HUD_HIDE_X;
    goldenHudTargetX = GOLDEN_HUD_HIDE_X;
    goldenHudVisible = false;
    goldenAnimFrame = 0;
    goldenAnimTimer = 0.0f;
    goldenHudHideTimer = 0.0f;

    rewardPopupActive = false;
    rewardPopupTimer = 0.0f;

    // slime oil trail decal
    decalVerts = malloc_uncached(sizeof(T3DVertPacked) * 2);  // 4 verts = 2 packed
    decalMatFP = malloc_uncached(sizeof(T3DMat4FP));

    const char* modelPath = get_body_part_model_path(currentPart);
    debugf("Loading player model for part %d: %s\n", currentPart, modelPath);
    torsoModel = t3d_model_load(modelPath);
    if (torsoModel) {
        torsoSkel = t3d_skeleton_create(torsoModel);
        torsoSkelBlend = t3d_skeleton_clone(&torsoSkel, false);

        if (currentPart == PART_TORSO || currentPart == PART_HEAD) {
            // head mode uses the torso anims too
            torsoAnimIdle = t3d_anim_create(torsoModel, "torso_idle");
            t3d_anim_set_looping(&torsoAnimIdle, true);
            t3d_anim_attach(&torsoAnimIdle, &torsoSkel);
            t3d_anim_set_playing(&torsoAnimIdle, true);

            torsoAnimWalk = t3d_anim_create(torsoModel, "torso_walk_fast");
            t3d_anim_attach(&torsoAnimWalk, &torsoSkelBlend);
            t3d_anim_set_looping(&torsoAnimWalk, true);
            t3d_anim_set_playing(&torsoAnimWalk, true);

            torsoAnimWalkSlow = t3d_anim_create(torsoModel, "torso_walk_slow");
            t3d_anim_attach(&torsoAnimWalkSlow, &torsoSkelBlend);
            t3d_anim_set_looping(&torsoAnimWalkSlow, true);
            t3d_anim_set_playing(&torsoAnimWalkSlow, true);

            torsoAnimJumpCharge = t3d_anim_create(torsoModel, "torso_jump_charge");
            t3d_anim_set_looping(&torsoAnimJumpCharge, false);

            torsoAnimJumpLaunch = t3d_anim_create(torsoModel, "torso_jump_launch");
            t3d_anim_set_looping(&torsoAnimJumpLaunch, false);
            debugf("torso_jump_launch: %s dur=%.2f\n", torsoAnimJumpLaunch.animRef ? "OK" : "MISSING",
                   torsoAnimJumpLaunch.animRef ? torsoAnimJumpLaunch.animRef->duration : 0.0f);

            torsoAnimJumpDouble = t3d_anim_create(torsoModel, "torso_double");
            t3d_anim_set_looping(&torsoAnimJumpDouble, false);
            debugf("torso_double: %s dur=%.2f\n", torsoAnimJumpDouble.animRef ? "OK" : "MISSING",
                   torsoAnimJumpDouble.animRef ? torsoAnimJumpDouble.animRef->duration : 0.0f);

            torsoAnimJumpTriple = t3d_anim_create(torsoModel, "torso_tripple");  // typo is in the model
            t3d_anim_set_looping(&torsoAnimJumpTriple, false);
            debugf("torso_tripple: %s dur=%.2f\n", torsoAnimJumpTriple.animRef ? "OK" : "MISSING",
                   torsoAnimJumpTriple.animRef ? torsoAnimJumpTriple.animRef->duration : 0.0f);

            currentLaunchAnim = &torsoAnimJumpLaunch;

            torsoAnimJumpLand = t3d_anim_create(torsoModel, "torso_jump_land");
            t3d_anim_set_looping(&torsoAnimJumpLand, false);
            debugf("torso_jump_land: %s\n", torsoAnimJumpLand.animRef ? "OK" : "MISSING");

            // fidget, plays every ~7s
            torsoAnimWait = t3d_anim_create(torsoModel, "torso_wait");
            t3d_anim_set_looping(&torsoAnimWait, false);

            torsoAnimPain1 = t3d_anim_create(torsoModel, "torso_pain_1");
            t3d_anim_set_looping(&torsoAnimPain1, false);
            debugf("torso_pain_1: %s\n", torsoAnimPain1.animRef ? "OK" : "MISSING");

            torsoAnimPain2 = t3d_anim_create(torsoModel, "torso_pain_2");
            t3d_anim_set_looping(&torsoAnimPain2, false);
            debugf("torso_pain_2: %s\n", torsoAnimPain2.animRef ? "OK" : "MISSING");

            torsoAnimDeath = t3d_anim_create(torsoModel, "torso_death");
            t3d_anim_set_looping(&torsoAnimDeath, false);
            debugf("torso_death: %s\n", torsoAnimDeath.animRef ? "OK" : "MISSING");

            // slides play once and hold the last frame
            torsoAnimSlideFront = t3d_anim_create(torsoModel, "torso_slide_front");
            t3d_anim_set_looping(&torsoAnimSlideFront, false);
            debugf("torso_slide_front: %s\n", torsoAnimSlideFront.animRef ? "OK" : "MISSING");

            torsoAnimSlideFrontRecover = t3d_anim_create(torsoModel, "torso_slide_front_recover");
            t3d_anim_set_looping(&torsoAnimSlideFrontRecover, false);
            debugf("torso_slide_front_recover: %s\n", torsoAnimSlideFrontRecover.animRef ? "OK" : "MISSING");

            torsoAnimSlideBack = t3d_anim_create(torsoModel, "torso_slide_back");
            t3d_anim_set_looping(&torsoAnimSlideBack, false);
            debugf("torso_slide_back: %s\n", torsoAnimSlideBack.animRef ? "OK" : "MISSING");

            torsoAnimSlideBackRecover = t3d_anim_create(torsoModel, "torso_slide_back_recover");
            t3d_anim_set_looping(&torsoAnimSlideBackRecover, false);
            debugf("torso_slide_back_recover: %s\n", torsoAnimSlideBackRecover.animRef ? "OK" : "MISSING");

            torsoHasAnims = true;
            debugf("Loaded Torso model with animations\n");
        } else if (currentPart == PART_ARMS) {
            armsAnimIdle = t3d_anim_create(torsoModel, "arms_idle");
            t3d_anim_set_looping(&armsAnimIdle, true);
            t3d_anim_attach(&armsAnimIdle, &torsoSkel);
            t3d_anim_set_playing(&armsAnimIdle, true);
            debugf("arms_idle: %s\n", armsAnimIdle.animRef ? "OK" : "MISSING");

            armsAnimWalk1 = t3d_anim_create(torsoModel, "arms_walk_1");
            t3d_anim_attach(&armsAnimWalk1, &torsoSkelBlend);
            t3d_anim_set_looping(&armsAnimWalk1, true);
            t3d_anim_set_playing(&armsAnimWalk1, true);
            debugf("arms_walk_1: %s\n", armsAnimWalk1.animRef ? "OK" : "MISSING");

            armsAnimWalk2 = t3d_anim_create(torsoModel, "arms_walk_2");
            t3d_anim_set_looping(&armsAnimWalk2, true);
            debugf("arms_walk_2: %s\n", armsAnimWalk2.animRef ? "OK" : "MISSING");

            armsAnimJump = t3d_anim_create(torsoModel, "arms_jump");
            t3d_anim_set_looping(&armsAnimJump, false);
            debugf("arms_jump: %s\n", armsAnimJump.animRef ? "OK" : "MISSING");

            armsAnimJumpLand = t3d_anim_create(torsoModel, "arms_jump_land");
            t3d_anim_set_looping(&armsAnimJumpLand, false);
            debugf("arms_jump_land: %s\n", armsAnimJumpLand.animRef ? "OK" : "MISSING");

            armsAnimAtkSpin = t3d_anim_create(torsoModel, "arms_atk_spin");
            t3d_anim_set_looping(&armsAnimAtkSpin, false);
            debugf("arms_atk_spin: %s\n", armsAnimAtkSpin.animRef ? "OK" : "MISSING");

            armsAnimAtkWhip = t3d_anim_create(torsoModel, "arms_atk_whip");
            t3d_anim_set_looping(&armsAnimAtkWhip, false);
            debugf("arms_atk_whip: %s\n", armsAnimAtkWhip.animRef ? "OK" : "MISSING");

            armsAnimDeath = t3d_anim_create(torsoModel, "arms_death");
            t3d_anim_set_looping(&armsAnimDeath, false);
            debugf("arms_death: %s\n", armsAnimDeath.animRef ? "OK" : "MISSING");

            armsAnimPain1 = t3d_anim_create(torsoModel, "arms_pain_1");
            t3d_anim_set_looping(&armsAnimPain1, false);
            debugf("arms_pain_1: %s\n", armsAnimPain1.animRef ? "OK" : "MISSING");

            armsAnimPain2 = t3d_anim_create(torsoModel, "arms_pain_2");
            t3d_anim_set_looping(&armsAnimPain2, false);
            debugf("arms_pain_2: %s\n", armsAnimPain2.animRef ? "OK" : "MISSING");

            armsAnimSlide = t3d_anim_create(torsoModel, "arms_slide");
            t3d_anim_set_looping(&armsAnimSlide, true);
            debugf("arms_slide: %s\n", armsAnimSlide.animRef ? "OK" : "MISSING");

            armsHasAnims = armsAnimIdle.animRef && armsAnimWalk1.animRef && armsAnimAtkSpin.animRef;
            debugf("Arms mode animations: %s\n", armsHasAnims ? "OK" : "MISSING");
        } else if (currentPart == PART_LEGS) {
            debugf("Loading fullbody animations...\n");

            fbAnimIdle = t3d_anim_create(torsoModel, "fb_idle");
            t3d_anim_set_looping(&fbAnimIdle, true);
            t3d_anim_attach(&fbAnimIdle, &torsoSkel);
            t3d_anim_set_playing(&fbAnimIdle, true);
            debugf("fb_idle: %s\n", fbAnimIdle.animRef ? "OK" : "MISSING");

            fbAnimWalk = t3d_anim_create(torsoModel, "fb_walk");
            t3d_anim_attach(&fbAnimWalk, &torsoSkelBlend);
            t3d_anim_set_looping(&fbAnimWalk, true);
            t3d_anim_set_playing(&fbAnimWalk, true);
            debugf("fb_walk: %s\n", fbAnimWalk.animRef ? "OK" : "MISSING");

            fbAnimRun = t3d_anim_create(torsoModel, "fb_run");
            t3d_anim_set_looping(&fbAnimRun, true);
            debugf("fb_run: %s\n", fbAnimRun.animRef ? "OK" : "MISSING");

            fbAnimJump = t3d_anim_create(torsoModel, "fb_jump");
            t3d_anim_set_looping(&fbAnimJump, false);
            debugf("fb_jump: %s\n", fbAnimJump.animRef ? "OK" : "MISSING");

            // fidget
            fbAnimWait = t3d_anim_create(torsoModel, "fb_wait");
            t3d_anim_set_looping(&fbAnimWait, false);
            debugf("fb_wait: %s\n", fbAnimWait.animRef ? "OK" : "MISSING");

            // plays once, holds last frame
            fbAnimCrouch = t3d_anim_create(torsoModel, "fb_crouch");
            t3d_anim_set_looping(&fbAnimCrouch, false);
            debugf("fb_crouch: %s\n", fbAnimCrouch.animRef ? "OK" : "MISSING");

            fbAnimCrouchJump = t3d_anim_create(torsoModel, "fb_crouch_jump");
            t3d_anim_set_looping(&fbAnimCrouchJump, false);
            debugf("fb_crouch_jump: %s\n", fbAnimCrouchJump.animRef ? "OK" : "MISSING");

            // held in the air after a crouch jump
            fbAnimCrouchJumpHover = t3d_anim_create(torsoModel, "fb_crouch_jump_hover");
            t3d_anim_set_looping(&fbAnimCrouchJumpHover, true);
            debugf("fb_crouch_jump_hover: %s\n", fbAnimCrouchJumpHover.animRef ? "OK" : "MISSING");

            // plays once, holds last frame
            fbAnimLongJump = t3d_anim_create(torsoModel, "fb_long_jump");
            t3d_anim_set_looping(&fbAnimLongJump, false);
            debugf("fb_long_jump: %s\n", fbAnimLongJump.animRef ? "OK" : "MISSING");

            fbAnimDeath = t3d_anim_create(torsoModel, "fb_death");
            t3d_anim_set_looping(&fbAnimDeath, false);
            debugf("fb_death: %s\n", fbAnimDeath.animRef ? "OK" : "MISSING");

            fbAnimPain1 = t3d_anim_create(torsoModel, "fb_pain_1");
            t3d_anim_set_looping(&fbAnimPain1, false);
            debugf("fb_pain_1: %s\n", fbAnimPain1.animRef ? "OK" : "MISSING");

            fbAnimPain2 = t3d_anim_create(torsoModel, "fb_pain_2");
            t3d_anim_set_looping(&fbAnimPain2, false);
            debugf("fb_pain_2: %s\n", fbAnimPain2.animRef ? "OK" : "MISSING");

            fbAnimSlide = t3d_anim_create(torsoModel, "fb_slide");
            t3d_anim_set_looping(&fbAnimSlide, true);
            debugf("fb_slide: %s\n", fbAnimSlide.animRef ? "OK" : "MISSING");

            fbAnimSpinAtk = t3d_anim_create(torsoModel, "fb_spin_atk");
            // bad exports have target 255/0xFFFF, which asserts in t3d
            if (fbAnimSpinAtk.animRef) {
                uint16_t totalChannels = fbAnimSpinAtk.animRef->channelsQuat + fbAnimSpinAtk.animRef->channelsScalar;
                bool hasInvalidTarget = false;
                const T3DChunkSkeleton* skelChunk = t3d_model_get_skeleton(torsoModel);
                uint16_t maxBones = skelChunk ? skelChunk->boneCount : 0;
                for (uint16_t i = 0; i < totalChannels && !hasInvalidTarget; i++) {
                    uint16_t targetIdx = fbAnimSpinAtk.animRef->channelMappings[i].targetIdx;
                    if (targetIdx >= 255 || targetIdx >= maxBones) {
                        hasInvalidTarget = true;
                        debugf("fb_spin_atk: Invalid target %d (max bones: %d)\n", targetIdx, maxBones);
                    }
                }
                if (hasInvalidTarget) {
                    debugf("fb_spin_atk: INVALID BONE TARGETS - disabling\n");
                    fbAnimSpinAtk.animRef = NULL;
                } else {
                    t3d_anim_set_looping(&fbAnimSpinAtk, false);
                    debugf("fb_spin_atk: OK (%d channels, %d bones)\n", totalChannels, maxBones);
                }
            } else {
                debugf("fb_spin_atk: MISSING\n");
            }

            // not present in every fullbody model
            fbAnimSpinAir = t3d_anim_create(torsoModel, "fb_spin_air");
            // same bone target check as above
            if (fbAnimSpinAir.animRef) {
                uint16_t totalChannels = fbAnimSpinAir.animRef->channelsQuat + fbAnimSpinAir.animRef->channelsScalar;
                bool hasInvalidTarget = false;
                for (uint16_t i = 0; i < totalChannels && !hasInvalidTarget; i++) {
                    if (fbAnimSpinAir.animRef->channelMappings[i].targetIdx >= 255) {
                        hasInvalidTarget = true;
                    }
                }
                if (hasInvalidTarget) {
                    debugf("fb_spin_air: INVALID BONE TARGETS - disabling\n");
                    fbAnimSpinAir.animRef = NULL;
                } else {
                    t3d_anim_set_looping(&fbAnimSpinAir, false);
                    debugf("fb_spin_air: OK (%d channels)\n", totalChannels);
                }
            } else {
                debugf("fb_spin_air: MISSING\n");
            }

            // plays once, holds last frame
            fbAnimSpinCharge = t3d_anim_create(torsoModel, "fb_spin_charge");
            t3d_anim_set_looping(&fbAnimSpinCharge, false);
            debugf("fb_spin_charge: %s\n", fbAnimSpinCharge.animRef ? "OK" : "MISSING");

            fbAnimRunNinja = t3d_anim_create(torsoModel, "fb_run_ninja");
            t3d_anim_set_looping(&fbAnimRunNinja, true);
            debugf("fb_run_ninja: %s\n", fbAnimRunNinja.animRef ? "OK" : "MISSING");

            fbAnimCrouchAttack = t3d_anim_create(torsoModel, "fb_crouch_attack");
            t3d_anim_set_looping(&fbAnimCrouchAttack, false);
            debugf("fb_crouch_attack: %s\n", fbAnimCrouchAttack.animRef ? "OK" : "MISSING");

            fbHasAnims = fbAnimIdle.animRef && fbAnimWalk.animRef && fbAnimJump.animRef;
            debugf("Fullbody mode animations: %s\n", fbHasAnims ? "OK" : "MISSING");
        }
    }

    // BlueCube is simpler than the TransitionCollision mesh
    arcDotModel = t3d_model_load("rom:/BlueCube.t3dm");

    arcDotVerts = malloc_uncached(sizeof(T3DVertPacked) * 4);  // 8 verts = 4 packed
    // unit cube, bottom face (y=-1) is 0-3, top face (y=1) is 4-7
    int16_t *adPos0 = t3d_vertbuffer_get_pos(arcDotVerts, 0);
    int16_t *adPos1 = t3d_vertbuffer_get_pos(arcDotVerts, 1);
    int16_t *adPos2 = t3d_vertbuffer_get_pos(arcDotVerts, 2);
    int16_t *adPos3 = t3d_vertbuffer_get_pos(arcDotVerts, 3);
    int16_t *adPos4 = t3d_vertbuffer_get_pos(arcDotVerts, 4);
    int16_t *adPos5 = t3d_vertbuffer_get_pos(arcDotVerts, 5);
    int16_t *adPos6 = t3d_vertbuffer_get_pos(arcDotVerts, 6);
    int16_t *adPos7 = t3d_vertbuffer_get_pos(arcDotVerts, 7);
    adPos0[0] = -1; adPos0[1] = -1; adPos0[2] = -1;  // 0: left-bottom-back
    adPos1[0] =  1; adPos1[1] = -1; adPos1[2] = -1;  // 1: right-bottom-back
    adPos2[0] =  1; adPos2[1] = -1; adPos2[2] =  1;  // 2: right-bottom-front
    adPos3[0] = -1; adPos3[1] = -1; adPos3[2] =  1;  // 3: left-bottom-front
    adPos4[0] = -1; adPos4[1] =  1; adPos4[2] = -1;  // 4: left-top-back
    adPos5[0] =  1; adPos5[1] =  1; adPos5[2] = -1;  // 5: right-top-back
    adPos6[0] =  1; adPos6[1] =  1; adPos6[2] =  1;  // 6: right-top-front
    adPos7[0] = -1; adPos7[1] =  1; adPos7[2] =  1;  // 7: left-top-front
    for (int i = 0; i < 8; i++) {
        *t3d_vertbuffer_get_color(arcDotVerts, i) = 0xFFFFFFFF;
    }
    data_cache_hit_writeback(arcDotVerts, 4 * sizeof(T3DVertPacked));

    isCharging = false;
    isJumping = false;
    jumpAnimPaused = false;
    jumpChargeTime = 0.0f;
    jumpComboCount = 0;
    jumpComboTimer = 0.0f;
    jumpAimX = 0.0f;
    jumpAimY = 0.0f;
    lastValidAimX = 0.0f;
    wallJumpInputBuffer = 0;
    lastValidAimY = 0.0f;
    aimGraceTimer = 0.0f;
    idleFrames = 0;
    playingFidget = false;
    fidgetPlayTime = 0.0f;
    wasSliding = false;
    isSlidingFront = true;
    isSlideRecovering = false;
    slideRecoverTime = 0.0f;

    isArmsMode = false;
    armsIsSpinning = false;
    armsIsWhipping = false;
    armsSpinTime = 0.0f;
    armsWhipTime = 0.0f;

    fbIsCrouching = false;
    fbIsLongJumping = false;
    fbIsBackflipping = false;
    fbLongJumpSpeed = 0.0f;
    fbIsHovering = false;
    fbHoverTime = 0.0f;
    fbHoverTiltX = 0.0f;
    fbHoverTiltZ = 0.0f;
    fbHoverTiltVelX = 0.0f;
    fbHoverTiltVelZ = 0.0f;
    fbCrouchJumpWindup = false;
    fbCrouchJumpWindupTime = 0.0f;
    fbCrouchJumpRising = false;

    playerHealth = maxPlayerHealth;
    playerIsDead = false;
    playerIsHurt = false;
    playerHurtAnimTime = 0.0f;
    playerCurrentPainAnim = NULL;
    playerInvincibilityTimer = 0.0f;
    playerInvincibilityFlashFrame = 0;

    playerDeathTimer = 0.0f;
    fadeAlpha = 0.0f;
    playerIsRespawning = false; g_playerIsRespawning = false;
    playerRespawnDelayTimer = 0.0f;

    isTransitioning = false;
    transitionTimer = 0.0f;
    targetTransitionLevel = 0;
    targetTransitionSpawn = 0;
    celebrateReturnToMenu = false;
    isPreTransitioning = false;
    preTransitionTimer = 0.0f;

    // snap to ground before the iris opens so we never see the player hovering
    {
        float oldY = cubeY;
        float groundY = maploader_get_ground_height(&mapLoader, cubeX, cubeY + 50.0f, cubeZ);
        debugf("GROUND SNAP: pos=(%.1f,%.1f,%.1f) groundY=%.1f\n", cubeX, oldY, cubeZ, groundY);
        if (groundY > -9000.0f) {
            // +2 like normal collision so the feet touch
            cubeY = groundY + 2.0f;
            debugf("  -> Snapped to Y=%.1f (ground+2)\n", cubeY);
        } else {
            debugf("  -> NO GROUND FOUND, keeping Y=%.1f\n", cubeY);
        }
        prevCubeX = cubeX; prevCubeY = cubeY; prevCubeZ = cubeZ;
        renderCubeX = cubeX; renderCubeY = cubeY; renderCubeZ = cubeZ;
        playerState.isGrounded = true;
        playerState.velY = 0.0f;
        isJumping = false;
        isLanding = false;
    }

    // coming from the menu: start with the iris closed and open it
    if (startWithIrisOpen) {
        irisActive = true;
        irisRadius = 0.0f;  // Start fully closed
        irisCenterX = 160.0f;
        irisCenterY = 120.0f;
        playerIsRespawning = true; g_playerIsRespawning = true;  // Use respawn logic to open iris
        playerRespawnDelayTimer = 0.5f;  // Skip most of the delay, go straight to opening
        startWithIrisOpen = false;
    } else {
        irisActive = false;
        irisRadius = 400.0f;
    }

    partSwitchCooldown = 0;

    isPaused = false;
    pauseMenuInitialized = false;
    isQuittingToMenu = false;

    dialogue_init(&dialogueBox);
    scriptRunning = false;
    activeInteractTrigger = NULL;

    level_banner_init(&levelBanner);

    viewport = t3d_viewport_create_buffered(FB_COUNT);

    gameSceneInitialized = true;

    player.spawnX = cubeX;
    player.spawnY = cubeY;
    player.spawnZ = cubeZ;
    player.playerIndex = 0;
    player.port = JOYPAD_PORT_1;

    if (!g_demoMode) {
        level_banner_show(&levelBanner, get_level_name_with_number(currentLevel));

        // skip the tutorial if CS2/CS4 is about to play; it shows when the cutscene ends
        bool cs2WillPlay = (currentLevel == LEVEL_2 && !save_has_watched_cs2());
        bool cs4WillPlay = (currentLevel == LEVEL_4 && !save_has_watched_cs4());
        debugf("Tutorial init: currentLevel=%d, currentPart=%d, cs2WillPlay=%d\n",
               currentLevel, (int)currentPart, cs2WillPlay);
        if (!cs2WillPlay && !cs4WillPlay) {
            tutorial_check_and_show(currentLevel, (int)currentPart);

            if (tutorialActive) {
                debugf("Tutorial: Disabling player controls\n");
                playerState.canMove = false;
                playerState.canJump = false;
                playerState.canRotate = false;
            }
        } else {
            debugf("Tutorial: Skipping init check, CS2 cutscene will play\n");
        }

    }

    // CS2 intro on level 2, once per save
    if (currentLevel == LEVEL_2 && !g_demoMode && !cs2Playing && !save_has_watched_cs2()) {
        debugf("Starting Level 2, playing CS2 cutscene intro\n");
        save_mark_cs2_watched();
        cs2Playing = true;
        cs2CurrentFrame = 0;
        cs2FrameTimer = 0.0f;
        cs2_load_frame(0);

        playerState.canMove = false;
        playerState.canJump = false;
        playerState.canRotate = false;
    }

    // CS4 intro on level 4, once per save
    if (currentLevel == LEVEL_4 && !g_demoMode && !cs4Playing && !save_has_watched_cs4()) {
        debugf("Starting Level 4, playing CS4 cutscene intro (arms explanation)\n");
        save_mark_cs4_watched();
        cs4Playing = true;
        cs4CurrentSegment = 0;
        cs4FrameTimer = 0.0f;
        cs4_load_frame(0);

        playerState.canMove = false;
        playerState.canJump = false;
        playerState.canRotate = false;
    }

    gameSceneInitialized = true;
}

void deinit_game_scene(void) {
    if (!gameSceneInitialized) return;
    gameSceneInitialized = false;

    // Wait for the RSP and RDP to drain before freeing anything. rdpq_fence() only
    // queues a fence, it doesn't block the CPU; rspq_wait() does.
    rspq_wait();

    if (test_sprite) {
        sprite_free(test_sprite);
        test_sprite = NULL;
    }
    for (int i = 0; i < 4; i++) {
        if (healthSprites[i]) {
            sprite_free(healthSprites[i]);
            healthSprites[i] = NULL;
        }
    }
    healthSpritesLoaded = false;
    for (int i = 0; i < SCREW_HUD_FRAME_COUNT; i++) {
        if (screwSprites[i]) {
            sprite_free(screwSprites[i]);
            screwSprites[i] = NULL;
        }
    }
    screwSpritesLoaded = false;
    for (int i = 0; i < GOLDEN_HUD_FRAME_COUNT; i++) {
        if (goldenSprites[i]) {
            sprite_free(goldenSprites[i]);
            goldenSprites[i] = NULL;
        }
    }
    goldenSpritesLoaded = false;
    if (preTransitionLogo) {
        sprite_free(preTransitionLogo);
        preTransitionLogo = NULL;
    }
    if (torsoModel) {
        // clear before destroying the anims so nothing points at freed memory
        currentlyAttachedAnim = NULL;
        if (torsoHasAnims) {
            t3d_anim_destroy(&torsoAnimIdle); torsoAnimIdle.animRef = NULL;
            t3d_anim_destroy(&torsoAnimWalk); torsoAnimWalk.animRef = NULL;
            t3d_anim_destroy(&torsoAnimWalkSlow); torsoAnimWalkSlow.animRef = NULL;
            t3d_anim_destroy(&torsoAnimJumpCharge); torsoAnimJumpCharge.animRef = NULL;
            t3d_anim_destroy(&torsoAnimJumpLaunch); torsoAnimJumpLaunch.animRef = NULL;
            t3d_anim_destroy(&torsoAnimJumpDouble); torsoAnimJumpDouble.animRef = NULL;
            t3d_anim_destroy(&torsoAnimJumpTriple); torsoAnimJumpTriple.animRef = NULL;
            t3d_anim_destroy(&torsoAnimJumpLand); torsoAnimJumpLand.animRef = NULL;
            t3d_anim_destroy(&torsoAnimWait); torsoAnimWait.animRef = NULL;
            t3d_anim_destroy(&torsoAnimPain1); torsoAnimPain1.animRef = NULL;
            t3d_anim_destroy(&torsoAnimPain2); torsoAnimPain2.animRef = NULL;
            t3d_anim_destroy(&torsoAnimDeath); torsoAnimDeath.animRef = NULL;
            t3d_anim_destroy(&torsoAnimSlideFront); torsoAnimSlideFront.animRef = NULL;
            t3d_anim_destroy(&torsoAnimSlideFrontRecover); torsoAnimSlideFrontRecover.animRef = NULL;
            t3d_anim_destroy(&torsoAnimSlideBack); torsoAnimSlideBack.animRef = NULL;
            t3d_anim_destroy(&torsoAnimSlideBackRecover); torsoAnimSlideBackRecover.animRef = NULL;
            torsoHasAnims = false;
        }
        if (armsHasAnims) {
            t3d_anim_destroy(&armsAnimIdle); armsAnimIdle.animRef = NULL;
            t3d_anim_destroy(&armsAnimWalk1); armsAnimWalk1.animRef = NULL;
            t3d_anim_destroy(&armsAnimWalk2); armsAnimWalk2.animRef = NULL;
            t3d_anim_destroy(&armsAnimJump); armsAnimJump.animRef = NULL;
            t3d_anim_destroy(&armsAnimJumpLand); armsAnimJumpLand.animRef = NULL;
            t3d_anim_destroy(&armsAnimAtkSpin); armsAnimAtkSpin.animRef = NULL;
            t3d_anim_destroy(&armsAnimAtkWhip); armsAnimAtkWhip.animRef = NULL;
            t3d_anim_destroy(&armsAnimDeath); armsAnimDeath.animRef = NULL;
            t3d_anim_destroy(&armsAnimPain1); armsAnimPain1.animRef = NULL;
            t3d_anim_destroy(&armsAnimPain2); armsAnimPain2.animRef = NULL;
            t3d_anim_destroy(&armsAnimSlide); armsAnimSlide.animRef = NULL;
            armsHasAnims = false;
        }
        if (fbHasAnims) {
            t3d_anim_destroy(&fbAnimIdle); fbAnimIdle.animRef = NULL;
            t3d_anim_destroy(&fbAnimWalk); fbAnimWalk.animRef = NULL;
            t3d_anim_destroy(&fbAnimRun); fbAnimRun.animRef = NULL;
            t3d_anim_destroy(&fbAnimJump); fbAnimJump.animRef = NULL;
            t3d_anim_destroy(&fbAnimWait); fbAnimWait.animRef = NULL;
            t3d_anim_destroy(&fbAnimCrouch); fbAnimCrouch.animRef = NULL;
            t3d_anim_destroy(&fbAnimCrouchJump); fbAnimCrouchJump.animRef = NULL;
            t3d_anim_destroy(&fbAnimCrouchJumpHover); fbAnimCrouchJumpHover.animRef = NULL;
            t3d_anim_destroy(&fbAnimLongJump); fbAnimLongJump.animRef = NULL;
            t3d_anim_destroy(&fbAnimDeath); fbAnimDeath.animRef = NULL;
            t3d_anim_destroy(&fbAnimPain1); fbAnimPain1.animRef = NULL;
            t3d_anim_destroy(&fbAnimPain2); fbAnimPain2.animRef = NULL;
            t3d_anim_destroy(&fbAnimSlide); fbAnimSlide.animRef = NULL;
            t3d_anim_destroy(&fbAnimSpinAir); fbAnimSpinAir.animRef = NULL;
            t3d_anim_destroy(&fbAnimSpinAtk); fbAnimSpinAtk.animRef = NULL;
            t3d_anim_destroy(&fbAnimSpinCharge); fbAnimSpinCharge.animRef = NULL;
            t3d_anim_destroy(&fbAnimRunNinja); fbAnimRunNinja.animRef = NULL;
            t3d_anim_destroy(&fbAnimCrouchAttack); fbAnimCrouchAttack.animRef = NULL;
            fbHasAnims = false;
        }
        t3d_skeleton_destroy(&torsoSkelBlend);
        t3d_skeleton_destroy(&torsoSkel);
        t3d_model_free(torsoModel);
        torsoModel = NULL;
    }
    if (cutsceneModelLoaded && cutsceneModel) {
        t3d_anim_destroy(&cutsceneAnim);
        t3d_skeleton_destroy(&cutsceneSkel);
        t3d_model_free(cutsceneModel);
        cutsceneModel = NULL;
        cutsceneModelLoaded = false;
        cutsceneFalloffPlaying = false;
        cutscenePlayerHidden = false;
    }
    if (arcDotModel) {
        t3d_model_free(arcDotModel);
        arcDotModel = NULL;
    }
    if (arcDotVerts) {
        free_uncached(arcDotVerts);
        arcDotVerts = NULL;
    }
    maploader_free(&mapLoader);
    map_runtime_free(&mapRuntime);
    collision_loader_free_all();  // Free collision meshes to prevent stale pointer reuse
    t3d_viewport_destroy(&viewport);
    if (decoMatFP) {
        free_uncached(decoMatFP);
        decoMatFP = NULL;
    }
    if (playerMatFP) {
        free_uncached(playerMatFP);
        playerMatFP = NULL;
    }
    if (roboMatFP) {
        free_uncached(roboMatFP);
        roboMatFP = NULL;
    }
    if (arcMatFP) {
        free_uncached(arcMatFP);
        arcMatFP = NULL;
    }

    // UV scroll data from deco_render.h
    deco_render_free_uv_data();

    if (cs2CurrentSprite) {
        sprite_free(cs2CurrentSprite);
        cs2CurrentSprite = NULL;
    }
    if (cs2NextSprite) {
        sprite_free(cs2NextSprite);
        cs2NextSprite = NULL;
    }
    cs2Playing = false;
    cs2CurrentFrame = 0;

    if (cs3CurrentSprite) {
        sprite_free(cs3CurrentSprite);
        cs3CurrentSprite = NULL;
    }
    if (cs3NextSprite) {
        sprite_free(cs3NextSprite);
        cs3NextSprite = NULL;
    }
    cs3Playing = false;
    cs3CurrentSegment = 0;

    if (cs4CurrentSprite) {
        sprite_free(cs4CurrentSprite);
        cs4CurrentSprite = NULL;
    }
    if (cs4NextSprite) {
        sprite_free(cs4NextSprite);
        cs4NextSprite = NULL;
    }
    cs4Playing = false;
    cs4CurrentSegment = 0;

    if (shadowSprite) {
        sprite_free(shadowSprite);
        shadowSprite = NULL;
    }
    if (shadowVerts) {
        free_uncached(shadowVerts);
        shadowVerts = NULL;
    }

    if (decalVerts) {
        free_uncached(decalVerts);
        decalVerts = NULL;
    }
    if (decalMatFP) {
        free_uncached(decalMatFP);
        decalMatFP = NULL;
    }

    // debug patrol points
    if (patrolPoints) {
        free(patrolPoints);
        patrolPoints = NULL;
    }

    // mixer/audio themselves belong to main.c
    level_stop_music();
    // SFX channels are 2-7
    for (int ch = 2; ch < 8; ch++) {
        mixer_ch_stop(ch);
    }
    rspq_highpri_sync();  // sync the audio highpri queue before closing wav64s
    rspq_wait();
    wav64_close(&sfxBoltCollect);
    wav64_close(&sfxTurretFire);
    wav64_close(&sfxTurretZap);
    wav64_close(&sfxJumpSound);

    if (buffFxSprite) {
        sprite_free(buffFxSprite);
        buffFxSprite = NULL;
    }

    // in case we left mid-countdown
    for (int i = 0; i < 4; i++) {
        if (countdownSprites[i]) {
            sprite_free(countdownSprites[i]);
            countdownSprites[i] = NULL;
        }
    }

    // in case we left during the celebration
    if (rankSprite) {
        sprite_free(rankSprite);
        rankSprite = NULL;
    }

    gameSceneInitialized = false;
}

// weak, multiplayer.c overrides these while the MP scene is active
__attribute__((weak)) bool player_is_dead(void) {
    return playerIsDead;
}

// wrappers for decoration callbacks
void game_spawn_splash_particles(float x, float y, float z, int count, uint8_t r, uint8_t g, uint8_t b) {
    spawn_splash_particles(x, y, z, count, r, g, b);
}

void game_spawn_death_decal(float x, float y, float z, float scale, bool isLava) {
    spawn_death_decal(x, y, z, scale, isLava);
}

void game_spawn_spark_particles(float x, float y, float z, int count) {
    spawn_spark_particles(x, y, z, count);
}

void game_spawn_trail_particles(float x, float y, float z, int count) {
    spawn_trail_particles(x, y, z, count);
}

static void trigger_health_display(bool withFlash) {
    // lazy load on first use
    if (!healthSpritesLoaded) {
        debugf("Lazy loading health sprites\n");
        // wait for the RSP queue first, ROM DMA colliding with RDP DMA can make
        // the queue time out
        rspq_wait();
        healthSprites[0] = sprite_load("rom:/health1.sprite");
        healthSprites[1] = sprite_load("rom:/health2.sprite");
        healthSprites[2] = sprite_load("rom:/health3.sprite");
        healthSprites[3] = sprite_load("rom:/health4.sprite");
        healthSpritesLoaded = true;
    }

    healthHudVisible = true;
    healthHudTargetY = HEALTH_HUD_SHOW_Y;
    if (withFlash) {
        healthFlashTimer = HEALTH_FLASH_DURATION;
        healthHudHideTimer = HEALTH_DISPLAY_DURATION;
    }
}

static void hide_health_display(void) {
    healthHudVisible = false;
    healthHudTargetY = HEALTH_HUD_HIDE_Y;
    healthHudHideTimer = 0.0f;
}

// slides in from the right with a spin anim
static void trigger_screw_display(bool autoHide) {
    // frames 1,3,5,7,9,11
    if (!screwSpritesLoaded) {
        debugf("Lazy loading screw sprites\n");
        // same RSP/ROM DMA issue as above
        rspq_wait();
        const int frameNumbers[SCREW_HUD_FRAME_COUNT] = {1, 3, 5, 7, 9, 11};
        for (int i = 0; i < SCREW_HUD_FRAME_COUNT; i++) {
            char path[32];
            sprintf(path, "rom:/ScrewUI%d.sprite", frameNumbers[i]);
            screwSprites[i] = sprite_load(path);
        }
        screwSpritesLoaded = true;
    }

    screwHudVisible = true;
    screwHudTargetX = SCREW_HUD_SHOW_X;
    if (autoHide) {
        screwHudHideTimer = SCREW_DISPLAY_DURATION;
    }
}

static void hide_screw_display(void) {
    screwHudVisible = false;
    screwHudTargetX = SCREW_HUD_HIDE_X;
    screwHudHideTimer = 0.0f;
}

static void trigger_golden_display(bool autoHide) {
    // frames gbolt1-8
    if (!goldenSpritesLoaded) {
        debugf("Lazy loading golden screw sprites\n");
        // same RSP/ROM DMA issue as above
        rspq_wait();
        for (int i = 0; i < GOLDEN_HUD_FRAME_COUNT; i++) {
            char path[32];
            sprintf(path, "rom:/GBOLT%d.sprite", i + 1);
            goldenSprites[i] = sprite_load(path);
        }
        goldenSpritesLoaded = true;
    }

    goldenHudVisible = true;
    goldenHudTargetX = GOLDEN_HUD_SHOW_X;
    if (autoHide) {
        goldenHudHideTimer = GOLDEN_DISPLAY_DURATION;
    }
}

static void hide_golden_display(void) {
    goldenHudVisible = false;
    goldenHudTargetX = GOLDEN_HUD_HIDE_X;
    goldenHudHideTimer = 0.0f;
}

// multiplayer.c calls this when not in MP mode
void singleplayer_take_damage(int damage) {
    if (playerIsDead || playerInvincibilityTimer > 0.0f || buffInvincible) return;

    if (isCharging) {
        isCharging = false;
    }

    playerHealth -= damage;
    debugf("Player took %d damage! Health: %d/%d\n", damage, playerHealth, maxPlayerHealth);

    trigger_screen_shake(8.0f);
    trigger_hit_flash(0.15f);
    trigger_hitstop(0.08f);
    trigger_health_display(true);
    spawn_impact_stars();

    if (playerHealth <= 0) {
        playerHealth = 0;
        playerIsDead = true;
        playerIsHurt = false;
        playerInvincibilityTimer = 0.0f;
        playerDeathTimer = 0.0f;
        trigger_screen_shake(15.0f);

        if (scriptRunning) {
            dialogue_close(&dialogueBox);
            scriptRunning = false;
            if (activeInteractTrigger) {
                activeInteractTrigger->state.interactTrigger.interacting = false;
                activeInteractTrigger = NULL;
            }
        }

        save_increment_deaths();
        save_increment_level_deaths(currentLevel);
        save_auto_save();
        levelDeaths++;

        // death = failed run, toss the recording
        if (replay_is_recording()) {
            replay_stop_recording(false);
        }

        if (currentPart == PART_TORSO && torsoHasAnims && torsoAnimDeath.animRef != NULL) {
            attach_anim_if_different(&torsoAnimDeath, &torsoSkel);
            t3d_anim_set_time(&torsoAnimDeath, 0.0f);
            t3d_anim_set_playing(&torsoAnimDeath, true);
        } else if (currentPart == PART_ARMS && armsHasAnims && armsAnimDeath.animRef != NULL) {
            attach_anim_if_different(&armsAnimDeath, &torsoSkel);
            t3d_anim_set_time(&armsAnimDeath, 0.0f);
            t3d_anim_set_playing(&armsAnimDeath, true);
        } else if (currentPart == PART_LEGS && fbHasAnims && fbAnimDeath.animRef != NULL) {
            attach_anim_if_different(&fbAnimDeath, &torsoSkel);
            t3d_anim_set_time(&fbAnimDeath, 0.0f);
            t3d_anim_set_playing(&fbAnimDeath, true);
        }
        debugf("Player died!\n");
    } else {
        playerInvincibilityTimer = INVINCIBILITY_DURATION;
        playerInvincibilityFlashFrame = 0;

        playerIsHurt = true;
        playerHurtAnimTime = 0.0f;
        playerCurrentPainAnim = NULL;
        if (currentPart == PART_TORSO && torsoHasAnims) {
            int painChoice = rand() % 2;
            T3DAnim* painAnim = (painChoice == 0) ? &torsoAnimPain1 : &torsoAnimPain2;
            if (painAnim->animRef != NULL) {
                playerCurrentPainAnim = painAnim;
                attach_anim_if_different(painAnim, &torsoSkel);
                t3d_anim_set_time(painAnim, 0.0f);
                t3d_anim_set_playing(painAnim, true);
                debugf("Playing torso pain animation %d\n", painChoice + 1);
            } else {
                // anim missing, skip the hurt state
                playerIsHurt = false;
                debugf("Warning: Torso pain animation not loaded!\n");
            }
        } else if (currentPart == PART_ARMS && armsHasAnims) {
            int painChoice = rand() % 2;
            T3DAnim* painAnim = (painChoice == 0) ? &armsAnimPain1 : &armsAnimPain2;
            if (painAnim->animRef != NULL) {
                playerCurrentPainAnim = painAnim;
                attach_anim_if_different(painAnim, &torsoSkel);
                t3d_anim_set_time(painAnim, 0.0f);
                t3d_anim_set_playing(painAnim, true);
                debugf("Playing arms pain animation %d\n", painChoice + 1);
            } else {
                // anim missing, skip the hurt state
                playerIsHurt = false;
                debugf("Warning: Arms pain animation not loaded!\n");
            }
        } else if (currentPart == PART_LEGS && fbHasAnims) {
            int painChoice = rand() % 2;
            T3DAnim* painAnim = (painChoice == 0) ? &fbAnimPain1 : &fbAnimPain2;
            if (painAnim->animRef != NULL) {
                playerCurrentPainAnim = painAnim;
                attach_anim_if_different(painAnim, &torsoSkel);
                t3d_anim_set_time(painAnim, 0.0f);
                t3d_anim_set_playing(painAnim, true);
                debugf("Playing fullbody pain animation %d\n", painChoice + 1);
            } else {
                // anim missing, skip the hurt state
                playerIsHurt = false;
                debugf("Warning: Fullbody pain animation not loaded!\n");
            }
        }
    }
}

// called from decoration callbacks; weak, multiplayer.c overrides these
__attribute__((weak)) void player_take_damage(int damage) {
    singleplayer_take_damage(damage);
}

__attribute__((weak)) void player_squash(float amount) {
    squashScale = amount;
    squashVelocity = 0.0f;
}

__attribute__((weak)) void player_knockback(float fromX, float fromZ, float strength) {
    float dx = cubeX - fromX;
    float dz = cubeZ - fromZ;
    float dist = sqrtf(dx * dx + dz * dz);
    if (dist > 0.01f) {
        dx /= dist;
        dz /= dist;
    } else {
        dx = 0.0f;
        dz = 1.0f;
    }

    float knockbackDist = strength * 4.0f;

    // substeps so we don't tunnel through walls
    const int KB_SUBSTEPS = 4;
    const float kbRadius = 8.0f;
    const float kbHeight = 30.0f;
    float stepDist = knockbackDist / KB_SUBSTEPS;

    for (int step = 0; step < KB_SUBSTEPS; step++) {
        float nextX = cubeX + dx * stepDist;
        float nextZ = cubeZ + dz * stepDist;

        float pushX = 0.0f, pushZ = 0.0f;
        bool hitWall = maploader_check_walls(&mapLoader, nextX, cubeY, nextZ,
                                              kbRadius, kbHeight, &pushX, &pushZ);
        if (hitWall) {
            nextX += pushX;
            nextZ += pushZ;
        }

        float decoPushX = 0.0f, decoPushZ = 0.0f;
        bool hitDecoWall = map_check_deco_walls(&mapRuntime, nextX, cubeY, nextZ,
                                                 kbRadius, kbHeight, &decoPushX, &decoPushZ);
        if (hitDecoWall) {
            nextX += decoPushX;
            nextZ += decoPushZ;
        }

        cubeX = nextX;
        cubeZ = nextZ;

        // stop at the wall instead of grinding into it
        if (hitWall || hitDecoWall) {
            break;
        }
    }

    playerState.velY = 2.0f;
    playerState.isGrounded = false;
}

// stomp bounce
void player_bounce(float strength) {
    playerState.velY = strength;
    playerState.isGrounded = false;
}

// adds velocity instead of teleporting
void player_push(float fromX, float fromZ, float strength) {
    float dx = cubeX - fromX;
    float dz = cubeZ - fromZ;
    float dist = sqrtf(dx * dx + dz * dz);
    if (dist > 0.01f) {
        dx /= dist;
        dz /= dist;
    } else {
        dx = 0.0f;
        dz = 1.0f;
    }
    playerState.velX += dx * strength;
    playerState.velZ += dz * strength;
}

void game_on_bolt_collected(int levelId, int boltIndex) {
    save_collect_bolt(levelId, boltIndex);
    levelBoltsCollected++;
    save_auto_save();
    trigger_screw_display(true);
    trigger_bolt_flash();
    trigger_screen_shake(3.0f);

    // last collectible -> reward popup
    int totalBolts = save_get_total_bolts_collected();
    int totalScrewg = save_get_total_screwg_collected();
    bool allBoltsCollected = (totalBolts >= TOTAL_BOLTS_IN_GAME);
    bool allScrewgCollected = (TOTAL_SCREWG_IN_GAME == 0 || totalScrewg >= TOTAL_SCREWG_IN_GAME);
    if (allBoltsCollected && allScrewgCollected && !rewardPopupActive) {
        rewardPopupActive = true;
        rewardPopupTimer = REWARD_POPUP_DURATION;
        debugf("*** ALL COLLECTIBLES FOUND! Showing reward popup ***\n");
    }
}

void game_on_screwg_collected(int levelId, int screwgIndex) {
    save_collect_screwg(levelId, screwgIndex);
    save_auto_save();
    // separate HUD from regular bolts
    trigger_golden_display(true);
    trigger_bolt_flash();
    trigger_screen_shake(5.0f);

    // last collectible -> reward popup
    int totalBolts = save_get_total_bolts_collected();
    int totalScrewg = save_get_total_screwg_collected();
    bool allBoltsCollected = (totalBolts >= TOTAL_BOLTS_IN_GAME);
    bool allScrewgCollected = (TOTAL_SCREWG_IN_GAME == 0 || totalScrewg >= TOTAL_SCREWG_IN_GAME);
    if (allBoltsCollected && allScrewgCollected && !rewardPopupActive) {
        rewardPopupActive = true;
        rewardPopupTimer = REWARD_POPUP_DURATION;
        debugf("*** ALL COLLECTIBLES FOUND! Showing reward popup ***\n");
    }
}

// torso pickup dialogue cutscene
static bool g_cutsceneActive = false;
static bool g_cutsceneShowingDialogue = false;

// freezes gameplay and explains the torso controls
void game_start_torso_cutscene(void) {
    debugf("Starting torso tutorial cutscene\n");

    g_cutsceneActive = true;
    g_cutsceneShowingDialogue = true;

    dialogue_queue_clear(&dialogueBox);
    dialogue_queue_add(&dialogueBox, "You found your TORSO!", "SYSTEM");
    dialogue_queue_add(&dialogueBox, "Hold A to CHARGE your jump. The longer you charge, the farther you'll go!", "TORSO");
    dialogue_queue_add(&dialogueBox, "Use the analog stick while charging to AIM your jump direction.", "TORSO");
    dialogue_queue_add(&dialogueBox, "Release A to LAUNCH! You can jump over large gaps this way.", "TORSO");
    dialogue_queue_add(&dialogueBox, "Quick tap A for a small HOP. Good for precise platforming!", "TORSO");

    dialogue_queue_start(&dialogueBox);

    currentPart = PART_TORSO;

    trigger_bolt_flash();
    trigger_screen_shake(5.0f);
}

static void game_check_cutscene_end(void) {
    if (g_cutsceneActive && g_cutsceneShowingDialogue) {
        if (!dialogue_is_active(&dialogueBox) && !dialogue_has_queued(&dialogueBox)) {
            debugf("Torso cutscene complete, resuming gameplay\n");
            g_cutsceneActive = false;
            g_cutsceneShowingDialogue = false;
        }
    }
}

bool game_is_cutscene_active(void) {
    return g_cutsceneActive;
}

// pause menu -> Restart
void game_restart_level(void) {
    debugf("Restarting level %d\n", currentLevel);

    // full restart, drop the checkpoint
    g_checkpointActive = false;
    g_checkpointX = 0.0f;
    g_checkpointY = 0.0f;
    g_checkpointZ = 0.0f;

    playerHealth = maxPlayerHealth;
    playerIsDead = false;
    playerIsHurt = false;
    playerHurtAnimTime = 0.0f;
    playerCurrentPainAnim = NULL;
    playerInvincibilityTimer = 0.0f;
    playerInvincibilityFlashFrame = 0;

    // buttons, lasers, moving platforms etc
    activation_reset_all();

    playerDeathTimer = 0.0f;
    fadeAlpha = 0.0f;
    playerIsRespawning = false; g_playerIsRespawning = false;
    playerRespawnDelayTimer = 0.0f;
    isTransitioning = false;
    transitionTimer = 0.0f;
    irisActive = false;
    irisRadius = 400.0f;

    playerState.velX = 0.0f;
    playerState.velY = 0.0f;
    playerState.velZ = 0.0f;
    playerState.isGrounded = false;
    playerState.isOnSlope = false;
    playerState.isSliding = false;
    playerState.currentJumps = 0;
    playerState.canMove = true;
    playerState.canRotate = true;
    playerState.canJump = true;

    isCharging = false;
    isJumping = false;
    isLanding = false;
    jumpAnimPaused = false;
    jumpChargeTime = 0.0f;
    jumpComboCount = 0;
    jumpComboTimer = 0.0f;
    idleFrames = 0;

    rspq_wait();
    map_clear_decorations(&mapRuntime);
    level_load(currentLevel, &mapLoader, &mapRuntime);
    mapRuntime.mapLoader = &mapLoader;  // turret raycasts need it

    game_clear_fog_override();

    init_lighting_state(currentLevel);

    currentPart = (RobotParts)level_get_body_part(currentLevel);

    for (int i = 0; i < mapRuntime.decoCount; i++) {
        DecoInstance* deco = &mapRuntime.decorations[i];
        if (deco->type == DECO_PLAYERSPAWN && deco->active) {
            cubeX = deco->posX;
            cubeY = deco->posY;
            cubeZ = deco->posZ;
            // avoid interpolation jitter
            prevCubeX = cubeX;
            prevCubeY = cubeY;
            prevCubeZ = cubeZ;
            renderCubeX = cubeX;
            renderCubeY = cubeY;
            renderCubeZ = cubeZ;
            debugf("Player respawned at: (%.1f, %.1f, %.1f)\n", cubeX, cubeY, cubeZ);
            break;
        }
    }

    if (replay_is_recording()) {
        replay_stop_recording(false);
    }
    replay_start_recording(currentLevel, cubeX, cubeY, cubeZ);
    debugf("Auto-recording restarted at (%.1f, %.1f, %.1f)\n", cubeX, cubeY, cubeZ);

    debugf("Level %d restarted\n", currentLevel);
}

static void show_pause_menu(void);
static void show_options_menu(void);

// update labels in place, same as menu_scene.c
static void update_options_volume_labels(void) {
    snprintf(optionsMenu.options[0], UI_MAX_OPTION_LENGTH, "Music Volume: %d", save_get_music_volume());
    snprintf(optionsMenu.options[1], UI_MAX_OPTION_LENGTH, "SFX Volume: %d", save_get_sfx_volume());
}

static void on_options_leftright(int value) {
    int direction;
    int index = option_decode_leftright(value, &direction);

    if (index == 0) {
        int vol = save_get_music_volume() + direction;
        if (vol < 0) vol = 0;
        if (vol > 10) vol = 10;
        save_set_music_volume(vol);
        update_options_volume_labels();
    } else if (index == 1) {
        int vol = save_get_sfx_volume() + direction;
        if (vol < 0) vol = 0;
        if (vol > 10) vol = 10;
        save_set_sfx_volume(vol);
        update_options_volume_labels();
        // test blip so you can hear the new volume
        ui_play_hover_sound();
    }
    // labels are updated in place, no need to rebuild the menu
}

static void on_options_select(int choice) {
    if (choice == 2) {
        save_write_settings();
        // isInOptionsMenu clears when the menu closes, then update reopens the pause menu
    }
    // volume rows use left/right, select does nothing
}

static void on_options_cancel(int choice) {
    (void)choice;
    save_write_settings();
    // see on_options_select
}

static void on_pause_menu_select(int choice) {
    switch (choice) {
        case 0:
            isPaused = false;
            hide_health_display();
            hide_screw_display();
            hide_golden_display();
            level_banner_unpause(&levelBanner);
            break;
        case 1:
            show_options_menu();
            break;
        case 2:
            isPaused = false;
            level_banner_unpause(&levelBanner);
            game_restart_level();
            break;
        case 3:
            // throw away any recording
            if (replay_is_recording()) {
                replay_stop_recording(false);
            }
            save_force_save();
            level_stop_music();
            isPaused = false;
            level_banner_unpause(&levelBanner);
            // iris out, scene change happens once it's closed
            isQuittingToMenu = true;
            irisActive = true;
            irisRadius = 400.0f;
            irisCenterX = 160.0f;
            irisCenterY = 120.0f;
            menuStartWithIrisOpen = true;
            break;
    }
}

static void show_options_menu(void) {
    if (!optionsMenuInitialized) {
        option_init(&optionsMenu);
        optionsMenuInitialized = true;
    }

    char musicLabel[32], sfxLabel[32];
    snprintf(musicLabel, sizeof(musicLabel), "Music Volume: %d", save_get_music_volume());
    snprintf(sfxLabel, sizeof(sfxLabel), "SFX Volume: %d", save_get_sfx_volume());

    option_set_title(&optionsMenu, "Options");
    option_add(&optionsMenu, musicLabel);
    option_add(&optionsMenu, sfxLabel);
    option_add(&optionsMenu, "Back");

    option_set_leftright(&optionsMenu, on_options_leftright);
    option_show(&optionsMenu, on_options_select, on_options_cancel);
    isInOptionsMenu = true;
}

static void show_pause_menu(void) {
    if (!pauseMenuInitialized) {
        option_init(&pauseMenu);
        pauseMenuInitialized = true;
    }

    option_set_title(&pauseMenu, "PAUSED");
    option_add(&pauseMenu, "Resume");
    option_add(&pauseMenu, "Options");
    option_add(&pauseMenu, "Restart Level");
    option_add(&pauseMenu, "Save & Quit");
    option_show(&pauseMenu, on_pause_menu_select, NULL);
    isPaused = true;
    isInOptionsMenu = false;
    trigger_health_display(false);  // Show health without flash when paused
    trigger_screw_display(false);   // Show bolt counter without auto-hide when paused
    trigger_golden_display(false);  // Show golden screw counter without auto-hide when paused
    level_banner_pause(&levelBanner);  // Show level name banner when paused

    // clear buffered inputs so nothing fires on unpause
    jumpBufferTimer = 0.0f;
    wallJumpInputBuffer = 0;
    coyoteTimer = 0.0f;
}

void game_show_level_complete(void) {
    int totalBoltsInLevel = get_level_bolt_count(currentLevel);
    level_complete_set_data(currentLevel, levelBoltsCollected, totalBoltsInLevel, levelDeaths, levelTime);
    change_scene(LEVEL_COMPLETE);
}

// Celebration

static void celebrate_spawn_firework(void) {
    for (int i = 0; i < MAX_CELEBRATE_FIREWORKS; i++) {
        if (!celebrateFireworks[i].active) {
            celebrateFireworks[i].active = true;
            celebrateFireworks[i].exploded = false;
            // spread across the screen, -140..+140 from center
            celebrateFireworks[i].x = celebrateWorldX + (celebrate_randf() - 0.5f) * 280.0f;
            celebrateFireworks[i].y = celebrateWorldY;
            celebrateFireworks[i].z = celebrateWorldZ + (celebrate_randf() - 0.5f) * 60.0f;
            celebrateFireworks[i].velY = 150.0f + celebrate_randf() * 80.0f;  // Upward velocity
            celebrateFireworks[i].colorIdx = celebrate_rand() % NUM_CELEBRATE_COLORS;
            break;
        }
    }
}

static void celebrate_explode_firework(CelebrateFirework* fw) {
    fw->exploded = true;
    fw->active = false;

    int sparksToSpawn = 8 + (celebrate_rand() % 6);  // 8-14 sparks
    for (int i = 0; i < sparksToSpawn; i++) {
        for (int j = 0; j < MAX_CELEBRATE_SPARKS; j++) {
            if (!celebrateSparks[j].active) {
                float theta = celebrate_randf() * 6.283f;  // Angle around Y
                float phi = celebrate_randf() * 3.14159f;  // Angle from vertical
                float speed = 40.0f + celebrate_randf() * 40.0f;
                celebrateSparks[j].active = true;
                celebrateSparks[j].x = fw->x;
                celebrateSparks[j].y = fw->y;
                celebrateSparks[j].z = fw->z;
                celebrateSparks[j].velX = sinf(phi) * cosf(theta) * speed;
                celebrateSparks[j].velY = cosf(phi) * speed;
                celebrateSparks[j].velZ = sinf(phi) * sinf(theta) * speed;
                celebrateSparks[j].maxLife = 0.5f + celebrate_randf() * 0.5f;
                celebrateSparks[j].life = celebrateSparks[j].maxLife;
                celebrateSparks[j].colorIdx = fw->colorIdx;
                break;
            }
        }
    }
}

static void start_celebration(float worldX, float worldY, float worldZ, int targetLevel, int targetSpawn) {
    celebratePhase = CELEBRATE_FIREWORKS;
    celebrateTimer = 0.0f;
    celebrateFireworkSpawnTimer = 0.0f;
    celebrateWorldX = worldX;
    celebrateWorldY = worldY;
    celebrateWorldZ = worldZ;
    celebrateBlinkTimer = 0;
    celebrateRng = 54321 + (uint32_t)(levelTime * 1000);

    targetTransitionLevel = targetLevel;
    targetTransitionSpawn = targetSpawn;

    playerState.velX = 0.0f;
    playerState.velY = 0.0f;
    playerState.velZ = 0.0f;

    for (int i = 0; i < MAX_CELEBRATE_FIREWORKS; i++) {
        celebrateFireworks[i].active = false;
        celebrateFireworks[i].exploded = false;
    }
    for (int i = 0; i < MAX_CELEBRATE_SPARKS; i++) {
        celebrateSparks[i].active = false;
    }

    save_complete_level(currentLevel);

    uint16_t completionTime = (uint16_t)levelTime;
    uint16_t currentBest = save_get_best_time(currentLevel);
    bool isNewBestTime = (currentBest == 0 || completionTime < currentBest);

    if (isNewBestTime) {
        save_update_best_time(currentLevel, completionTime);
    }

    // rank uses all bolts for this level (saved + this run), so replays can still
    // get an S after the bolts are already collected
    int totalBolts = get_level_bolt_count(currentLevel);
    int savedLevelBolts = save_get_level_bolts_collected(currentLevel);
    int effectiveBoltsCollected = savedLevelBolts;  // Already includes bolts from this run
    celebrateRank = calculate_level_rank(levelDeaths, effectiveBoltsCollected, totalBolts, levelTime);
    save_update_best_rank(currentLevel, celebrateRank);

    // only keep the replay if it's a new best
    if (replay_is_recording()) {
        bool shouldSaveGhost = isNewBestTime;
        // dev: dump replay as C for the demo system
        replay_dump_as_code(currentLevel);
        replay_stop_recording(shouldSaveGhost);
    }

    save_auto_save();

    debugf("Started celebration at (%.1f, %.1f, %.1f) for transition to Level %d\n",
           worldX, worldY, worldZ, targetLevel);
}

static void update_celebration(float deltaTime) {
    if (celebratePhase == CELEBRATE_INACTIVE) return;

    celebrateTimer += deltaTime;
    celebrateBlinkTimer++;
    if (celebrateBlinkTimer >= UI_BLINK_RATE * 2) {
        celebrateBlinkTimer = 0;
    }

    if (celebratePhase == CELEBRATE_FIREWORKS) {
        celebrateFireworkSpawnTimer += deltaTime;
        if (celebrateFireworkSpawnTimer >= CELEBRATE_FIREWORK_INTERVAL) {
            celebrateFireworkSpawnTimer = 0.0f;
            celebrate_spawn_firework();
        }

        for (int i = 0; i < MAX_CELEBRATE_FIREWORKS; i++) {
            if (celebrateFireworks[i].active && !celebrateFireworks[i].exploded) {
                celebrateFireworks[i].y += celebrateFireworks[i].velY * deltaTime;
                celebrateFireworks[i].velY -= 120.0f * deltaTime;  // Gravity slowing it

                // explode near the apex
                if (celebrateFireworks[i].velY <= 20.0f ||
                    celebrateFireworks[i].y > celebrateWorldY + 150.0f) {
                    celebrate_explode_firework(&celebrateFireworks[i]);
                }
            }
        }

        for (int i = 0; i < MAX_CELEBRATE_SPARKS; i++) {
            if (celebrateSparks[i].active) {
                celebrateSparks[i].x += celebrateSparks[i].velX * deltaTime;
                celebrateSparks[i].y += celebrateSparks[i].velY * deltaTime;
                celebrateSparks[i].z += celebrateSparks[i].velZ * deltaTime;
                celebrateSparks[i].velY -= 80.0f * deltaTime;  // Gravity
                celebrateSparks[i].life -= deltaTime;

                if (celebrateSparks[i].life <= 0.0f) {
                    celebrateSparks[i].active = false;
                }
            }
        }

        if (celebrateTimer >= CELEBRATE_FIREWORK_DURATION) {
            celebratePhase = CELEBRATE_UI_SHOWING;
            debugf("Fireworks done, showing level complete UI\n");
        }
    }
    else if (celebratePhase == CELEBRATE_UI_SHOWING) {
        // keep sparks moving
        for (int i = 0; i < MAX_CELEBRATE_SPARKS; i++) {
            if (celebrateSparks[i].active) {
                celebrateSparks[i].x += celebrateSparks[i].velX * deltaTime;
                celebrateSparks[i].y += celebrateSparks[i].velY * deltaTime;
                celebrateSparks[i].z += celebrateSparks[i].velZ * deltaTime;
                celebrateSparks[i].velY -= 80.0f * deltaTime;  // Gravity
                celebrateSparks[i].life -= deltaTime;

                if (celebrateSparks[i].life <= 0.0f) {
                    celebrateSparks[i].active = false;
                }
            }
        }

        celebrateFireworkSpawnTimer += deltaTime;
        if (celebrateFireworkSpawnTimer >= CELEBRATE_FIREWORK_INTERVAL) {
            celebrateFireworkSpawnTimer = 0.0f;
            celebrate_spawn_firework();
        }

        for (int i = 0; i < MAX_CELEBRATE_FIREWORKS; i++) {
            if (celebrateFireworks[i].active && !celebrateFireworks[i].exploded) {
                celebrateFireworks[i].y += celebrateFireworks[i].velY * deltaTime;
                celebrateFireworks[i].velY -= 120.0f * deltaTime;

                if (celebrateFireworks[i].velY <= 20.0f ||
                    celebrateFireworks[i].y > celebrateWorldY + 150.0f) {
                    celebrate_explode_firework(&celebrateFireworks[i]);
                }
            }
        }

        // A = continue, B = back to menu
        joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        if (pressed.a || pressed.b) {
            celebrateReturnToMenu = pressed.b;
            celebratePhase = CELEBRATE_DONE;
            if (rankSprite != NULL) {
                sprite_free(rankSprite);
                rankSprite = NULL;
                rankSpriteChar = 0;
            }
            irisActive = true;
            irisRadius = 400.0f;  // Start large
            irisCenterX = 160.0f;
            irisCenterY = 120.0f;
            irisPaused = false;
            irisPauseTimer = 0.0f;
            ui_play_press_a_sound();
            if (celebrateReturnToMenu) {
                debugf("B pressed, returning to menu\n");
            } else {
                debugf("A pressed, starting iris transition to Level %d\n", targetTransitionLevel);
            }
        }
    }
    else if (celebratePhase == CELEBRATE_DONE) {
        if (irisActive && irisRadius > 0.0f) {
            if (irisPaused) {
                // hold the small circle for a beat
                irisPauseTimer += deltaTime;
                if (irisPauseTimer >= IRIS_PAUSE_DURATION) {
                    irisPaused = false;
                }
            } else if (irisRadius > IRIS_PAUSE_RADIUS && !irisPaused && irisPauseTimer == 0.0f) {
                float shrinkSpeed = irisRadius * 0.06f;
                if (shrinkSpeed < 3.0f) shrinkSpeed = 3.0f;
                irisRadius -= shrinkSpeed;

                if (irisRadius <= IRIS_PAUSE_RADIUS) {
                    irisRadius = IRIS_PAUSE_RADIUS;
                    irisPaused = true;
                    irisPauseTimer = 0.0f;
                }
            } else if (irisRadius > 0.0f) {
                float shrinkSpeed = irisRadius * 0.12f;
                if (shrinkSpeed < 2.0f) shrinkSpeed = 2.0f;
                irisRadius -= shrinkSpeed;
                if (irisRadius < 0.0f) irisRadius = 0.0f;
            }
        }

        // iris closed: load the next level or go back to the menu
        if (irisRadius <= 0.0f) {
            if (g_replayMode) {
                debugf("Replay complete, returning to menu\n");
                replay_stop_playback();
                g_replayMode = false;
                celebratePhase = CELEBRATE_INACTIVE;
                isTransitioning = false;
                irisActive = false;
                change_scene(MENU_SCENE);
                return;
            }

            if (celebrateReturnToMenu) {
                debugf("Returning to menu (user choice)\n");
                celebratePhase = CELEBRATE_INACTIVE;
                isTransitioning = false;
                irisActive = false;
                celebrateReturnToMenu = false;
                change_scene(MENU_SCENE);
                return;
            }

            // first time into level 2: play CS2 first (once per save)
            bool isEnteringLevel2 = (targetTransitionLevel == LEVEL_2);

            if (isEnteringLevel2 && !cs2Playing && !save_has_watched_cs2()) {
                debugf("Entering Level 2, playing CS2 cutscene intro\n");
                save_mark_cs2_watched();
                celebratePhase = CELEBRATE_CS2_SLIDESHOW;
                cs2Playing = true;
                cs2CurrentFrame = 0;
                cs2FrameTimer = 0.0f;
                cs2_load_frame(0);
                return;
            }

            debugf("Iris closed, loading level %d...\n", targetTransitionLevel);

            // selectedLevelID too, pickups read it
            currentLevel = (LevelID)targetTransitionLevel;
            selectedLevelID = targetTransitionLevel;

            playerState.velX = 0.0f;
            playerState.velY = 0.0f;
            playerState.velZ = 0.0f;
            playerState.isGrounded = false;
            playerState.canMove = true;
            playerState.canRotate = true;
            playerState.canJump = true;

            playerHealth = maxPlayerHealth;
            activation_reset_all();

            isCharging = false;
            isJumping = false;
            isLanding = false;
            jumpAnimPaused = false;
            jumpChargeTime = 0.0f;
            idleFrames = 0;
            playingFidget = false;
            fidgetPlayTime = 0.0f;

            rspq_wait();
            map_runtime_free(&mapRuntime);
            maploader_free(&mapLoader);
            collision_loader_free_all();  // Free collision meshes to prevent stale pointer reuse

            game_clear_fog_override();

            maploader_init(&mapLoader, FB_COUNT, VISIBILITY_RANGE);
            map_runtime_init(&mapRuntime, FB_COUNT, VISIBILITY_RANGE);
            currentlyAttachedAnim = NULL;
            level_load(currentLevel, &mapLoader, &mapRuntime);
            mapRuntime.mapLoader = &mapLoader;  // turret raycasts need it

            init_lighting_state(currentLevel);

            // reload the player model if the body part changes
            RobotParts oldPart = currentPart;
            RobotParts newPart = (RobotParts)level_get_body_part(currentLevel);

            if (oldPart != newPart || torsoModel == NULL) {
                debugf("Body part changed from %d to %d, reloading model\n", oldPart, newPart);

                if (torsoModel) {
                    currentlyAttachedAnim = NULL;
                    if (torsoHasAnims) {
                        t3d_anim_destroy(&torsoAnimIdle); torsoAnimIdle.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimWalk); torsoAnimWalk.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimWalkSlow); torsoAnimWalkSlow.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimJumpCharge); torsoAnimJumpCharge.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimJumpLaunch); torsoAnimJumpLaunch.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimJumpDouble); torsoAnimJumpDouble.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimJumpTriple); torsoAnimJumpTriple.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimJumpLand); torsoAnimJumpLand.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimWait); torsoAnimWait.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimPain1); torsoAnimPain1.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimPain2); torsoAnimPain2.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimDeath); torsoAnimDeath.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimSlideFront); torsoAnimSlideFront.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimSlideFrontRecover); torsoAnimSlideFrontRecover.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimSlideBack); torsoAnimSlideBack.animRef = NULL;
                        t3d_anim_destroy(&torsoAnimSlideBackRecover); torsoAnimSlideBackRecover.animRef = NULL;
                        torsoHasAnims = false;
                    }
                    if (armsHasAnims) {
                        t3d_anim_destroy(&armsAnimIdle); armsAnimIdle.animRef = NULL;
                        t3d_anim_destroy(&armsAnimWalk1); armsAnimWalk1.animRef = NULL;
                        t3d_anim_destroy(&armsAnimWalk2); armsAnimWalk2.animRef = NULL;
                        t3d_anim_destroy(&armsAnimJump); armsAnimJump.animRef = NULL;
                        t3d_anim_destroy(&armsAnimJumpLand); armsAnimJumpLand.animRef = NULL;
                        t3d_anim_destroy(&armsAnimAtkSpin); armsAnimAtkSpin.animRef = NULL;
                        t3d_anim_destroy(&armsAnimAtkWhip); armsAnimAtkWhip.animRef = NULL;
                        t3d_anim_destroy(&armsAnimDeath); armsAnimDeath.animRef = NULL;
                        t3d_anim_destroy(&armsAnimPain1); armsAnimPain1.animRef = NULL;
                        t3d_anim_destroy(&armsAnimPain2); armsAnimPain2.animRef = NULL;
                        t3d_anim_destroy(&armsAnimSlide); armsAnimSlide.animRef = NULL;
                        armsHasAnims = false;
                    }
                    if (fbHasAnims) {
                        t3d_anim_destroy(&fbAnimIdle); fbAnimIdle.animRef = NULL;
                        t3d_anim_destroy(&fbAnimWalk); fbAnimWalk.animRef = NULL;
                        t3d_anim_destroy(&fbAnimRun); fbAnimRun.animRef = NULL;
                        t3d_anim_destroy(&fbAnimJump); fbAnimJump.animRef = NULL;
                        t3d_anim_destroy(&fbAnimWait); fbAnimWait.animRef = NULL;
                        t3d_anim_destroy(&fbAnimCrouch); fbAnimCrouch.animRef = NULL;
                        t3d_anim_destroy(&fbAnimCrouchJump); fbAnimCrouchJump.animRef = NULL;
                        t3d_anim_destroy(&fbAnimCrouchJumpHover); fbAnimCrouchJumpHover.animRef = NULL;
                        t3d_anim_destroy(&fbAnimLongJump); fbAnimLongJump.animRef = NULL;
                        t3d_anim_destroy(&fbAnimDeath); fbAnimDeath.animRef = NULL;
                        t3d_anim_destroy(&fbAnimPain1); fbAnimPain1.animRef = NULL;
                        t3d_anim_destroy(&fbAnimPain2); fbAnimPain2.animRef = NULL;
                        t3d_anim_destroy(&fbAnimSlide); fbAnimSlide.animRef = NULL;
                        t3d_anim_destroy(&fbAnimSpinAir); fbAnimSpinAir.animRef = NULL;
                        t3d_anim_destroy(&fbAnimSpinAtk); fbAnimSpinAtk.animRef = NULL;
                        t3d_anim_destroy(&fbAnimSpinCharge); fbAnimSpinCharge.animRef = NULL;
                        t3d_anim_destroy(&fbAnimRunNinja); fbAnimRunNinja.animRef = NULL;
                        t3d_anim_destroy(&fbAnimCrouchAttack); fbAnimCrouchAttack.animRef = NULL;
                        fbHasAnims = false;
                    }
                    t3d_skeleton_destroy(&torsoSkelBlend);
                    t3d_skeleton_destroy(&torsoSkel);
                    t3d_model_free(torsoModel);
                    torsoModel = NULL;
                }

                currentPart = newPart;
                const char* modelPath = get_body_part_model_path(currentPart);
                debugf("Loading player model for part %d: %s\n", currentPart, modelPath);
                torsoModel = t3d_model_load(modelPath);

                if (torsoModel) {
                    torsoSkel = t3d_skeleton_create(torsoModel);
                    torsoSkelBlend = t3d_skeleton_clone(&torsoSkel, false);

                    if (currentPart == PART_TORSO || currentPart == PART_HEAD) {
                        torsoAnimIdle = t3d_anim_create(torsoModel, "torso_idle");
                        t3d_anim_set_looping(&torsoAnimIdle, true);
                        t3d_anim_attach(&torsoAnimIdle, &torsoSkel);
                        t3d_anim_set_playing(&torsoAnimIdle, true);

                        torsoAnimWalk = t3d_anim_create(torsoModel, "torso_walk_fast");
                        t3d_anim_attach(&torsoAnimWalk, &torsoSkelBlend);
                        t3d_anim_set_looping(&torsoAnimWalk, true);
                        t3d_anim_set_playing(&torsoAnimWalk, true);

                        torsoAnimWalkSlow = t3d_anim_create(torsoModel, "torso_walk_slow");
                        t3d_anim_attach(&torsoAnimWalkSlow, &torsoSkelBlend);
                        t3d_anim_set_looping(&torsoAnimWalkSlow, true);
                        t3d_anim_set_playing(&torsoAnimWalkSlow, true);

                        torsoAnimJumpCharge = t3d_anim_create(torsoModel, "torso_jump_charge");
                        t3d_anim_set_looping(&torsoAnimJumpCharge, false);

                        torsoAnimJumpLaunch = t3d_anim_create(torsoModel, "torso_jump_launch");
                        t3d_anim_set_looping(&torsoAnimJumpLaunch, false);

                        torsoAnimJumpDouble = t3d_anim_create(torsoModel, "torso_double");
                        t3d_anim_set_looping(&torsoAnimJumpDouble, false);

                        torsoAnimJumpTriple = t3d_anim_create(torsoModel, "torso_tripple");
                        t3d_anim_set_looping(&torsoAnimJumpTriple, false);

                        currentLaunchAnim = &torsoAnimJumpLaunch;

                        torsoAnimJumpLand = t3d_anim_create(torsoModel, "torso_jump_land");
                        t3d_anim_set_looping(&torsoAnimJumpLand, false);

                        torsoAnimWait = t3d_anim_create(torsoModel, "torso_wait");
                        t3d_anim_set_looping(&torsoAnimWait, false);

                        torsoAnimPain1 = t3d_anim_create(torsoModel, "torso_pain_1");
                        t3d_anim_set_looping(&torsoAnimPain1, false);

                        torsoAnimPain2 = t3d_anim_create(torsoModel, "torso_pain_2");
                        t3d_anim_set_looping(&torsoAnimPain2, false);

                        torsoAnimDeath = t3d_anim_create(torsoModel, "torso_death");
                        t3d_anim_set_looping(&torsoAnimDeath, false);

                        torsoAnimSlideFront = t3d_anim_create(torsoModel, "torso_slide_front");
                        t3d_anim_set_looping(&torsoAnimSlideFront, false);

                        torsoAnimSlideFrontRecover = t3d_anim_create(torsoModel, "torso_slide_front_recover");
                        t3d_anim_set_looping(&torsoAnimSlideFrontRecover, false);

                        torsoAnimSlideBack = t3d_anim_create(torsoModel, "torso_slide_back");
                        t3d_anim_set_looping(&torsoAnimSlideBack, false);

                        torsoAnimSlideBackRecover = t3d_anim_create(torsoModel, "torso_slide_back_recover");
                        t3d_anim_set_looping(&torsoAnimSlideBackRecover, false);

                        torsoHasAnims = true;
                        debugf("Loaded Torso model with animations for level transition\n");
                    } else if (currentPart == PART_ARMS) {
                        armsAnimIdle = t3d_anim_create(torsoModel, "arms_idle");
                        t3d_anim_set_looping(&armsAnimIdle, true);
                        t3d_anim_attach(&armsAnimIdle, &torsoSkel);
                        t3d_anim_set_playing(&armsAnimIdle, true);

                        armsAnimWalk1 = t3d_anim_create(torsoModel, "arms_walk_1");
                        t3d_anim_attach(&armsAnimWalk1, &torsoSkelBlend);
                        t3d_anim_set_looping(&armsAnimWalk1, true);
                        t3d_anim_set_playing(&armsAnimWalk1, true);

                        armsAnimWalk2 = t3d_anim_create(torsoModel, "arms_walk_2");
                        t3d_anim_set_looping(&armsAnimWalk2, true);

                        armsAnimJump = t3d_anim_create(torsoModel, "arms_jump");
                        t3d_anim_set_looping(&armsAnimJump, false);

                        armsAnimJumpLand = t3d_anim_create(torsoModel, "arms_jump_land");
                        t3d_anim_set_looping(&armsAnimJumpLand, false);

                        armsAnimAtkSpin = t3d_anim_create(torsoModel, "arms_atk_spin");
                        t3d_anim_set_looping(&armsAnimAtkSpin, false);

                        armsAnimAtkWhip = t3d_anim_create(torsoModel, "arms_atk_whip");
                        t3d_anim_set_looping(&armsAnimAtkWhip, false);

                        armsAnimDeath = t3d_anim_create(torsoModel, "arms_death");
                        t3d_anim_set_looping(&armsAnimDeath, false);

                        armsAnimPain1 = t3d_anim_create(torsoModel, "arms_pain_1");
                        t3d_anim_set_looping(&armsAnimPain1, false);

                        armsAnimPain2 = t3d_anim_create(torsoModel, "arms_pain_2");
                        t3d_anim_set_looping(&armsAnimPain2, false);

                        armsAnimSlide = t3d_anim_create(torsoModel, "arms_slide");
                        t3d_anim_set_looping(&armsAnimSlide, true);

                        armsHasAnims = armsAnimIdle.animRef && armsAnimWalk1.animRef && armsAnimAtkSpin.animRef;
                        debugf("Arms mode animations loaded: %s\n", armsHasAnims ? "OK" : "MISSING");
                    } else if (currentPart == PART_LEGS) {
                        debugf("Loading fullbody animations (runtime)...\n");

                        fbAnimIdle = t3d_anim_create(torsoModel, "fb_idle");
                        t3d_anim_set_looping(&fbAnimIdle, true);
                        t3d_anim_attach(&fbAnimIdle, &torsoSkel);
                        t3d_anim_set_playing(&fbAnimIdle, true);

                        fbAnimWalk = t3d_anim_create(torsoModel, "fb_walk");
                        t3d_anim_attach(&fbAnimWalk, &torsoSkelBlend);
                        t3d_anim_set_looping(&fbAnimWalk, true);
                        t3d_anim_set_playing(&fbAnimWalk, true);

                        fbAnimRun = t3d_anim_create(torsoModel, "fb_run");
                        t3d_anim_set_looping(&fbAnimRun, true);

                        fbAnimJump = t3d_anim_create(torsoModel, "fb_jump");
                        t3d_anim_set_looping(&fbAnimJump, false);

                        fbAnimWait = t3d_anim_create(torsoModel, "fb_wait");
                        t3d_anim_set_looping(&fbAnimWait, false);

                        fbAnimCrouch = t3d_anim_create(torsoModel, "fb_crouch");
                        t3d_anim_set_looping(&fbAnimCrouch, true);

                        fbAnimCrouchJump = t3d_anim_create(torsoModel, "fb_crouch_jump");
                        t3d_anim_set_looping(&fbAnimCrouchJump, false);

                        fbAnimCrouchJumpHover = t3d_anim_create(torsoModel, "fb_crouch_jump_hover");
                        t3d_anim_set_looping(&fbAnimCrouchJumpHover, true);

                        fbAnimLongJump = t3d_anim_create(torsoModel, "fb_long_jump");
                        t3d_anim_set_looping(&fbAnimLongJump, false);

                        fbAnimDeath = t3d_anim_create(torsoModel, "fb_death");
                        t3d_anim_set_looping(&fbAnimDeath, false);

                        fbAnimPain1 = t3d_anim_create(torsoModel, "fb_pain_1");
                        t3d_anim_set_looping(&fbAnimPain1, false);

                        fbAnimPain2 = t3d_anim_create(torsoModel, "fb_pain_2");
                        t3d_anim_set_looping(&fbAnimPain2, false);

                        fbAnimSlide = t3d_anim_create(torsoModel, "fb_slide");
                        t3d_anim_set_looping(&fbAnimSlide, true);

                        fbAnimSpinAir = t3d_anim_create(torsoModel, "fb_spin_air");
                        t3d_anim_set_looping(&fbAnimSpinAir, false);

                        fbAnimSpinAtk = t3d_anim_create(torsoModel, "fb_spin_atk");
                        t3d_anim_set_looping(&fbAnimSpinAtk, false);

                        fbAnimSpinCharge = t3d_anim_create(torsoModel, "fb_spin_charge");
                        t3d_anim_set_looping(&fbAnimSpinCharge, true);

                        fbAnimRunNinja = t3d_anim_create(torsoModel, "fb_run_ninja");
                        t3d_anim_set_looping(&fbAnimRunNinja, true);

                        fbAnimCrouchAttack = t3d_anim_create(torsoModel, "fb_crouch_attack");
                        t3d_anim_set_looping(&fbAnimCrouchAttack, false);

                        fbHasAnims = fbAnimIdle.animRef && fbAnimWalk.animRef && fbAnimJump.animRef;
                        debugf("Fullbody mode animations loaded: %s\n", fbHasAnims ? "OK" : "MISSING");
                    }
                }

                isCharging = false;
                isJumping = false;
                isLanding = false;
                jumpAnimPaused = false;
                jumpChargeTime = 0.0f;
                armsIsSpinning = false;
                armsIsWhipping = false;
                armsSpinTime = 0.0f;
                armsWhipTime = 0.0f;
            } else {
                // same body part, just go back to idle
                currentPart = newPart;
                if (currentPart == PART_TORSO && torsoHasAnims && torsoAnimIdle.animRef != NULL) {
                    t3d_anim_attach(&torsoAnimIdle, &torsoSkel);
                    t3d_anim_set_time(&torsoAnimIdle, 0.0f);
                    t3d_anim_set_playing(&torsoAnimIdle, true);
                    t3d_anim_update(&torsoAnimIdle, 0.0f);
                    if (skeleton_is_valid(&torsoSkel)) {
                        t3d_skeleton_update(&torsoSkel);
                    }
                } else if (currentPart == PART_ARMS && armsHasAnims && armsAnimIdle.animRef != NULL) {
                    t3d_anim_attach(&armsAnimIdle, &torsoSkel);
                    t3d_anim_set_time(&armsAnimIdle, 0.0f);
                    t3d_anim_set_playing(&armsAnimIdle, true);
                    t3d_anim_update(&armsAnimIdle, 0.0f);
                    if (skeleton_is_valid(&torsoSkel)) {
                        t3d_skeleton_update(&torsoSkel);
                    }
                }
            }

            int spawnIndex = 0;
            bool foundSpawn = false;
            for (int i = 0; i < mapRuntime.decoCount; i++) {
                DecoInstance* deco = &mapRuntime.decorations[i];
                if (deco->type == DECO_PLAYERSPAWN && deco->active) {
                    if (spawnIndex == targetTransitionSpawn) {
                        cubeX = deco->posX;
                        cubeY = deco->posY;
                        cubeZ = deco->posZ;
                        foundSpawn = true;
                        debugf("Found spawn %d at (%.1f, %.1f, %.1f)\n",
                               targetTransitionSpawn, cubeX, cubeY, cubeZ);
                        break;
                    }
                    spawnIndex++;
                }
            }
            if (!foundSpawn) {
                const LevelData* level = ALL_LEVELS[currentLevel];
                cubeX = level->playerStartX;
                cubeY = level->playerStartY;
                cubeZ = level->playerStartZ;
            }

            float groundY = maploader_get_ground_height(&mapLoader, cubeX, cubeY + 50.0f, cubeZ);
            if (groundY > -9000.0f) {
                cubeY = groundY;
                prevCubeX = cubeX; prevCubeY = groundY; prevCubeZ = cubeZ;
                renderCubeX = cubeX; renderCubeY = groundY; renderCubeZ = cubeZ;
                playerState.isGrounded = true;
                playerState.velY = 0.0f;
                isJumping = false;
                isLanding = false;
            }

            levelTime = 0.0f;
            levelDeaths = 0;
            levelBoltsCollected = 0;

            celebratePhase = CELEBRATE_INACTIVE;
            isTransitioning = false;

            // recording is manual now (D-right)

            // reuse the respawn iris-open path
            playerIsRespawning = true; g_playerIsRespawning = true;
            playerRespawnDelayTimer = 0.5f;

            level_banner_show(&levelBanner, get_level_name_with_number(currentLevel));

            debugf("Tutorial check after transition: level=%d, part=%d\n", currentLevel, (int)currentPart);
            tutorial_check_and_show(currentLevel, (int)currentPart);
            if (tutorialActive) {
                playerState.canMove = false;
                playerState.canJump = false;
                playerState.canRotate = false;
            }

            debugf("Level %d loaded, celebration complete\n", currentLevel);
        }
    }
    else if (celebratePhase == CELEBRATE_CS2_SLIDESHOW) {
        cs2FrameTimer += 1.0f;  // one frame per update (30fps)

        float frameDuration = (float)CS2_FRAME_DURATIONS[cs2CurrentFrame];
        if (cs2FrameTimer >= frameDuration) {
            cs2FrameTimer = 0.0f;
            cs2CurrentFrame++;

            if (cs2CurrentFrame >= CS2_FRAME_COUNT) {
                // done, carry on with the level load
                debugf("=== CS2 CUTSCENE COMPLETE, loading level ===\n");
                cs2Playing = false;

                rspq_wait();
                if (cs2CurrentSprite) {
                    sprite_free(cs2CurrentSprite);
                    cs2CurrentSprite = NULL;
                }
                if (cs2NextSprite) {
                    sprite_free(cs2NextSprite);
                    cs2NextSprite = NULL;
                }

                celebratePhase = CELEBRATE_DONE;
            } else {
                cs2_advance_frame();
            }
        }
    }
}

// called from decoration callbacks
void trigger_level_transition(int targetLevel, int targetSpawn) {
    if (targetLevel < 0 || targetLevel >= LEVEL_COUNT) {
        debugf("ERROR: Invalid target level %d\n", targetLevel);
        return;
    }

    if (isTransitioning || celebratePhase != CELEBRATE_INACTIVE) {
        return;
    }

    // demo mode: just flag the goal, demo_scene.c starts the next demo
    if (g_demoMode) {
        debugf("Demo: Goal reached, signaling demo_scene\n");
        g_demoGoalReached = true;
        return;
    }

    debugf("Triggering level celebration -> Level %d, Spawn %d\n", targetLevel, targetSpawn);

    start_celebration(cubeX, cubeY, cubeZ, targetLevel, targetSpawn);
}

// immediate transition: wait, slide whistle, thud, Psyops logo, then load
void trigger_immediate_level_transition(int targetLevel, int targetSpawn) {
    if (targetLevel < 0 || targetLevel >= LEVEL_COUNT) {
        debugf("ERROR: Invalid target level %d\n", targetLevel);
        return;
    }

    if (isTransitioning || isPreTransitioning) {
        return;
    }

    debugf("Starting pre-transition -> Level %d, Spawn %d\n", targetLevel, targetSpawn);

    isPreTransitioning = true;
    preTransitionTimer = 0.0f;
    preTransitionTargetLevel = targetLevel;
    preTransitionTargetSpawn = targetSpawn;

    playerState.canMove = false;
    playerState.canRotate = false;
    playerState.canJump = false;
}

// called once the pre-transition finishes
static void start_actual_level_transition(void) {
    isPreTransitioning = false;
    isTransitioning = true;
    transitionTimer = 0.0f;
    targetTransitionLevel = preTransitionTargetLevel;
    targetTransitionSpawn = preTransitionTargetSpawn;
}

// interact trigger scripts
static void start_interact_script(int scriptId) {
    script_init(&activeScript);

    switch (scriptId) {
        case 1: {
            script_add_dialogue(&activeScript, "Hello there!", "NPC", -1);
            break;
        }
        case 2: {
            script_add_dialogue(&activeScript, "Welcome to this area!", NULL, -1);
            break;
        }
        default: {
            char msg[64];
            snprintf(msg, sizeof(msg), "Interact script %d not defined.", scriptId);
            script_add_dialogue(&activeScript, msg, "System", -1);
            break;
        }
    }

    script_start(&activeScript, &dialogueBox, NULL);
    scriptRunning = true;
}

void update_game_scene(void) {
    HEAP_CHECK("update_start");

    tutorialJustDismissed = false;

    frameIdx = (frameIdx + 1) % FB_COUNT;
    float deltaTime = DELTA_TIME;  // 1/30s

    // mixer runs even while paused
    uint32_t audioStart = get_ticks();
    if (audio_can_write()) {
        short *buf = audio_write_begin();
        rspq_wait();  // flush to get out of highpri mode before mixer_poll (needed with rdpq_debug)
        save_apply_volume_settings_safe();  // safe point to apply volume changes
        mixer_poll(buf, audio_get_buffer_length());
        audio_write_end();
    }
    g_audioTicks += get_ticks() - audioStart;

    HEAP_CHECK("post_audio");

    // runs even during hitstop and cutscenes
    update_lighting(deltaTime);

    // party fog follows the jukebox (or a debug toggle)
    static bool debugPartyMode = false;
    bool anyJukeboxPlaying = false;
    for (int i = 0; i < mapRuntime.decoCount; i++) {
        DecoInstance* inst = &mapRuntime.decorations[i];
        if (inst->active && inst->type == DECO_JUKEBOX && inst->state.jukebox.isPlaying) {
            anyJukeboxPlaying = true;
            break;
        }
    }
    // debug: C-down + C-up toggles party fog without a jukebox
    joypad_buttons_t partyBtns = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    joypad_buttons_t partyHeld = joypad_get_buttons_held(JOYPAD_PORT_1);
    if (partyBtns.c_down && partyHeld.c_up) {
        debugPartyMode = !debugPartyMode;
        debugf("Debug party mode: %s\n", debugPartyMode ? "ON" : "OFF");
    }
    if (anyJukeboxPlaying || debugPartyMode) {
        if (partyFogIntensity < 1.0f) {
            partyFogIntensity += deltaTime * 0.15f;
            if (partyFogIntensity > 1.0f) partyFogIntensity = 1.0f;
        }
        partyFogHue += deltaTime * 30.0f;
        if (partyFogHue >= 360.0f) partyFogHue -= 360.0f;
    } else {
        if (partyFogIntensity > 0.0f) {
            partyFogIntensity -= deltaTime * 0.5f;
            if (partyFogIntensity < 0.0f) partyFogIntensity = 0.0f;
        }
    }

    // hitstop: freeze everything but the shake for a few frames
    if (hitstopTimer > 0.0f) {
        hitstopTimer -= deltaTime;
        update_screen_shake(deltaTime);
        return;
    }

    // falloff cutscene, triggered by a deco
    extern bool g_cutsceneFalloffTriggered;
    extern float g_cutsceneFalloffX, g_cutsceneFalloffY, g_cutsceneFalloffZ, g_cutsceneFalloffRotY;
    if (g_cutsceneFalloffTriggered && !cutsceneFalloffPlaying) {
        debugf("=== CUTSCENE FALLOFF STARTING ===\n");
        cutsceneFalloffPlaying = true;
        cutsceneFalloffTimer = 0.0f;
        cutsceneFalloffX = g_cutsceneFalloffX;
        cutsceneFalloffY = g_cutsceneFalloffY;
        cutsceneFalloffZ = g_cutsceneFalloffZ;
        cutsceneFalloffRotY = g_cutsceneFalloffRotY;
        cutscenePlayerHidden = true;

        playerState.canMove = false;
        playerState.canJump = false;
        playerState.canRotate = false;

        if (!cutsceneModelLoaded) {
            debugf("Loading cutscene model: rom:/Robo_cs.t3dm\n");
            rspq_wait();
            cutsceneModel = t3d_model_load("rom:/Robo_cs.t3dm");
            if (cutsceneModel) {
                cutsceneSkel = t3d_skeleton_create(cutsceneModel);
                cutsceneAnim = t3d_anim_create(cutsceneModel, "cs_1");
                t3d_anim_set_looping(&cutsceneAnim, false);
                t3d_anim_attach(&cutsceneAnim, &cutsceneSkel);
                t3d_anim_set_time(&cutsceneAnim, 0.0f);
                t3d_anim_set_playing(&cutsceneAnim, true);
                cutsceneModelLoaded = true;
                debugf("Cutscene model loaded, animation cs_1: %s\n",
                       cutsceneAnim.animRef ? "OK" : "MISSING");
            } else {
                debugf("ERROR: Failed to load cutscene model!\n");
                cutsceneFalloffPlaying = false;
                cutscenePlayerHidden = false;
            }
        } else {
            t3d_anim_set_time(&cutsceneAnim, 0.0f);
            t3d_anim_set_playing(&cutsceneAnim, true);
        }
        g_cutsceneFalloffTriggered = false;
    }

    if (cutsceneFalloffPlaying && cutsceneModelLoaded) {
        cutsceneFalloffTimer += deltaTime;
        t3d_anim_update(&cutsceneAnim, deltaTime);
        t3d_skeleton_update(&cutsceneSkel);

        if (!cutsceneAnim.isPlaying) {
            debugf("=== CUTSCENE FALLOFF COMPLETE ===\n");
            cutsceneFalloffPlaying = false;
            cutscenePlayerHidden = false;

            playerState.canMove = true;
            playerState.canJump = true;
            playerState.canRotate = true;
        }

        // player update is skipped while this plays, pause etc still run
    }

    // cutscene 2 (slideshow), triggered by a deco
    extern bool g_cs2Triggered;
    if (g_cs2Triggered && !cs2Playing) {
        debugf("=== CUTSCENE 2 (SLIDESHOW) STARTING ===\n");
        cs2Playing = true;
        cs2CurrentFrame = 0;
        cs2FrameTimer = 0.0f;

        playerState.canMove = false;
        playerState.canJump = false;
        playerState.canRotate = false;

        cs2_load_frame(0);

        g_cs2Triggered = false;
    }

    // the celebration CS2 phase updates its own copy of this
    if (cs2Playing && celebratePhase != CELEBRATE_CS2_SLIDESHOW) {
        cs2FrameTimer += 1.0f;  // one frame per update (30fps)

        float frameDuration = (float)CS2_FRAME_DURATIONS[cs2CurrentFrame];
        if (cs2FrameTimer >= frameDuration) {
            cs2FrameTimer = 0.0f;
            cs2CurrentFrame++;

            if (cs2CurrentFrame >= CS2_FRAME_COUNT) {
                debugf("=== CUTSCENE 2 COMPLETE ===\n");
                cs2Playing = false;

                rspq_wait();
                if (cs2CurrentSprite) {
                    sprite_free(cs2CurrentSprite);
                    cs2CurrentSprite = NULL;
                }
                if (cs2NextSprite) {
                    sprite_free(cs2NextSprite);
                    cs2NextSprite = NULL;
                }

                tutorial_check_and_show(currentLevel, (int)currentPart);

                // unless the tutorial just opened
                if (!tutorialActive) {
                    playerState.canMove = true;
                    playerState.canJump = true;
                    playerState.canRotate = true;
                }
            } else {
                cs2_advance_frame();
            }
        }
    }

    // cutscene 3 (ending slideshow)
    extern bool g_cs3Triggered;
    if (g_cs3Triggered && !cs3Playing) {
        debugf("=== CUTSCENE 3 (ENDING SLIDESHOW) STARTING ===\n");
        cs3Playing = true;
        cs3CurrentSegment = 0;
        cs3FrameTimer = 0.0f;

        playerState.canMove = false;
        playerState.canJump = false;
        playerState.canRotate = false;

        cs3_load_frame(0);

        g_cs3Triggered = false;
    }

    if (cs3Playing) {
        cs3FrameTimer += 1.0f;  // one frame per update (30fps)

        float segmentDuration = (float)CS3_FRAME_DURATIONS[cs3CurrentSegment];
        if (cs3FrameTimer >= segmentDuration) {
            cs3FrameTimer = 0.0f;
            cs3CurrentSegment++;

            if (cs3CurrentSegment >= CS3_SEGMENT_COUNT) {
                // done -> back to the main menu
                debugf("=== CUTSCENE 3 COMPLETE - RETURNING TO MENU ===\n");
                cs3Playing = false;

                rspq_wait();
                if (cs3CurrentSprite) {
                    sprite_free(cs3CurrentSprite);
                    cs3CurrentSprite = NULL;
                }
                if (cs3NextSprite) {
                    sprite_free(cs3NextSprite);
                    cs3NextSprite = NULL;
                }

                // level 7 has no normal transition, mark it complete here
                save_complete_level(LEVEL_7);

                change_scene(MENU_SCENE);
            } else {
                cs3_advance_frame();
            }
        }
    }

    // cutscene 4 (arms intro)
    extern bool g_cs4Triggered;
    if (g_cs4Triggered && !cs4Playing) {
        debugf("=== CUTSCENE 4 (ARMS EXPLANATION) STARTING ===\n");
        cs4Playing = true;
        cs4CurrentSegment = 0;
        cs4FrameTimer = 0.0f;

        playerState.canMove = false;
        playerState.canJump = false;
        playerState.canRotate = false;

        cs4_load_frame(0);

        g_cs4Triggered = false;
    }

    if (cs4Playing) {
        cs4FrameTimer += 1.0f;  // one frame per update (30fps)

        float segmentDuration = (float)CS4_FRAME_DURATIONS[cs4CurrentSegment];
        if (cs4FrameTimer >= segmentDuration) {
            cs4FrameTimer = 0.0f;
            cs4CurrentSegment++;

            if (cs4CurrentSegment >= CS4_SEGMENT_COUNT) {
                debugf("=== CUTSCENE 4 COMPLETE ===\n");
                cs4Playing = false;

                rspq_wait();
                if (cs4CurrentSprite) { sprite_free(cs4CurrentSprite); cs4CurrentSprite = NULL; }
                if (cs4NextSprite) { sprite_free(cs4NextSprite); cs4NextSprite = NULL; }

                playerState.canMove = true;
                playerState.canJump = true;
                playerState.canRotate = true;

                tutorial_check_and_show(currentLevel, (int)currentPart);
            } else {
                cs4_advance_frame();
            }
        }
    }

    // legs speed/invincibility buff
    if (buffSpeedTimer > 0.0f) {
        buffSpeedTimer -= deltaTime;
        if (buffSpeedTimer <= 0.0f) {
            buffSpeedTimer = 0.0f;
            buffInvincible = false;
            debugf("Speed/invincibility buff expired!\n");
        }
    }

    // buff glow flashes ~0.25s per state
    bool hasBuff = buffJumpActive || buffGlideActive || buffSpeedTimer > 0.0f;
    if (hasBuff) {
        buffFlashTimer += deltaTime;
        if (buffFlashTimer >= 0.25f) {
            buffFlashTimer = 0.0f;
            buffFlashState = !buffFlashState;
        }
    } else {
        buffFlashTimer = 0.0f;
        buffFlashState = false;
    }

    // celebration needs its own joypad poll for A/B
    if (celebratePhase != CELEBRATE_INACTIVE) {
        joypad_poll();
    }
    update_celebration(deltaTime);

    // countdown waits for pause and the iris
    if (countdown_is_active()) {
        countdown_update(deltaTime, isPaused, playerIsRespawning, irisActive);
        if (!countdown_is_active()) {
            playerState.canMove = true;
            playerState.canJump = true;
        }
    }

    // HUD animation runs even when paused
    if (healthHudY != healthHudTargetY) {
        float diff = healthHudTargetY - healthHudY;
        healthHudY += diff * HEALTH_HUD_SPEED * deltaTime;
        if (fabsf(diff) < 0.5f) {
            healthHudY = healthHudTargetY;
        }
    }
    if (healthFlashTimer > 0.0f) {
        healthFlashTimer -= deltaTime;
    }
    if (healthHudHideTimer > 0.0f) {
        healthHudHideTimer -= deltaTime;
        if (healthHudHideTimer <= 0.0f && !isPaused) {
            hide_health_display();
        }
    }

    if (screwHudX != screwHudTargetX) {
        float diff = screwHudTargetX - screwHudX;
        screwHudX += diff * SCREW_HUD_SPEED * deltaTime;
        if (fabsf(diff) < 0.5f) {
            screwHudX = screwHudTargetX;
        }
    }
    if (screwHudVisible || screwHudX < SCREW_HUD_HIDE_X - 1.0f) {
        screwAnimTimer += deltaTime;
        if (screwAnimTimer >= 1.0f / SCREW_ANIM_FPS) {
            screwAnimTimer -= 1.0f / SCREW_ANIM_FPS;
            screwAnimFrame = (screwAnimFrame + 1) % SCREW_HUD_FRAME_COUNT;
        }
    }
    if (screwHudHideTimer > 0.0f) {
        screwHudHideTimer -= deltaTime;
        if (screwHudHideTimer <= 0.0f && !isPaused) {
            hide_screw_display();
        }
    }

    // golden screw HUD slides in from the left
    if (goldenHudX != goldenHudTargetX) {
        float diff = goldenHudTargetX - goldenHudX;
        goldenHudX += diff * GOLDEN_HUD_SPEED * deltaTime;
        if (fabsf(diff) < 0.5f) {
            goldenHudX = goldenHudTargetX;
        }
    }
    if (goldenHudVisible || goldenHudX > GOLDEN_HUD_HIDE_X + 1.0f) {
        goldenAnimTimer += deltaTime;
        if (goldenAnimTimer >= 1.0f / GOLDEN_ANIM_FPS) {
            goldenAnimTimer -= 1.0f / GOLDEN_ANIM_FPS;
            goldenAnimFrame = (goldenAnimFrame + 1) % GOLDEN_HUD_FRAME_COUNT;
        }
    }
    if (goldenHudHideTimer > 0.0f) {
        goldenHudHideTimer -= deltaTime;
        if (goldenHudHideTimer <= 0.0f && !isPaused) {
            hide_golden_display();
        }
    }

    if (rewardPopupActive && rewardPopupTimer > 0.0f) {
        rewardPopupTimer -= deltaTime;
        if (rewardPopupTimer <= 0.0f) {
            rewardPopupActive = false;
        }
    }

    if (isPaused) {
        joypad_poll();  // controls_update is skipped, so poll here

        if (isInOptionsMenu) {
            option_update(&optionsMenu, JOYPAD_PORT_1);
            if (!option_is_active(&optionsMenu)) {
                isInOptionsMenu = false;
                show_pause_menu();
            }
        } else {
            option_update(&pauseMenu, JOYPAD_PORT_1);
            // closed by a callback or B
            if (!option_is_active(&pauseMenu) && !isInOptionsMenu) {
                isPaused = false;
                hide_health_display();
                hide_screw_display();
                hide_golden_display();
                level_banner_unpause(&levelBanner);
            }
        }

        level_banner_update(&levelBanner, DELTA_TIME);
        return;
    }

    // quit-to-menu iris
    if (isQuittingToMenu && irisActive) {
        float shrinkSpeed = irisRadius * 0.08f;
        if (shrinkSpeed < 3.0f) shrinkSpeed = 3.0f;
        irisRadius -= shrinkSpeed;

        // keep the banner sliding out
        level_banner_update(&levelBanner, DELTA_TIME);

        if (irisRadius <= 0.0f) {
            irisRadius = 0.0f;
            isQuittingToMenu = false;
            irisActive = false;
            change_scene(MENU_SCENE);
        }
        return;
    }

    // body part tutorial dialogue
    if (g_cutsceneActive) {
        joypad_poll();
        if (dialogue_update(&dialogueBox, JOYPAD_PORT_1)) {
            game_check_cutscene_end();
        }
        // keep particles/decos animating behind the dialogue
        update_particles(deltaTime);
        return;
    }

    // interact trigger dialogue
    if (scriptRunning) {
        joypad_poll();
        if (dialogue_update(&dialogueBox, JOYPAD_PORT_1)) {
            // dialogue ate the input
            if (!dialogue_is_active(&dialogueBox)) {
                scriptRunning = false;
                if (activeInteractTrigger) {
                    playerState.playerAngle = activeInteractTrigger->state.interactTrigger.savedPlayerAngle;
                    activeInteractTrigger->state.interactTrigger.interacting = false;
                    if (activeInteractTrigger->state.interactTrigger.onceOnly) {
                        activeInteractTrigger->state.interactTrigger.hasTriggered = true;
                    }
                    activeInteractTrigger = NULL;
                }
            }
        }
        return;
    }

    // interact triggers get first dibs on A
    if (!playerIsDead && !playerIsHurt && !playerIsRespawning && !isTransitioning && !debugFlyMode) {
        for (int i = 0; i < mapRuntime.decoCount; i++) {
            DecoInstance* deco = &mapRuntime.decorations[i];
            if (deco->active && deco->type == DECO_INTERACTTRIGGER &&
                deco->state.interactTrigger.playerInRange && !deco->state.interactTrigger.interacting) {
                joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
                if (pressed.a) {
                    deco->state.interactTrigger.savedPlayerAngle = playerState.playerAngle;
                    // face the angle set on the trigger
                    playerState.playerAngle = deco->state.interactTrigger.lookAtAngle;
                    deco->state.interactTrigger.interacting = true;
                    activeInteractTrigger = deco;
                    start_interact_script(deco->state.interactTrigger.scriptId);
                    ui_play_ui_open_sound();
                    break;
                }
            }
        }
    }

    // play time only counts while actually playing
    bool isCelebratingNow = (celebratePhase != CELEBRATE_INACTIVE);
    if (!playerIsDead && !playerIsRespawning && !isCelebratingNow) {
        save_add_play_time(deltaTime);
        levelTime += deltaTime;
    }

    // no controls while dead, hurt, respawning, transitioning, celebrating or counting down
    uint32_t inputStart = get_ticks();
    bool isCelebrating = (celebratePhase != CELEBRATE_INACTIVE);
    if (!playerIsDead && !playerIsHurt && !playerIsRespawning && !isTransitioning && !isCelebrating && !countdown_is_active()) {
        // demo: inputs come from ROM
        if (g_demoMode && demo_is_playing()) {
            int8_t demoStickX, demoStickY;
            uint16_t demoButtons;
            if (demo_get_frame(&demoStickX, &demoStickY, &demoButtons)) {
                g_replayButtonsPrev = g_replayButtonsHeld;
                g_replayButtonsHeld = demoButtons;
                g_replayStickX = demoStickX;
                g_replayStickY = demoStickY;

                controls_update_replay(&playerState, &controlConfig, demoStickX, demoStickY, demoButtons);
            }
            // demo_scene.c notices when the demo ends
        } else if (g_replayMode && replay_is_playing()) {
            // replay: inputs recorded in RAM
            int8_t replayStickX, replayStickY;
            uint16_t replayButtons;
            if (replay_get_frame(&replayStickX, &replayStickY, &replayButtons)) {
                g_replayButtonsPrev = g_replayButtonsHeld;
                g_replayButtonsHeld = replayButtons;
                g_replayStickX = replayStickX;
                g_replayStickY = replayStickY;

                controls_update_replay(&playerState, &controlConfig, replayStickX, replayStickY, replayButtons);
            } else {
                replay_stop_playback();
                g_replayMode = false;
                isQuittingToMenu = true;
            }
        } else if (!tutorialActive) {
            // normal play, skipped while the tutorial is up.
            // fullbody crouch + A is the hover jump, so block the normal jump while crouched
            if (currentPart == PART_LEGS && fbIsCrouching) {
                disableNormalJump = true;
            }
            controls_update(&playerState, &controlConfig, JOYPAD_PORT_1);
            if (!fbCrouchJumpWindup && !fbIsHovering) {
                disableNormalJump = (currentPart == PART_TORSO || currentPart == PART_ARMS);
            }

            if (replay_is_recording()) {
                joypad_inputs_t inputs = joypad_get_inputs(JOYPAD_PORT_1);
                joypad_buttons_t held = joypad_get_buttons_held(JOYPAD_PORT_1);
                uint16_t buttonMask = 0;
                if (held.a) buttonMask |= 0x0001;
                if (held.b) buttonMask |= 0x0002;
                if (held.z) buttonMask |= 0x0004;
                if (held.start) buttonMask |= 0x0008;
                if (held.d_up) buttonMask |= 0x0010;
                if (held.d_down) buttonMask |= 0x0020;
                if (held.d_left) buttonMask |= 0x0040;
                if (held.d_right) buttonMask |= 0x0080;
                if (held.l) buttonMask |= 0x0100;
                if (held.r) buttonMask |= 0x0200;
                if (held.c_up) buttonMask |= 0x0400;
                if (held.c_down) buttonMask |= 0x0800;
                if (held.c_left) buttonMask |= 0x1000;
                if (held.c_right) buttonMask |= 0x2000;
                replay_record_frame(inputs.stick_x, inputs.stick_y, buttonMask);
            }
        }
    }
    g_inputTicks += get_ticks() - inputStart;

    // debug toggle (cheat is entered on the title screen), not while the debug menu is open
    if (!debug_menu_is_open() && psyops_check_debug_toggle(JOYPAD_PORT_1)) {
        debugFlyMode = psyops_is_debug_active();
        if (debugFlyMode) {
            savedCamZ = camPos.v[2];
            debugCamX = camPos.v[0];
            debugCamY = camPos.v[1];
            debugCamZ = camPos.v[2];
            debugCamYaw = 3.14159f;  // Start facing opposite direction
            debugCamPitch = 0.0f;
            debugPlacementMode = false;
        } else {
            camPos.v[2] = savedCamZ;
            debugPlacementMode = false;
        }
    }

    if (debug_menu_update(JOYPAD_PORT_1, deltaTime)) {
        return;  // Debug menu consumed input
    }

    // controls_update is skipped while dead, but keep falling
    if (playerIsDead && !playerState.isGrounded) {
        playerState.velY -= GRAVITY;
        if (playerState.velY < TERMINAL_VELOCITY) {
            playerState.velY = TERMINAL_VELOCITY;
        }
    }

    // fall during respawn so we land before the iris opens
    if (playerIsRespawning && !playerState.isGrounded) {
        playerState.velY -= GRAVITY;
        if (playerState.velY < TERMINAL_VELOCITY) {
            playerState.velY = TERMINAL_VELOCITY;
        }
    }

    // C-Left + C-Right toggles the perf graph, works outside debug mode too
    {
        joypad_buttons_t held = joypad_get_buttons_held(JOYPAD_PORT_1);
        static bool perfGraphToggleCooldown = false;
        if (held.c_left && held.c_right) {
            if (!perfGraphToggleCooldown) {
                perfGraphEnabled = !perfGraphEnabled;
                perfGraphToggleCooldown = true;
            }
        } else {
            perfGraphToggleCooldown = false;
        }
    }

    if (debugFlyMode) {
        joypad_inputs_t inputs = joypad_get_inputs(JOYPAD_PORT_1);
        joypad_buttons_t held = joypad_get_buttons_held(JOYPAD_PORT_1);
        joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);

        float stickX = apply_deadzone(inputs.stick_x / 128.0f);
        float stickY = apply_deadzone(inputs.stick_y / 128.0f);
        float cosYaw = cosf(debugCamYaw);
        float sinYaw = sinf(debugCamYaw);

        if (debugTriggerCooldown > 0) debugTriggerCooldown--;
        if (debugTriggerCooldown == 0) {
            if (held.l && !patrolPlacementMode) {
                debugDecoType = (debugDecoType + DECO_TYPE_COUNT - 1) % DECO_TYPE_COUNT;
                map_get_deco_model(&mapRuntime, debugDecoType);
                debugTriggerCooldown = 15;
            }
            if (held.r && !patrolPlacementMode) {
                debugDecoType = (debugDecoType + 1) % DECO_TYPE_COUNT;
                map_get_deco_model(&mapRuntime, debugDecoType);
                debugTriggerCooldown = 15;
            }
        }

        if (!debugPlacementMode) {
            // camera mode
            float flySpeed = 5.0f;
            float rotSpeed = 0.05f;

            if (held.c_left) debugCamYaw -= rotSpeed;
            if (held.c_right) debugCamYaw += rotSpeed;
            if (held.c_up) debugCamPitch += rotSpeed;
            if (held.c_down) debugCamPitch -= rotSpeed;

            if (debugCamPitch > 1.5f) debugCamPitch = 1.5f;
            if (debugCamPitch < -1.5f) debugCamPitch = -1.5f;

            debugCamX += (stickX * cosYaw + stickY * sinYaw) * flySpeed;
            debugCamZ += (stickX * sinYaw - stickY * cosYaw) * flySpeed;

            if (held.a) debugCamY += flySpeed;
            if (held.z) debugCamY -= flySpeed;

            // raycast pick for deletion
            float cosPitch = cosf(debugCamPitch);
            float sinPitch = sinf(debugCamPitch);
            float lookDirX = sinYaw * cosPitch;
            float lookDirY = sinPitch;
            float lookDirZ = -cosYaw * cosPitch;

            float bestScore = 999999.0f;
            int bestIndex = -1;
            float maxSelectDist = 500.0f;  // Max distance to select
            float selectRadius = 30.0f;     // Lenient selection radius

            for (int i = 0; i < mapRuntime.decoCount; i++) {
                DecoInstance* deco = &mapRuntime.decorations[i];
                if (!deco->active || deco->type == DECO_NONE) continue;

                float toCamX = deco->posX - debugCamX;
                float toCamY = deco->posY - debugCamY;
                float toCamZ = deco->posZ - debugCamZ;

                float alongRay = toCamX * lookDirX + toCamY * lookDirY + toCamZ * lookDirZ;

                if (alongRay < 10.0f || alongRay > maxSelectDist) continue;

                float perpX = toCamY * lookDirZ - toCamZ * lookDirY;
                float perpY = toCamZ * lookDirX - toCamX * lookDirZ;
                float perpZ = toCamX * lookDirY - toCamY * lookDirX;
                float perpDist = sqrtf(perpX * perpX + perpY * perpY + perpZ * perpZ);

                // score = distance from the ray, weighted a bit toward closer objects
                if (perpDist < selectRadius) {
                    float score = perpDist + alongRay * 0.1f;  // Slight preference for closer
                    if (score < bestScore) {
                        bestScore = score;
                        bestIndex = i;
                    }
                }
            }

            debugHighlightedDecoIndex = bestIndex;

            if (debugDeleteCooldown > 0.0f) {
                debugDeleteCooldown -= DELTA_TIME;
            }

            if (pressed.d_right && debugHighlightedDecoIndex >= 0 && debugDeleteCooldown <= 0.0f) {
                DecoInstance* deco = &mapRuntime.decorations[debugHighlightedDecoIndex];
                debugf("Deleted decoration: type=%d at (%.1f, %.1f, %.1f)\n",
                    deco->type, deco->posX, deco->posY, deco->posZ);
                map_remove_decoration(&mapRuntime, debugHighlightedDecoIndex);
                debugHighlightedDecoIndex = -1;
                debugDeleteCooldown = 0.3f;  // 300ms cooldown
            }

            if (pressed.d_left) {
                debugShowCollision = !debugShowCollision;
                debugf("Collision debug: %s\n", debugShowCollision ? "ON" : "OFF");
            }

            if (pressed.b) {
                debugPlacementMode = true;
                debugDecoX = debugCamX + sinYaw * 50.0f;
                debugDecoY = debugCamY - 20.0f;
                debugDecoZ = debugCamZ - cosYaw * 50.0f;
                debugDecoRotY = 0.0f;
                debugDecoScaleX = 1.0f;
                debugDecoScaleY = 1.0f;
                debugDecoScaleZ = 1.0f;
            }
        } else if (debugPlacementMode) {
            // placement mode
            float moveSpeed = 2.0f;
            float rotSpeed = 0.05f;
            float scaleSpeed = 0.02f;

            if (held.z) {
                debugDecoScaleX += stickX * scaleSpeed;
                debugDecoScaleZ += stickY * scaleSpeed;
                if (held.c_up) debugDecoScaleY += scaleSpeed;
                if (held.c_down) debugDecoScaleY -= scaleSpeed;

                if (debugDecoScaleX < 0.1f) debugDecoScaleX = 0.1f;
                if (debugDecoScaleY < 0.1f) debugDecoScaleY = 0.1f;
                if (debugDecoScaleZ < 0.1f) debugDecoScaleZ = 0.1f;
            } else {
                debugDecoX += sinYaw * stickY * moveSpeed;
                debugDecoZ -= cosYaw * stickY * moveSpeed;
                debugDecoX += cosYaw * stickX * moveSpeed;
                debugDecoZ += sinYaw * stickX * moveSpeed;

                if (held.c_up) debugDecoY += moveSpeed;
                if (held.c_down) debugDecoY -= moveSpeed;
                if (held.c_left) debugDecoRotY -= rotSpeed;
                if (held.c_right) debugDecoRotY += rotSpeed;
            }

            if (pressed.a) {
                if(debugDecoType == DECO_RAT){
                    // rats get a patrol route
                    patrolPlacementMode = true;
                    patrolDecoHolder = debugDecoType;
                    debugDecoType = DECO_PATROLPOINT;

                    patrolPointCount = 1;
                    patrolPoints = malloc(sizeof(T3DVec3) * patrolPointCount);
                    patrolPoints[0].v[0] = debugDecoX;
                    patrolPoints[0].v[1] = debugDecoY;
                    patrolPoints[0].v[2] = debugDecoZ;

                    map_add_decoration(&mapRuntime, DECO_PATROLPOINT,
                        debugDecoX, debugDecoY, debugDecoZ, debugDecoRotY,
                        debugDecoScaleX, debugDecoScaleY, debugDecoScaleZ);

                    debugf("Entering patrol placement mode\n");
                    debugf("Press A to place patrol points, Z to undo, B to finish\n");
                    return;
                }
                int idx = map_add_decoration(&mapRuntime, debugDecoType,
                    debugDecoX, debugDecoY, debugDecoZ, debugDecoRotY,
                    debugDecoScaleX, debugDecoScaleY, debugDecoScaleZ);
                if (idx >= 0) {
                    map_print_all_decorations(&mapRuntime);
                }
            }

            if (pressed.b) {
                debugPlacementMode = false;
            }
        } else if(patrolPlacementMode){ // patrol point placement
            float moveSpeed = 2.0f;
            if (held.c_up) debugDecoY += moveSpeed;
            if (held.c_down) debugDecoY -= moveSpeed;
            // XZ movement is handled in the fly camera code

            if (pressed.b) {
                debugf("Finalizing patrol route - %d patrol points\n", patrolPointCount);

                int idx = map_add_decoration_patrol(&mapRuntime, patrolDecoHolder,
                    patrolPoints[0].v[0], patrolPoints[0].v[1], patrolPoints[0].v[2],
                    debugDecoRotY, debugDecoScaleX, debugDecoScaleY, debugDecoScaleZ,
                    patrolPoints, patrolPointCount);

                if (idx >= 0) {
                    debugf("Placed %s with %d patrol points\n", DECO_TYPES[patrolDecoHolder].name, patrolPointCount);
                    map_print_all_decorations(&mapRuntime);
                }

                free(patrolPoints);
                patrolPoints = NULL;
                patrolPointCount = 0;

                debugDecoType = patrolDecoHolder;
                patrolPlacementMode = false;
                debugPlacementMode = true;
            }

            // Z undoes the last point, or cancels if only the first one is left
            if (pressed.z) {
                if (patrolPointCount > 1) {
                    patrolPointCount--;
                    T3DVec3* newPoints = realloc(patrolPoints, sizeof(T3DVec3) * patrolPointCount);
                    if (newPoints) patrolPoints = newPoints;  // keep the old pointer if realloc fails

                    for (int i = mapRuntime.decoCount - 1; i >= 0; i--) {
                        if (mapRuntime.decorations[i].type == DECO_PATROLPOINT && mapRuntime.decorations[i].active) {
                            map_remove_decoration(&mapRuntime, i);
                            debugf("Removed patrol point %d\n", patrolPointCount + 1);
                            break;
                        }
                    }
                } else {
                    debugf("Cancelling patrol placement (no points)\n");

                    free(patrolPoints);
                    patrolPoints = NULL;
                    patrolPointCount = 0;

                    for (int i = mapRuntime.decoCount - 1; i >= 0; i--) {
                        if (mapRuntime.decorations[i].type == DECO_PATROLPOINT && mapRuntime.decorations[i].active) {
                            map_remove_decoration(&mapRuntime, i);
                            break;
                        }
                    }

                    debugDecoType = patrolDecoHolder;
                    patrolPlacementMode = false;
                    debugPlacementMode = true;
                }
            }

            if (pressed.a) {
                T3DVec3* newPoints = realloc(patrolPoints, sizeof(T3DVec3) * (patrolPointCount + 1));
                if (!newPoints) {
                    debugf("ERROR: Failed to allocate patrol point memory\n");
                } else {
                    patrolPoints = newPoints;
                }
                patrolPoints[patrolPointCount].v[0] = debugDecoX;
                patrolPoints[patrolPointCount].v[1] = debugDecoY;
                patrolPoints[patrolPointCount].v[2] = debugDecoZ;
                patrolPointCount++;

                map_add_decoration(&mapRuntime, DECO_PATROLPOINT,
                    debugDecoX, debugDecoY, debugDecoZ, 0.0f,
                    0.1f, 0.1f, 0.1f);
                debugf("Placed patrol point %d at (%.1f, %.1f, %.1f)\n", patrolPointCount,
                    debugDecoX, debugDecoY, debugDecoZ);
            }
        }
    } else {
        // for render interpolation
        prevCubeX = cubeX;
        prevCubeY = cubeY;
        prevCubeZ = cubeZ;

        // Horizontal movement in 4 substeps with a wall check after each, otherwise
        // fast charge jumps tunnel through walls.
        #define NUM_SUBSTEPS 4

        // keep the wall normal while wallHitTimer is running, wall kicks need it
        playerState.hitWall = false;

        if (playerState.wallHitTimer > 0) {
            playerState.wallHitTimer--;
        } else {
            playerState.wallNormalX = 0.0f;
            playerState.wallNormalZ = 0.0f;
        }

        bool isCelebratingPhysics = (celebratePhase != CELEBRATE_INACTIVE);
        if (!isCharging && !playerIsDead && !playerIsHurt && !playerIsRespawning && !isTransitioning && !isCelebratingPhysics) {
            bool mapReady = (mapLoader.count > 0);

            if (mapReady) {
                float stepVelX = playerState.velX / NUM_SUBSTEPS;
                float stepVelZ = playerState.velZ / NUM_SUBSTEPS;

                for (int step = 0; step < NUM_SUBSTEPS; step++) {
                    float nextX = cubeX + stepVelX;
                    float nextZ = cubeZ + stepVelZ;

                    float pushX = 0.0f, pushZ = 0.0f;
                    bool hitWall = maploader_check_walls_ex(&mapLoader, nextX, cubeY, nextZ,
                        playerRadius, playerHeight, &pushX, &pushZ, bestGroundY);

                    float decoPushX = 0.0f, decoPushZ = 0.0f;
                    bool hitDecoWall = map_check_deco_walls(&mapRuntime, nextX, cubeY, nextZ,
                        playerRadius, playerHeight, &decoPushX, &decoPushZ);

                    if (hitWall || hitDecoWall) {
                        nextX += pushX + decoPushX;
                        nextZ += pushZ + decoPushZ;

                        float totalPushX = pushX + decoPushX;
                        float totalPushZ = pushZ + decoPushZ;
                        float pushLen = sqrtf(totalPushX * totalPushX + totalPushZ * totalPushZ);
                        if (pushLen > 0.01f) {
                            playerState.hitWall = true;
                            playerState.wallNormalX = totalPushX / pushLen;
                            playerState.wallNormalZ = totalPushZ / pushLen;
                            playerState.wallHitTimer = 8;  // was 5, widened for leniency

                            // kill velocity into the wall, keep the tangent part
                            float dot = playerState.velX * playerState.wallNormalX +
                                       playerState.velZ * playerState.wallNormalZ;
                            if (dot < 0) {  // Only if moving into wall
                                playerState.velX -= dot * playerState.wallNormalX;
                                playerState.velZ -= dot * playerState.wallNormalZ;
                                stepVelX = playerState.velX / NUM_SUBSTEPS;
                                stepVelZ = playerState.velZ / NUM_SUBSTEPS;
                            }
                        }
                    }

                    cubeX = nextX;
                    cubeZ = nextZ;
                }
            } else {
                // map not loaded yet, no collision
                cubeX += playerState.velX;
                cubeZ += playerState.velZ;
            }
        }

        // Y has no substeps, walls are vertical. dead/respawning players still fall.
        if (!isTransitioning && !isCelebratingPhysics) {
            if (!playerIsDead) {
                // ceiling check before moving so we don't tunnel through
                if (playerState.velY > 0) {
                    float headY = cubeY + PLAYER_HEIGHT;
                    float ceilingY = maploader_get_ceiling_height(&mapLoader, cubeX, headY, cubeZ);

                    if (ceilingY < INVALID_CEILING_Y - 10.0f) {
                        float newHeadY = headY + playerState.velY;
                        if (newHeadY >= ceilingY) {
                            cubeY = ceilingY - PLAYER_HEIGHT - 0.5f;  // Small buffer
                            playerState.velY = 0;
                        } else {
                            cubeY += playerState.velY;
                        }
                    } else {
                        cubeY += playerState.velY;
                    }
                } else {
                    cubeY += playerState.velY;
                }
            } else {
                // dead: just fall, no ceiling check
                cubeY += playerState.velY;
            }
        }
    }

    // Platforms push the player first, then normal physics runs.
    // skipped during transitions, map data may be gone
    PlatformResult platformResult = {0};
    if (!isTransitioning) {
        platformResult = platform_get_displacement(&mapRuntime, cubeX, cubeY, cubeZ);
    }

    bool isCelebratingPlatform = (celebratePhase != CELEBRATE_INACTIVE);
    if (platformResult.onPlatform && !playerIsDead && !playerIsRespawning && !isTransitioning && !isCelebratingPlatform) {
        cubeX += platformResult.deltaX;
        cubeY += platformResult.deltaY;
        cubeZ += platformResult.deltaZ;
    }

    // cog wall push applies even if we're not standing on it
    if (platformResult.hitWall && !playerIsDead && !playerIsRespawning && !isTransitioning && !isCelebratingPlatform) {
        cubeX += platformResult.wallPushX;
        cubeZ += platformResult.wallPushZ;
    }

    float checkX = debugFlyMode ? debugCamX : cubeX;
    float checkZ = debugFlyMode ? debugCamZ : cubeZ;
    maploader_update_visibility(&mapLoader, checkX, checkZ);

    uint32_t perfCollisionStart = get_ticks();
    uint32_t perfWallTime = 0, perfDecoWallTime = 0, perfGroundTime = 0, perfDecoGroundTime = 0;

    if (!debugFlyMode) {
        // walls are handled in the substeps above

        // platforms like the cog handle grounding themselves
        if (platformResult.overrideGroundPhysics) {
            playerState.isGrounded = true;
            playerState.velY = 0.0f;
            playerState.isSliding = false;
            playerState.isOnSlope = false;
            playerState.groundedFrames++;
        }

        // Ground: search from above so we find slopes/steps above us, snap if it's
        // within step-up range, otherwise fall.

        uint32_t groundStart = get_ticks();

        if (platformResult.overrideGroundPhysics) goto skip_ground_collision;

        if (playerIsDead) goto skip_ground_collision;

        // only skip during wind-up, the hover still needs ground for landing
        if (fbCrouchJumpWindup) goto skip_ground_collision;

        const float MAX_STEP_UP = 15.0f;
        (void)MAX_STEP_UP; // May be unused in some code paths

        float groundNX = 0.0f, groundNY = 1.0f, groundNZ = 0.0f;

        // search from above the player so we find surfaces above us too
        float searchFromY = cubeY + MAX_STEP_UP;
        bestGroundY = maploader_get_ground_height_normal(&mapLoader, cubeX, searchFromY, cubeZ,
            &groundNX, &groundNY, &groundNZ);

        float decoGroundY = map_get_deco_ground_height(&mapRuntime, cubeX, searchFromY, cubeZ);
        if (decoGroundY > bestGroundY) {
            bestGroundY = decoGroundY;
            groundNX = 0.0f; groundNY = 1.0f; groundNZ = 0.0f;
        }

        perfGroundTime = get_ticks() - groundStart;
        perfDecoGroundTime = 0;

        // normals are already world space
        playerState.slopeNormalX = groundNX;
        playerState.slopeNormalY = groundNY;
        playerState.slopeNormalZ = groundNZ;

        // FLAT: walkable (ny >= 0.866, < 30 deg)
        // STEEP: too steep to walk up, forces a slide
        // WALL: ny < 0.5, can't stand on it
        SlopeType slopeType;
        if (groundNY < SLOPE_WALL_THRESHOLD) {
            slopeType = SLOPE_WALL;
        } else if (groundNY < SLOPE_STEEP_THRESHOLD) {
            slopeType = SLOPE_STEEP;
        } else {
            slopeType = SLOPE_FLAT;
        }
        playerState.slopeType = slopeType;

        // for peak height tracking
        bool wasGroundedLastFrame = playerState.isGrounded;

        // isSliding isn't reset here, it carries across slope types until friction
        // stops us
        playerState.isGrounded = false;

        // peak height drives the landing squash
        if (wasGroundedLastFrame) {
            jumpPeakY = cubeY;
            // coyote time only when walking off, not jumping
            if (!isJumping && !isCharging) {
                coyoteTimer = COYOTE_TIME;
            }
        } else {
            if (cubeY > jumpPeakY) {
                jumpPeakY = cubeY;
            }
            if (coyoteTimer > 0.0f) {
                coyoteTimer -= deltaTime;
            }
        }

        bool hasGround = bestGroundY > INVALID_GROUND_Y + 10.0f;

        if (hasGround) {
            float groundSurface = bestGroundY + 2.0f;
            float groundDist = cubeY - groundSurface;

            // groundDist < 0: ground above us (step up), > 0: below us
            bool canStepUp = groundDist >= -MAX_STEP_UP;  // Not too high above
            // snap if stepping up, or if falling/still and close enough (not while a fan
            // is pushing us up)
            bool isSteppingUp = groundDist < 0.0f;
            bool isFallingNearGround = groundDist <= 5.0f && playerState.velY <= 1.0f;
            bool isNearGround = isSteppingUp || isFallingNearGround;

            // groundNX/NZ are already world space. the XZ part of the normal points
            // downhill.
            float steepness = sqrtf(groundNX * groundNX + groundNZ * groundNZ);
            float downhillX = 0.0f, downhillZ = 0.0f;
            if (steepness > 0.001f) {
                downhillX = groundNX / steepness;
                downhillZ = groundNZ / steepness;
            }

            // let the hover ascent rise without snapping
            bool skipGroundSnap = (fbIsHovering && fbCrouchJumpRising);
            if (canStepUp && isNearGround && !skipGroundSnap) {
                cubeY = groundSurface;
                playerState.velY = 0.0f;
                playerState.isGrounded = true;
                playerState.groundedFrames++;
                coyoteTimer = 0.0f;

                // ledge magnetism: nudge away from nearby edges
                #define LEDGE_CHECK_DIST 8.0f    // Distance to check for edge
                #define LEDGE_NUDGE_STRENGTH 1.5f  // How much to nudge per frame
                float nudgeX = 0.0f, nudgeZ = 0.0f;
                float checkY = cubeY + 10.0f;  // Search from slightly above ground

                float groundPX = maploader_get_ground_height(&mapLoader, cubeX + LEDGE_CHECK_DIST, checkY, cubeZ);
                if (groundPX < cubeY - 50.0f) nudgeX -= LEDGE_NUDGE_STRENGTH;  // No ground to +X, nudge -X

                float groundNX2 = maploader_get_ground_height(&mapLoader, cubeX - LEDGE_CHECK_DIST, checkY, cubeZ);
                if (groundNX2 < cubeY - 50.0f) nudgeX += LEDGE_NUDGE_STRENGTH;  // No ground to -X, nudge +X

                float groundPZ = maploader_get_ground_height(&mapLoader, cubeX, checkY, cubeZ + LEDGE_CHECK_DIST);
                if (groundPZ < cubeY - 50.0f) nudgeZ -= LEDGE_NUDGE_STRENGTH;  // No ground to +Z, nudge -Z

                float groundNZ2 = maploader_get_ground_height(&mapLoader, cubeX, checkY, cubeZ - LEDGE_CHECK_DIST);
                if (groundNZ2 < cubeY - 50.0f) nudgeZ += LEDGE_NUDGE_STRENGTH;  // No ground to -Z, nudge +Z

                if (nudgeX != 0.0f || nudgeZ != 0.0f) {
                    cubeX += nudgeX;
                    cubeZ += nudgeZ;
                }

                // failsafe: reset jumps after 5 grounded frames
                if (playerState.groundedFrames >= 5) {
                    playerState.currentJumps = 0;
                }

                // Slopes: steep (ny < 0.866) means slide, and the slide keeps going until
                // friction stops it on flat ground.

                playerState.isOnSlope = (slopeType != SLOPE_FLAT);

                bool shouldSlide = false;

                if (playerState.isSliding) {
                    shouldSlide = true;
                    playerState.steepSlopeTimer = 0.0f;
                } else if (isSlideRecovering) {
                    playerState.steepSlopeTimer = 0.0f;
                } else if (slopeType == SLOPE_STEEP) {
                    // steep slope: let the player struggle briefly, speed fades to 0 over 0.3s,
                    // then slide
                    playerState.steepSlopeTimer += DELTA_TIME;

                    float struggleTime = 0.3f;
                    float t = playerState.steepSlopeTimer / struggleTime;
                    if (t > 1.0f) t = 1.0f;

                    float speedMult = 1.0f - t;  // 1.0 -> 0.0 over struggleTime
                    playerState.velX *= speedMult;
                    playerState.velZ *= speedMult;

                    if (playerState.steepSlopeTimer >= struggleTime) {
                        shouldSlide = true;

                        if (isCharging) {
                            isCharging = false;
                            jumpChargeTime = 0.0f;
                            landingSquash = 0.0f;
                            chargeSquash = 0.0f;
                            squashScale = 1.0f;
                            squashVelocity = 0.0f;
                        }

                        float initSpeed = 15.0f;
                        playerState.slideVelX = downhillX * initSpeed;
                        playerState.slideVelZ = downhillZ * initSpeed;
                    }
                } else {
                    playerState.steepSlopeTimer = 0.0f;
                }

                if (shouldSlide) {
                    playerState.isSliding = true;

                    // no sliding uphill, redirect downhill if slow
                    float slideSpeed = sqrtf(playerState.slideVelX * playerState.slideVelX +
                                             playerState.slideVelZ * playerState.slideVelZ);
                    float downhillDot = playerState.slideVelX * downhillX + playerState.slideVelZ * downhillZ;

                    if (steepness > 0.05f && downhillDot < 0 && slideSpeed < 20.0f) {
                        float minSpeed = 10.0f + steepness * 30.0f;
                        playerState.slideVelX = downhillX * minSpeed;
                        playerState.slideVelZ = downhillZ * minSpeed;
                    }

                    joypad_inputs_t joypad = joypad_get_inputs(JOYPAD_PORT_1);
                    float inputX = apply_deadzone(joypad.stick_x / 128.0f);
                    float inputZ = -apply_deadzone(joypad.stick_y / 128.0f);

                    bool stopped = slope_update_sliding(&playerState, inputX, inputZ, downhillX, downhillZ, steepness);

                    if (stopped) {
                        playerState.isSliding = false;
                        playerState.isOnSlope = false;
                    } else {
                        slideSpeed = sqrtf(playerState.slideVelX * playerState.slideVelX +
                                           playerState.slideVelZ * playerState.slideVelZ);
                        if (slideSpeed > 5.0f && (rand() % 3) == 0) {
                            float behindX = cubeX - (playerState.slideVelX / slideSpeed) * 8.0f;
                            float behindZ = cubeZ - (playerState.slideVelZ / slideSpeed) * 8.0f;
                            spawn_dust_particles(behindX, cubeY, behindZ, 1);
                        }

                        float newX = cubeX + playerState.slideVelX * DELTA_TIME;
                        float newZ = cubeZ + playerState.slideVelZ * DELTA_TIME;

                        float newGroundNX, newGroundNY, newGroundNZ;
                        float newGroundY = maploader_get_ground_height_normal(&mapLoader,
                            newX, cubeY + 50.0f, newZ, &newGroundNX, &newGroundNY, &newGroundNZ);

                        if (newGroundY > INVALID_GROUND_Y + 10.0f) {
                            float groundDrop = cubeY - (newGroundY + 2.0f);
                            // only stick if the drop is small, otherwise fall normally
                            if (groundDrop < 10.0f) {
                                cubeX = newX;
                                cubeZ = newZ;
                                cubeY = newGroundY + 2.0f;
                                playerState.velY = 0.0f;
                            } else {
                                cubeX = newX;
                                cubeZ = newZ;
                                // let gravity take Y, isSliding stays set so we keep momentum
                            }
                        }
                    }

                    playerState.velX = 0.0f;
                    playerState.velZ = 0.0f;
                }
            }
            // falling onto ground below
            else if (groundDist > 0 && playerState.velY < 0) {
                float nextY = cubeY + playerState.velY;
                if (nextY <= groundSurface) {
                    // grab fall speed before zeroing it, it feeds the slide
                    float landingVelY = playerState.velY;  // Negative value (falling down)

                    cubeY = groundSurface;
                    playerState.velY = 0.0f;
                    playerState.isGrounded = true;
                    playerState.groundedFrames++;

                    // steep landing turns fall speed into slide speed (unless recovering from a slide)
                    if (slopeType == SLOPE_STEEP && !isSlideRecovering) {
                        float fallSpeed = -landingVelY;  // Make positive
                        float slopeFactor = 1.0f - groundNY;

                        float momentumSpeed = fallSpeed * (0.5f + slopeFactor) * 2.0f;
                        if (momentumSpeed < 15.0f) momentumSpeed = 15.0f;

                        float horizDot = playerState.velX * downhillX + playerState.velZ * downhillZ;
                        if (horizDot > 0) {
                            momentumSpeed += horizDot * 0.5f;
                        }

                        playerState.slideVelX = downhillX * momentumSpeed;
                        playerState.slideVelZ = downhillZ * momentumSpeed;
                        playerState.isSliding = true;
                        playerState.velX = 0.0f;
                        playerState.velZ = 0.0f;
                    }
                }
            }
            else if (playerState.isSliding) {
                cubeX += playerState.slideVelX * DELTA_TIME;
                cubeZ += playerState.slideVelZ * DELTA_TIME;
            }
        }

        // fallback floor, not while dead so we keep falling
        if (!playerIsDead && !playerState.isGrounded && cubeY <= groundLevel + 2.0f) {
            cubeY = groundLevel + 2.0f;
            playerState.velY = 0.0f;
            playerState.isGrounded = true;
            if (playerState.isSliding) {
                playerState.isSliding = false;
            }
            playerState.groundedFrames++;
        }

        if (!playerState.isGrounded) {
            playerState.groundedFrames = 0;
        }

        skip_ground_collision:;  // Label for cog physics to skip ground handling
    }
    uint32_t perfCollisionTime = get_ticks() - perfCollisionStart;

    // fall death below -500 (same as enemy despawn)
    if (!playerIsDead && !playerIsRespawning && cubeY < -500.0f) {
        singleplayer_take_damage(999);
    }

    uint32_t cameraStart = get_ticks();
    if (debugFlyMode) {
        camPos.v[0] = debugCamX;
        camPos.v[1] = debugCamY;
        camPos.v[2] = debugCamZ;
        float cosPitch = cosf(debugCamPitch);
        camTarget.v[0] = debugCamX + sinf(debugCamYaw) * cosPitch * 100.0f;
        camTarget.v[1] = debugCamY + sinf(debugCamPitch) * 100.0f;
        camTarget.v[2] = debugCamZ - cosf(debugCamYaw) * cosPitch * 100.0f;
    } else {
        const float CAM_Y_OFFSET = 49.0f;

        float targetZoom;
        switch (cameraZoomLevel) {
            case 0:  targetZoom = CAM_ZOOM_CLOSE;  break;
            case 2:  targetZoom = CAM_ZOOM_FAR;    break;
            default: targetZoom = CAM_ZOOM_NORMAL; break;
        }
        smoothCamZoom += (targetZoom - smoothCamZoom) * CAM_ZOOM_LERP_SPEED;

        const float CAM_CHARGE_PULLBACK = -30.0f;  // Extra distance when fully charged

        // slow zoom in on the player while dying
        static float deathCameraZoom = 0.0f;
        const float DEATH_ZOOM_AMOUNT = 60.0f;  // How much closer camera gets at full zoom
        const float DEATH_ZOOM_SPEED = 0.8f;    // Speed of zoom in (0-1 per second)
        if (playerIsDead && !playerIsRespawning) {
            if (deathCameraZoom < 1.0f) {
                deathCameraZoom += DEATH_ZOOM_SPEED * deltaTime;
                if (deathCameraZoom > 1.0f) deathCameraZoom = 1.0f;
            }
        } else {
            deathCameraZoom = 0.0f;
        }

        // lead the camera in the direction of movement
        const float CAM_LEAD_AMOUNT = 3.0f;  // Multiplier for velocity lead
        float leadX = playerState.velX * CAM_LEAD_AMOUNT;
        float leadZ = playerState.velZ * CAM_LEAD_AMOUNT;

        float targetX = cubeX + leadX;
        float targetY = cubeY + CAM_Y_OFFSET;

        // torso only: pull back while charging
        float chargePullback = 0.0f;
        static float smoothChargePullback = 0.0f;
        if (isCharging && jumpChargeTime >= hopThreshold && currentPart == PART_TORSO) {
            float chargeRatio = (jumpChargeTime - hopThreshold) / (maxChargeTime - hopThreshold);
            if (chargeRatio > 1.0f) chargeRatio = 1.0f;
            chargePullback = chargeRatio * CAM_CHARGE_PULLBACK;
        }
        smoothChargePullback += (chargePullback - smoothChargePullback) * 0.1f;

        // lag lets you see ahead
        float smoothFactorX = 0.08f;  // Horizontal lag (lower = more lag)
        float smoothFactorY = 0.06f;  // Vertical lag (slower = more lookahead when jumping)
        smoothCamX += (targetX - smoothCamX) * smoothFactorX;
        smoothCamY += (targetY - smoothCamY) * smoothFactorY;

        camPos.v[0] = smoothCamX;
        camPos.v[1] = smoothCamY;
        float deathZoomOffset = deathCameraZoom * DEATH_ZOOM_AMOUNT;
        camPos.v[2] = cubeZ + smoothCamZoom + smoothChargePullback + leadZ + deathZoomOffset;

        // Camera collision: if the camera is inside a wall, back it further away
        // until it's clear rather than zooming toward the player.

        float playerCenterY = cubeY + 10.0f;
        float desiredCamX = camPos.v[0];
        float desiredCamY = camPos.v[1];
        float desiredCamZ = camPos.v[2];

        if (maploader_raycast_blocked(&mapLoader, cubeX, playerCenterY, cubeZ,
                                      desiredCamX, desiredCamY, desiredCamZ)) {
            float pushBackAmount = 20.0f;  // How far to try pushing back
            float bestCamZ = desiredCamZ;
            bool foundClear = false;

            for (int i = 1; i <= 4; i++) {
                float testZ = desiredCamZ - (pushBackAmount * i / 4.0f);  // Push back (more negative Z)

                if (!maploader_raycast_blocked(&mapLoader, cubeX, playerCenterY, cubeZ,
                                               desiredCamX, desiredCamY, testZ)) {
                    bestCamZ = testZ;
                    foundClear = true;
                    break;
                }
            }

            if (foundClear) {
                // small buffer off the wall
                desiredCamZ = bestCamZ - 5.0f;
            }
            // nothing clear, leave it (clips, but better than snapping)
        }

        float camSmoothFactor = 0.06f;  // Gentle smoothing

        smoothCollisionCamX += (desiredCamX - smoothCollisionCamX) * camSmoothFactor;
        smoothCollisionCamY += (desiredCamY - smoothCollisionCamY) * camSmoothFactor;
        smoothCollisionCamZ += (desiredCamZ - smoothCollisionCamZ) * camSmoothFactor;

        camPos.v[0] = smoothCollisionCamX;
        camPos.v[1] = smoothCollisionCamY;
        camPos.v[2] = smoothCollisionCamZ;

        // while charging, look toward the arc
        float desiredTargetX = cubeX;
        if (isCharging && jumpChargeTime >= hopThreshold) {
            float arcOffsetX = jumpArcEndX - cubeX;
            desiredTargetX = cubeX + arcOffsetX * 0.3f;  // Look 30% toward arc end
        }
        smoothCamTargetX += (desiredTargetX - smoothCamTargetX) * 0.15f;
        camTarget.v[0] = smoothCamTargetX;
        camTarget.v[1] = cubeY;
        camTarget.v[2] = cubeZ;
    }
    g_cameraTicks += get_ticks() - cameraStart;

    // body part comes from level data, no runtime switching
    joypad_buttons_t pressed_test = joypad_get_buttons_pressed(JOYPAD_PORT_1);

    // C-up/C-down zoom
    if (!debugFlyMode && !playerIsDead && !scriptRunning && !cs2Playing) {
        if (pressed_test.c_up && cameraZoomLevel > 0) {
            cameraZoomLevel--;
            debugf("Camera zoom: %d (closer)\n", cameraZoomLevel);
        } else if (pressed_test.c_down && cameraZoomLevel < 2) {
            cameraZoomLevel++;
            debugf("Camera zoom: %d (farther)\n", cameraZoomLevel);
        }
    }

    // torso only charge jumps, arms do their own jump
    disableNormalJump = (currentPart == PART_TORSO || currentPart == PART_ARMS);

    // torso has no air control
    playerState.hasAirControl = (currentPart != PART_TORSO);

    uint32_t perfAnimStart = get_ticks();
    bool isMoving = (fabsf(playerState.velX) > 0.1f || fabsf(playerState.velZ) > 0.1f);

    if (currentPart == PART_TORSO && torsoHasAnims) {
        joypad_buttons_t pressed = get_game_buttons_pressed();
        joypad_buttons_t released = {0};

        #define WALL_JUMP_INPUT_BUFFER_FRAMES 6  // 6 frames (~200ms) buffer for wall jump input
        if (pressed.a) {
            wallJumpInputBuffer = WALL_JUMP_INPUT_BUFFER_FRAMES;
        } else if (wallJumpInputBuffer > 0) {
            wallJumpInputBuffer--;
        }

        // ignore wall jumps for a few frames after leaving the ground, otherwise you
        // wall jump off switches/edges by accident
        #define WALL_JUMP_GRACE_FRAMES 5  // 5 frames (~166ms) grace period
        static int framesSinceGrounded = 0;
        if (playerState.isGrounded) {
            framesSinceGrounded = 0;
        } else if (framesSinceGrounded < 100) {  // Cap to prevent overflow
            framesSinceGrounded++;
        }
        if ((g_replayMode && replay_is_playing()) || (g_demoMode && demo_is_playing())) {
            uint16_t releasedMask = g_replayButtonsPrev & ~g_replayButtonsHeld;
            released.a = (releasedMask & REPLAY_BTN_A) != 0;
            released.b = (releasedMask & REPLAY_BTN_B) != 0;
        } else {
            released = joypad_get_buttons_released(JOYPAD_PORT_1);
        }

        // death has top priority
        if (playerIsDead) {
            // play death anim and hold the last frame
            if (torsoAnimDeath.animRef != NULL) {
                if (!torsoAnimDeath.isPlaying) {
                    float duration = torsoAnimDeath.animRef->duration;
                    t3d_anim_set_time(&torsoAnimDeath, duration);
                } else {
                    t3d_anim_update(&torsoAnimDeath, deltaTime);
                }
            }
        }
        else if (playerIsHurt) {
            playerHurtAnimTime += deltaTime;

            if (playerCurrentPainAnim != NULL && playerCurrentPainAnim->animRef != NULL) {
                if (!playerCurrentPainAnim->isPlaying || playerHurtAnimTime > playerCurrentPainAnim->animRef->duration) {
                    playerIsHurt = false;
                    playerHurtAnimTime = 0.0f;
                    playerCurrentPainAnim = NULL;
                } else {
                    t3d_anim_update(playerCurrentPainAnim, deltaTime);
                }
            } else {
                playerIsHurt = false;
                playerHurtAnimTime = 0.0f;
                playerCurrentPainAnim = NULL;
            }
        }
        else {
        bool canIdle = playerState.isGrounded && !isMoving && !isCharging && !isJumping;

        // jump buffer: remember A pressed in the air
        if (pressed.a && !playerState.isGrounded && !isCharging) {
            jumpBufferTimer = JUMP_BUFFER_TIME;
        }
        if (jumpBufferTimer > 0.0f) {
            jumpBufferTimer -= deltaTime;
        }

        // Charge jump. Can start on the landing frame, stops movement right away,
        // and honours coyote time + the jump buffer.
        bool canStartJump = playerState.isGrounded || coyoteTimer > 0.0f;
        bool wantsJump = pressed.a || jumpBufferTimer > 0.0f;
        // no jumping while sliding. landing anim can be cancelled, and canJump is
        // ignored while landing to avoid a 1 frame delay
        if (wantsJump && canStartJump && !isCharging && (playerState.canJump || isLanding) && !playerState.isSliding) {
            isCharging = true;
            isBufferedCharge = false;
            coyoteTimer = 0.0f;
            jumpBufferTimer = 0.0f;

            // combo goes 0 -> 1 -> 2 inside the window, then starts over
            if (jumpComboTimer > 0.0f && jumpComboCount < 2) {
                jumpComboCount++;
                debugf("TRIPLE JUMP: combo %d\n", jumpComboCount);
            } else {
                if (jumpComboCount > 0) {
                    debugf("TRIPLE JUMP: reset (timer=%.2f, wasCombo=%d)\n",
                           jumpComboTimer, jumpComboCount);
                }
                jumpComboCount = 0;
            }
            jumpComboTimer = 0.0f;

            isJumping = false;
            isLanding = false;
            isMoving = false;
            jumpChargeTime = 0.0f;
            lastValidAimX = 0.0f;
            lastValidAimY = 0.0f;
            aimGraceTimer = 0.0f;
            holdX = playerState.velX;
            holdZ = playerState.velZ;
            playerState.velX = 0.0f;
            playerState.velZ = 0.0f;
            playerState.canMove = false;
            playerState.canRotate = true;
            playerState.canJump = true;
            idleFrames = 0;
            playingFidget = false;
            fidgetPlayTime = 0.0f;
            // stay on idle until hopThreshold, then switch to the charge anim
            attach_anim_if_different(&torsoAnimIdle, &torsoSkel);
            t3d_anim_set_time(&torsoAnimIdle, 0.0f);
            t3d_anim_set_playing(&torsoAnimIdle, true);
        }

        if (isCharging) {
            idleFrames = 0;
            playingFidget = false;
            fidgetPlayTime = 0.0f;

            // X inverted to match world coords
            joypad_inputs_t aimInputs = get_game_inputs();
            float rawAimX = -apply_deadzone(aimInputs.stick_x / 128.0f);
            float rawAimY = apply_deadzone(aimInputs.stick_y / 128.0f);
            float rawMag = sqrtf(rawAimX * rawAimX + rawAimY * rawAimY);

            // aim grace: remember the last pushed direction for a moment after the stick
            // goes back to neutral
            if (rawMag > AIM_GRACE_THRESHOLD) {
                lastValidAimX = rawAimX;
                lastValidAimY = rawAimY;
                aimGraceTimer = AIM_GRACE_DURATION;
            } else {
                aimGraceTimer -= deltaTime;
                if (aimGraceTimer <= 0.0f) {
                    lastValidAimX = 0.0f;
                    lastValidAimY = 0.0f;
                    aimGraceTimer = 0.0f;
                }
            }

            // the arc always uses the live stick, so it retracts when released
            jumpAimX = rawAimX;
            jumpAimY = rawAimY;

            // 0 = straight up, 1 = full directional
            float aimMag = sqrtf(jumpAimX * jumpAimX + jumpAimY * jumpAimY);
            if (aimMag > 1.0f) aimMag = 1.0f;

            if (aimMag > 0.3f) {
                playerState.playerAngle = atan2f(-jumpAimX, jumpAimY);
            }

            float prevChargeTime = jumpChargeTime;
            float comboChargeMult = (jumpComboCount == 0) ? JUMP_COMBO_CHARGE_MULT_1 :
                                    (jumpComboCount == 1) ? JUMP_COMBO_CHARGE_MULT_2 :
                                                            JUMP_COMBO_CHARGE_MULT_3;
            float chargeRate = deltaTime * comboChargeMult;
            jumpChargeTime += chargeRate;

            // squash while charging, added on top of the landing squash. the spring only
            // drives landingSquash, chargeSquash is held
            float chargeRatio = jumpChargeTime / maxChargeTime;
            if (chargeRatio > 1.0f) chargeRatio = 1.0f;

            chargeSquash = chargeRatio * 0.25f;  // 0 to 0.25

            squashScale = 1.0f - landingSquash - chargeSquash;
            squashVelocity = 0.0f;  // Hold the squash, don't spring back yet

            if (prevChargeTime < hopThreshold && jumpChargeTime >= hopThreshold) {
                attach_anim_if_different(&torsoAnimJumpCharge, &torsoSkel);
                t3d_anim_set_time(&torsoAnimJumpCharge, 0.0f);
                t3d_anim_set_playing(&torsoAnimJumpCharge, true);
            }

            if (jumpChargeTime >= hopThreshold) {
                if (torsoAnimJumpCharge.animRef != NULL && torsoAnimJumpCharge.isPlaying) {
                    t3d_anim_update(&torsoAnimJumpCharge, deltaTime);
                }
            } else {
                if (torsoAnimIdle.animRef != NULL && torsoAnimIdle.isPlaying) {
                    t3d_anim_update(&torsoAnimIdle, deltaTime);
                }
            }

            // less sideways range
            const float HORIZONTAL_SCALE = 0.4f;

            // clamp and hold the squash until release
            if (jumpChargeTime > maxChargeTime) {
                jumpChargeTime = maxChargeTime;
                chargeSquash = 0.25f;  // Max charge squash
                squashScale = 1.0f - landingSquash - chargeSquash;
                squashVelocity = 0.0f;
            }

            // release: short tap = hop, longer = charge jump
            if (released.a) {
                isCharging = false;
                isJumping = true;
                isLanding = false;
                isMoving = false;
                playerState.canJump = false;
                playerState.canMove = false;
                playerState.canRotate = false;
                jumpAnimPaused = false;

                // stick neutral but pushed recently -> use the remembered direction
                float execAimX = jumpAimX;
                float execAimY = jumpAimY;
                float execMag = aimMag;
                if (execMag < AIM_GRACE_THRESHOLD) {
                    execAimX = lastValidAimX;
                    execAimY = lastValidAimY;
                    execMag = sqrtf(execAimX * execAimX + execAimY * execAimY);
                    if (execMag > 1.0f) execMag = 1.0f;
                }

                if (jumpChargeTime < hopThreshold) {
                    // hop: stick direction, or facing if no stick
                    playerState.velY = hopVelocityY;
                    landingSquash = 0.0f;
                    chargeSquash = 0.0f;
                    squashScale = 1.1f;
                    squashVelocity = 1.0f;
                    if (execMag > 0.1f) {
                        playerState.velX = holdX;
                        playerState.velZ = holdZ;
                    } else {
                        playerState.velX = holdX;
                        playerState.velZ = holdZ;
                    }
                } else {
                    // charge jump, uses the stick. later combo jumps hit harder
                    float comboPowerMult = (jumpComboCount == 0) ? JUMP_COMBO_POWER_MULT_1 :
                                           (jumpComboCount == 1) ? JUMP_COMBO_POWER_MULT_2 :
                                                                   JUMP_COMBO_POWER_MULT_3;
                    float jumpVelY = (chargeJumpEarlyBase + jumpChargeTime * chargeJumpEarlyMultiplier) * comboPowerMult;
                    // chargepad 2x jump buff
                    if (buffJumpActive) {
                        jumpVelY *= 2.0f;
                        buffJumpActive = false;
                        debugf("Jump buff consumed! 2x height!\n");
                    }
                    playerState.velY = jumpVelY;
                    wav64_play(&sfxJumpSound, 2);
                    float forward = (3.0f + 2.0f * jumpChargeTime) * FPS_SCALE * execMag * comboPowerMult;
                    if (execMag > 0.1f) {
                        // same scale on both axes so diagonals aren't faster
                        playerState.velX = (execAimX / execMag) * forward * HORIZONTAL_SCALE;
                        playerState.velZ = (execAimY / execMag) * forward * HORIZONTAL_SCALE;
                    } else {
                        playerState.velX = 0.0f;
                        playerState.velZ = 0.0f;
                    }
                    landingSquash = 0.0f;
                    chargeSquash = 0.0f;
                    float chargeRatio = jumpChargeTime / maxChargeTime;
                    squashScale = 1.1f + chargeRatio * 0.15f;  // 1.1 to 1.25
                    squashVelocity = 1.0f + chargeRatio * 1.0f;
                }
                // only aimed jumps keep the combo going
                lastJumpWasAimed = (execMag > 0.1f);

                // pick launch anim from combo count
                currentLaunchAnim = &torsoAnimJumpLaunch;
                const char* animName = "launch";
                if (jumpComboCount == 1 && torsoAnimJumpDouble.animRef != NULL) {
                    currentLaunchAnim = &torsoAnimJumpDouble;
                    animName = "DOUBLE";
                } else if (jumpComboCount == 2 && torsoAnimJumpTriple.animRef != NULL) {
                    currentLaunchAnim = &torsoAnimJumpTriple;
                    animName = "TRIPLE";
                }
                debugf("JUMP LAUNCH: combo=%d anim=%s duration=%.2f\n", jumpComboCount, animName,
                       currentLaunchAnim->animRef ? currentLaunchAnim->animRef->duration : -1.0f);
                attach_anim_if_different(currentLaunchAnim, &torsoSkel);
                t3d_anim_set_time(currentLaunchAnim, 0.0f);
                t3d_anim_set_playing(currentLaunchAnim, true);
            }

            if (isCharging && pressed.b) {
                isCharging = false;
                isMoving = false;
                jumpChargeTime = 0.0f;
                landingSquash = 0.0f;
                chargeSquash = 0.0f;
                squashScale = 1.0f;
                squashVelocity = 0.0f;
                jumpAimX = 0.0f;
                jumpAimY = 0.0f;
                attach_anim_if_different(&torsoAnimIdle, &torsoSkel);
                t3d_anim_set_time(&torsoAnimIdle, 0.0f);
                t3d_anim_set_playing(&torsoAnimIdle, true);
                playerState.canMove = true;
                playerState.canRotate = true;
                playerState.canJump = true;
            }
        }
        // in the air
        else if (isJumping) {
            // landed on a slope and started sliding: leave the jump state, the slide
            // block takes over next frame. canJump comes back when the slide ends
            if (playerState.isSliding && playerState.isGrounded) {
                isJumping = false;
                isLanding = false;
                jumpAnimPaused = false;
                playerState.currentJumps = 0;
            }

            idleFrames = 0;
            playingFidget = false;
            fidgetPlayTime = 0.0f;

            // landing
            if (isLanding) {
                if (torsoAnimJumpLand.animRef != NULL) {
                    if (torsoAnimJumpLand.isPlaying) {
                        playerState.canJump = true;
                        t3d_anim_update(&torsoAnimJumpLand, deltaTime);
                        joypad_inputs_t aimInputs = get_game_inputs();
                        float rawAimX = -apply_deadzone(aimInputs.stick_x / 128.0f);
                        float rawAimY = apply_deadzone(aimInputs.stick_y / 128.0f);
                        if(rawAimX != 0.0f || rawAimY != 0.0f)
                        {
                            // moving cancels the landing anim
                            isLanding = false;
                            t3d_anim_set_playing(&torsoAnimJumpLand, false);
                            isMoving = true;
                            playerState.canMove = true;
                            playerState.canRotate = true;
                        }
                        // slow down while landing, but the stick doesn't cancel the anim
                        playerState.velX *= 0.8f;
                        playerState.velZ *= 0.8f;
                    }
                    // land anim done, hold the last frame then exit
                    if (!torsoAnimJumpLand.isPlaying) {
                        t3d_anim_set_time(&torsoAnimJumpLand, torsoAnimJumpLand.animRef->duration);
                        isJumping = false;
                        isLanding = false;
                        isMoving = true;
                        playerState.canMove = true;
                        playerState.canRotate = true;
                    }
                } else {
                    isJumping = false;
                    isLanding = false;
                    isMoving = true;
                    playerState.canMove = true;
                    playerState.canRotate = true;
                }
            }
            // launch (rising / mid-air)
            else if (!jumpAnimPaused) {
                // Wall kick: A (or buffered A) shortly after touching a wall. Fixed velocity,
                // incoming speed doesn't matter. Not allowed for a few frames after leaving
                // the ground.
                bool wallKickInput = pressed.a || wallJumpInputBuffer > 0;
                bool pastGracePeriod = framesSinceGrounded >= WALL_JUMP_GRACE_FRAMES;
                if (playerState.wallHitTimer > 0 && wallKickInput && !playerState.isGrounded && pastGracePeriod) {
                    wallJumpInputBuffer = 0;
                    #define WALL_KICK_VEL_Y 8.0f     // Fixed upward velocity
                    #define WALL_KICK_VEL_XZ 4.0f    // Fixed horizontal push away from wall

                    // wall normal points away from the wall
                    float awayX = playerState.wallNormalX;
                    float awayZ = playerState.wallNormalZ;

                    // reflect the facing direction off the wall instead of just pushing away,
                    // so you can aim kicks by turning mid-air

                    float facingX = -sinf(playerState.playerAngle);
                    float facingZ = cosf(playerState.playerAngle);

                    // reflected = d - 2 * (d . n) * n
                    float dot = facingX * awayX + facingZ * awayZ;
                    float reflectedX = facingX - 2.0f * dot * awayX;
                    float reflectedZ = facingZ - 2.0f * dot * awayZ;

                    float reflectedLen = sqrtf(reflectedX * reflectedX + reflectedZ * reflectedZ);
                    if (reflectedLen > 0.01f) {
                        playerState.velX = (reflectedX / reflectedLen) * WALL_KICK_VEL_XZ;
                        playerState.velZ = (reflectedZ / reflectedLen) * WALL_KICK_VEL_XZ;
                        torsoWallJumpAngle = atan2f(-(reflectedX / reflectedLen), (reflectedZ / reflectedLen));
                    } else {
                        // fallback: straight away from the wall
                        playerState.velX = awayX * WALL_KICK_VEL_XZ;
                        playerState.velZ = awayZ * WALL_KICK_VEL_XZ;
                        torsoWallJumpAngle = atan2f(-awayX, awayZ);
                    }

                    playerState.velY = WALL_KICK_VEL_Y;
                    playerState.playerAngle = torsoWallJumpAngle;
                    torsoIsWallJumping = true;

                    playerState.canMove = false;
                    playerState.canRotate = false;

                    // so you can't chain kicks every frame
                    playerState.wallHitTimer = 0;

                    // for the landing squash
                    jumpPeakY = cubeY;

                    // wall kicks use the default launch anim and reset the combo
                    jumpComboCount = 0;
                    currentLaunchAnim = &torsoAnimJumpLaunch;
                    if (currentLaunchAnim->animRef != NULL) {
                        t3d_anim_set_time(currentLaunchAnim, 0.0f);
                        t3d_anim_set_playing(currentLaunchAnim, true);
                    }

                    // dust at the contact point, slightly into the wall
                    spawn_dust_particles(cubeX - awayX * 5.0f, cubeY, cubeZ - awayZ * 5.0f, 3);

                    debugf("Wall kick! Away: %.2f, %.2f\n", awayX, awayZ);
                }
                if (currentLaunchAnim != NULL && currentLaunchAnim->animRef != NULL &&
                    currentLaunchAnim->targetsQuat != NULL) {
                    t3d_anim_update(currentLaunchAnim, deltaTime);
                    static int jumpFrameCount = 0;
                    if (jumpFrameCount < 10) {
                        const char* animName = (currentLaunchAnim == &torsoAnimJumpLaunch) ? "launch" :
                                               (currentLaunchAnim == &torsoAnimJumpDouble) ? "DOUBLE" :
                                               (currentLaunchAnim == &torsoAnimJumpTriple) ? "TRIPLE" : "other";
                        debugf("UPDATE: %s time=%.3f dur=%.3f\n", animName, currentLaunchAnim->time, currentLaunchAnim->animRef->duration);
                        jumpFrameCount++;
                    }
                    if (currentLaunchAnim->animRef->duration > 0.0f) {
                        float animProgress = currentLaunchAnim->time / currentLaunchAnim->animRef->duration;
                        // each jump type pauses at its own point so the flips can finish
                        float pauseThreshold = (currentLaunchAnim == &torsoAnimJumpTriple) ? JUMP_ANIM_PROGRESS_3 :
                                               (currentLaunchAnim == &torsoAnimJumpDouble) ? JUMP_ANIM_PROGRESS_2 :
                                                                                            JUMP_ANIM_PROGRESS_1;
                        if (animProgress > pauseThreshold && !playerState.isGrounded) {
                            jumpAnimPaused = true;
                            t3d_anim_set_playing(currentLaunchAnim, false);
                            jumpFrameCount = 0;
                        }
                    }
                } else {
                    // no launch anim: crude fallback
                    if (playerState.velY < 0.0f && !playerState.isGrounded) {
                        jumpAnimPaused = true;
                    }
                }

                // landed mid-launch, go to landing
                if (playerState.isGrounded && !playerState.isSliding) {
                    playerState.velX *= 0.8f;
                    playerState.velZ *= 0.8f;
                    jumpAnimPaused = true;
                }
            }
            // Wall kick again while falling (anim paused), same rules as above.
            bool wallKickInputFalling = pressed.a || wallJumpInputBuffer > 0;
            bool pastGracePeriodFalling = framesSinceGrounded >= WALL_JUMP_GRACE_FRAMES;
            if (jumpAnimPaused && !playerState.isGrounded && playerState.wallHitTimer > 0 && wallKickInputFalling && pastGracePeriodFalling) {
                wallJumpInputBuffer = 0;
                float awayX = playerState.wallNormalX;
                float awayZ = playerState.wallNormalZ;

                float facingX = -sinf(playerState.playerAngle);
                float facingZ = cosf(playerState.playerAngle);
                float dot = facingX * awayX + facingZ * awayZ;
                float reflectedX = facingX - 2.0f * dot * awayX;
                float reflectedZ = facingZ - 2.0f * dot * awayZ;

                float reflectedLen = sqrtf(reflectedX * reflectedX + reflectedZ * reflectedZ);
                if (reflectedLen > 0.01f) {
                    playerState.velX = (reflectedX / reflectedLen) * WALL_KICK_VEL_XZ;
                    playerState.velZ = (reflectedZ / reflectedLen) * WALL_KICK_VEL_XZ;
                    torsoWallJumpAngle = atan2f(-(reflectedX / reflectedLen), (reflectedZ / reflectedLen));
                } else {
                    playerState.velX = awayX * WALL_KICK_VEL_XZ;
                    playerState.velZ = awayZ * WALL_KICK_VEL_XZ;
                    torsoWallJumpAngle = atan2f(-awayX, awayZ);
                }

                playerState.velY = WALL_KICK_VEL_Y;
                playerState.playerAngle = torsoWallJumpAngle;
                torsoIsWallJumping = true;

                playerState.canMove = false;
                playerState.canRotate = false;

                playerState.wallHitTimer = 0;
                jumpPeakY = cubeY;
                jumpAnimPaused = false;
                jumpComboCount = 0;
                currentLaunchAnim = &torsoAnimJumpLaunch;
                if (currentLaunchAnim->animRef != NULL) {
                    t3d_anim_set_time(currentLaunchAnim, 0.0f);
                    t3d_anim_set_playing(currentLaunchAnim, true);
                }

                spawn_dust_particles(cubeX - awayX * 5.0f, cubeY, cubeZ - awayZ * 5.0f, 3);

                debugf("Wall kick (falling)! Away: %.2f, %.2f\n", awayX, awayZ);
            }
            // landing (from paused or launch)
            if (jumpAnimPaused && playerState.isGrounded && !playerState.isSliding) {
                jumpAnimPaused = false;
                playerState.canJump = true;
                torsoIsWallJumping = false;
                playerState.canMove = true;
                playerState.canRotate = true;

                // fall distance drives the landing effects
                float fallDistance = jumpPeakY - cubeY;
                float squashAmount = (fallDistance - 30.0f) / 170.0f;
                if (squashAmount < 0.0f) squashAmount = 0.0f;
                if (squashAmount > 1.0f) squashAmount = 1.0f;

                // A held/pressed on landing: skip the land anim and start charging right away
                joypad_buttons_t heldNow = get_game_buttons_held();
                bool wantsBufferedJump = (jumpBufferTimer > 0.0f || heldNow.a || pressed.a);

                if (wantsBufferedJump) {
                    isLanding = false;
                    isJumping = false;
                    isCharging = true;
                    isBufferedCharge = true;  // gets the buffered charge bonus
                    jumpChargeTime = 0.01f; // just above 0 so the charge shows
                    jumpBufferTimer = 0.0f;

                    // combo goes 0 -> 1 -> 2, then starts over
                    if (jumpComboCount < 2) {
                        jumpComboCount++;
                        debugf("BUFFERED JUMP: combo now %d\n", jumpComboCount);
                    } else {
                        jumpComboCount = 0;
                        debugf("BUFFERED JUMP: reset combo after triple\n");
                    }
                    jumpComboTimer = 0.0f;
                    playerState.velX = 0.0f;
                    playerState.velZ = 0.0f;
                    playerState.canMove = false;
                    playerState.canRotate = true;

                    // springs back
                    landingSquash = squashAmount * 0.75f;  // 0.0 to 0.75
                    chargeSquash = 0.0f;
                    squashScale = 1.0f - landingSquash - chargeSquash;
                    squashVelocity = 0.0f;

                    // dust even for buffered jumps
                    if (fallDistance > 20.0f) {
                        int dustCount = 2 + (int)(squashAmount * 2);
                        spawn_dust_particles(cubeX, bestGroundY, cubeZ, dustCount);
                    }

                    // seed the aim from the stick so the arc shows right away
                    joypad_inputs_t inputs = joypad_get_inputs(JOYPAD_PORT_1);
                    jumpAimX = inputs.stick_x / 128.0f;
                    jumpAimY = inputs.stick_y / 128.0f;
                    lastValidAimX = 0.0f;
                    lastValidAimY = 0.0f;
                    aimGraceTimer = 0.0f;

                    // the arc itself shows once jumpChargeTime >= hopThreshold (draw code)
                    if (torsoAnimJumpCharge.animRef != NULL) {
                        attach_anim_if_different(&torsoAnimJumpCharge, &torsoSkel);
                        t3d_anim_set_time(&torsoAnimJumpCharge, 0.0f);
                        t3d_anim_set_playing(&torsoAnimJumpCharge, true);
                    }
                } else {
                    // normal landing
                    isLanding = true;

                    // JUMP_COMBO_WINDOW to start the next combo jump
                    jumpComboTimer = JUMP_COMBO_WINDOW;
                    debugf("LANDING: combo timer set to %.2f, current combo=%d\n", jumpComboTimer, jumpComboCount);

                    landingSquash = squashAmount * 0.75f;
                    chargeSquash = 0.0f;
                    squashScale = 1.0f - landingSquash;
                    squashVelocity = 0.0f;

                    if (fallDistance > 40.0f) {
                        int dustCount = 2 + (int)(squashAmount * 2);  // 2-4 dust puffs
                        spawn_dust_particles(cubeX, bestGroundY, cubeZ, dustCount);
                    }

                    // 200+ units of fall: shake + stars
                    if (fallDistance > 200.0f) {
                        float shakeStrength = 6.0f + (fallDistance - 200.0f) / 50.0f;
                        if (shakeStrength > 15.0f) shakeStrength = 15.0f;
                        trigger_screen_shake(shakeStrength);
                        spawn_impact_stars();
                    }

                    if (torsoAnimJumpLand.animRef != NULL) {
                        attach_anim_if_different(&torsoAnimJumpLand, &torsoSkel);
                        t3d_anim_set_time(&torsoAnimJumpLand, 0.0f);
                        t3d_anim_set_playing(&torsoAnimJumpLand, true);
                    } else {
                        isJumping = false;
                        isLanding = false;
                        isMoving = true;
                        playerState.canMove = true;
                        playerState.canRotate = true;
                    }
                }
            }
        }
        // falling but not in a jump. sliding counts as grounded
        else if (!playerState.isGrounded && !isJumping && !playerState.isSliding) {
            idleFrames = 0;
            playingFidget = false;
            fidgetPlayTime = 0.0f;
            isMoving = false; // prevent playerAngle changes while falling
            isJumping = true;
            isLanding = false;
            jumpAnimPaused = true;
            // first frame of the land anim works as a falling pose
            if (torsoAnimJumpLand.animRef != NULL) {
                attach_anim_if_different(&torsoAnimJumpLand, &torsoSkel);
                t3d_anim_set_time(&torsoAnimJumpLand, 0.0f);
                t3d_anim_set_playing(&torsoAnimJumpLand, false);
            } else if (torsoAnimJumpLaunch.animRef != NULL) {
                attach_anim_if_different(&torsoAnimJumpLaunch, &torsoSkel);
                t3d_anim_set_time(&torsoAnimJumpLaunch, torsoAnimJumpLaunch.animRef->duration);
                t3d_anim_set_playing(&torsoAnimJumpLaunch, false);
            }
            playerState.canMove = false;
            playerState.canRotate = false;
        }
        // sliding
        else if (playerState.isSliding) {
            // play slide anim, turn to face downhill
            idleFrames = 0;
            playingFidget = false;
            isJumping = false;
            jumpAnimPaused = false;
            isSlideRecovering = false;
            playerState.canMove = true;
            playerState.canRotate = false;  // We handle rotation manually

            float slopeDirX = playerState.slopeNormalX;
            float slopeDirZ = playerState.slopeNormalZ;

            float targetAngle = atan2f(-slopeDirX, slopeDirZ);

            float angleDiff = targetAngle - playerState.playerAngle;
            while (angleDiff > 3.14159265f) angleDiff -= 6.28318530f;
            while (angleDiff < -3.14159265f) angleDiff += 6.28318530f;

            // rad/s
            const float SLIDE_TURN_SPEED = 8.0f;
            float maxTurn = SLIDE_TURN_SPEED * deltaTime;
            if (angleDiff > maxTurn) angleDiff = maxTurn;
            else if (angleDiff < -maxTurn) angleDiff = -maxTurn;

            playerState.playerAngle += angleDiff;
            while (playerState.playerAngle > 3.14159265f) playerState.playerAngle -= 6.28318530f;
            while (playerState.playerAngle < -3.14159265f) playerState.playerAngle += 6.28318530f;

            // always the front slide, we turn to face downhill anyway
            isSlidingFront = true;
            if (torsoHasAnims && torsoAnimSlideFront.animRef != NULL) {
                if (!wasSliding) {
                    t3d_anim_set_time(&torsoAnimSlideFront, 0.0f);
                    t3d_anim_set_playing(&torsoAnimSlideFront, true);
                }
                attach_anim_if_different(&torsoAnimSlideFront, &torsoSkel);

                // play once, hold last frame
                float animDuration = torsoAnimSlideFront.animRef->duration;
                if (torsoAnimSlideFront.time < animDuration && skeleton_is_valid(&torsoSkel)) {
                    t3d_anim_update(&torsoAnimSlideFront, deltaTime);
                }
            }
            wasSliding = true;
        }
        // slide recovery
        else if (wasSliding && !isSlideRecovering) {
            isSlideRecovering = true;
            slideRecoverTime = 0.0f;
            playerState.canMove = false;
            playerState.canRotate = false;
            T3DAnim* recoverAnim = isSlidingFront ? &torsoAnimSlideFrontRecover : &torsoAnimSlideBackRecover;
            if (torsoHasAnims && recoverAnim->animRef != NULL) {
                attach_anim_if_different(recoverAnim, &torsoSkel);
                t3d_anim_set_time(recoverAnim, 0.0f);
                t3d_anim_set_playing(recoverAnim, true);
            } else {
                isSlideRecovering = false;
                playerState.canMove = true;
                playerState.canRotate = true;
                playerState.canJump = true;
            }
            wasSliding = false;
        }
        else if (isSlideRecovering) {
            playerState.canMove = false;
            playerState.canRotate = false;
            T3DAnim* recoverAnim = isSlidingFront ? &torsoAnimSlideFrontRecover : &torsoAnimSlideBackRecover;
            if (torsoHasAnims && recoverAnim->animRef != NULL) {
                slideRecoverTime += deltaTime;
                if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(recoverAnim, deltaTime);

                if (slideRecoverTime >= recoverAnim->animRef->duration) {
                    isSlideRecovering = false;
                    slideRecoverTime = 0.0f;
                    playerState.canMove = true;
                    playerState.canRotate = true;
                    playerState.canJump = true;
                }
            } else {
                isSlideRecovering = false;
                playerState.canMove = true;
                playerState.canRotate = true;
                playerState.canJump = true;
            }
        }
        // combo timer only runs on the ground while idle-ish
        if (playerState.isGrounded && !isCharging && !isJumping && jumpComboTimer > 0.0f) {
            jumpComboTimer -= deltaTime;
            if (jumpComboTimer <= 0.0f) {
                jumpComboCount = 0;
                jumpComboTimer = 0.0f;
            }
        }
        // walking
        if (isMoving && !isCharging && !isJumping && !isLanding && !isSlideRecovering) {
            idleFrames = 0;
            playingFidget = false;
            fidgetPlayTime = 0.0f;

            // slow walk under 50% stick, fast walk above
            joypad_inputs_t walkInputs = get_game_inputs();
            float stickX = walkInputs.stick_x / 128.0f;
            float stickY = walkInputs.stick_y / 128.0f;
            float stickMag = sqrtf(stickX * stickX + stickY * stickY);

            if (stickMag < 0.5f && torsoAnimWalkSlow.animRef) {
                attach_anim_if_different(&torsoAnimWalkSlow, &torsoSkel);
                if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&torsoAnimWalkSlow, deltaTime);
            } else {
                attach_anim_if_different(&torsoAnimWalk, &torsoSkel);
                if (torsoAnimWalk.animRef && skeleton_is_valid(&torsoSkel)) t3d_anim_update(&torsoAnimWalk, deltaTime);
            }
        }
        // idle
        else if (canIdle && torsoAnimWait.animRef && torsoAnimIdle.animRef) {
            float fidgetDuration = torsoAnimWait.animRef->duration;

            if (playingFidget) {
                fidgetPlayTime += deltaTime;
                if (fidgetPlayTime < fidgetDuration) {
                    if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&torsoAnimWait, deltaTime);
                } else {
                    playingFidget = false;
                    fidgetPlayTime = 0.0f;
                    idleFrames = 0;
                }
            }
            else if (idleFrames >= IDLE_WAIT_FRAMES) {
                playingFidget = true;
                fidgetPlayTime = 0.0f;
                idleFrames = 0;
                attach_anim_if_different(&torsoAnimWait, &torsoSkel);
                t3d_anim_set_time(&torsoAnimWait, 0.0f);
                t3d_anim_set_playing(&torsoAnimWait, true);
            }
            else {
                idleFrames++;
                attach_anim_if_different(&torsoAnimIdle, &torsoSkel);
                if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&torsoAnimIdle, deltaTime);
            }
        }
        // in the air, not jumping
        else if (!isJumping && torsoAnimIdle.animRef) {
            idleFrames = 0;
            playingFidget = false;
            fidgetPlayTime = 0.0f;
            attach_anim_if_different(&torsoAnimIdle, &torsoSkel);
            if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&torsoAnimIdle, deltaTime);
        }
        }

        // keep facing away from the wall during a wall jump
        if (torsoIsWallJumping && !playerState.isGrounded) {
            playerState.playerAngle = torsoWallJumpAngle;
        }

        static int skelDebugCount = 0;
        if (skelDebugCount < 3) {
            debugf("TORSO_SKEL_UPDATE: frame %d\n", skelDebugCount);
            skelDebugCount++;
        }
        if (skeleton_is_valid(&torsoSkel)) {
            t3d_skeleton_update(&torsoSkel);
        }
    }
    // Arms
    else if (currentPart == PART_ARMS && armsHasAnims) {
        static bool armsDebugPrinted = false;
        if (!armsDebugPrinted) {
            debugf("ARMS MODE ACTIVE: armsHasAnims=%d\n", armsHasAnims);
            armsDebugPrinted = true;
        }
        joypad_buttons_t pressed = get_game_buttons_pressed();
        joypad_buttons_t held = get_game_buttons_held();

        // jump buffer
        if (pressed.a && !playerState.isGrounded && !isJumping) {
            jumpBufferTimer = JUMP_BUFFER_TIME;
        }
        if (jumpBufferTimer > 0.0f) {
            jumpBufferTimer -= deltaTime;
        }

        // wall jump grace frames
        #define ARMS_WALL_JUMP_GRACE_FRAMES 5
        static int armsFramesSinceGrounded = 0;
        if (playerState.isGrounded) {
            armsFramesSinceGrounded = 0;
        } else if (armsFramesSinceGrounded < 100) {
            armsFramesSinceGrounded++;
        }

        if (playerIsDead) {
            if (armsAnimDeath.animRef != NULL) {
                attach_anim_if_different(&armsAnimDeath, &torsoSkel);
                t3d_anim_update(&armsAnimDeath, deltaTime);
            }
        }
        else if (playerIsHurt) {
            playerHurtAnimTime += deltaTime;
            if (playerCurrentPainAnim != NULL && playerCurrentPainAnim->animRef != NULL) {
                if (!playerCurrentPainAnim->isPlaying || playerHurtAnimTime > playerCurrentPainAnim->animRef->duration) {
                    playerIsHurt = false;
                    playerHurtAnimTime = 0.0f;
                    playerCurrentPainAnim = NULL;
                } else {
                    t3d_anim_update(playerCurrentPainAnim, deltaTime);
                }
            } else {
                playerIsHurt = false;
                playerHurtAnimTime = 0.0f;
                playerCurrentPainAnim = NULL;
            }
        }
        // spin attack (B)
        else if (armsIsSpinning) {
            armsSpinTime += deltaTime;
            if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&armsAnimAtkSpin, deltaTime);

            // sparks every few frames
            static int spinElectricFrame = 0;
            spinElectricFrame++;
            if (spinElectricFrame >= 3) {
                spawn_electric_particles(cubeX, cubeY + 10.0f, cubeZ, 2);
                spinElectricFrame = 0;
            }

            if (armsAnimAtkSpin.animRef) {
                float spinProgress = armsSpinTime / armsAnimAtkSpin.animRef->duration;

                // can move for the first 55% of the spin
                if (spinProgress < 0.55f) {
                    playerState.canMove = true;
                    playerState.canRotate = true;
                } else {
                    playerState.canMove = false;
                    playerState.canRotate = false;
                    playerState.velX *= 0.8f;
                    playerState.velZ *= 0.8f;
                }

                if (armsSpinTime >= armsAnimAtkSpin.animRef->duration) {
                    armsIsSpinning = false;
                    armsSpinTime = 0.0f;
                    playerState.canMove = true;
                    playerState.canRotate = true;
                    playerState.velX = 0.0f;
                    playerState.velZ = 0.0f;
                }
            }
        }
        // glide (double jump in the air)
        else if (armsIsGliding) {
            armsSpinTime += deltaTime;
            if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&armsAnimAtkSpin, deltaTime);

            // sparks every few frames
            static int glideElectricFrame = 0;
            glideElectricFrame++;
            if (glideElectricFrame >= 3) {
                spawn_electric_particles(cubeX, cubeY + 10.0f, cubeZ, 2);
                glideElectricFrame = 0;
            }

            if (playerState.isGrounded) {
                armsIsGliding = false;
                armsHasDoubleJumped = false;
                playerState.isGliding = false;
                if (buffGlideActive) {
                    buffGlideActive = false;
                    debugf("Glide buff consumed!\n");
                }
                armsSpinTime = 0.0f;
            } else if (armsAnimAtkSpin.animRef && armsSpinTime >= armsAnimAtkSpin.animRef->duration) {
                // anim done but still airborne: stop gliding, keep hasDoubleJumped
                armsIsGliding = false;
                playerState.isGliding = false;
                if (buffGlideActive) {
                    buffGlideActive = false;
                    debugf("Glide buff consumed!\n");
                }
                armsSpinTime = 0.0f;
            }
        }
        // whip attack (C-up)
        else if (armsIsWhipping) {
            armsWhipTime += deltaTime;
            if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&armsAnimAtkWhip, deltaTime);

            if (armsAnimAtkWhip.animRef && armsWhipTime >= armsAnimAtkWhip.animRef->duration) {
                armsIsWhipping = false;
                armsWhipTime = 0.0f;
                playerState.canMove = true;
                playerState.canRotate = true;
            }
        }
        // jumping / landing
        else if (isJumping) {
            // wall kick, same grace rule as torso
            bool armsPastGracePeriod = armsFramesSinceGrounded >= ARMS_WALL_JUMP_GRACE_FRAMES;
            if (playerState.wallHitTimer > 0 && pressed.a && !playerState.isGrounded && armsPastGracePeriod) {
                #define ARMS_WALL_KICK_VEL_Y 8.0f
                #define ARMS_WALL_KICK_VEL_XZ 4.0f

                float awayX = playerState.wallNormalX;
                float awayZ = playerState.wallNormalZ;

                // reflect facing off the wall, same as torso
                float facingX = -sinf(playerState.playerAngle);
                float facingZ = cosf(playerState.playerAngle);
                float dot = facingX * awayX + facingZ * awayZ;
                float reflectedX = facingX - 2.0f * dot * awayX;
                float reflectedZ = facingZ - 2.0f * dot * awayZ;

                float reflectedLen = sqrtf(reflectedX * reflectedX + reflectedZ * reflectedZ);
                if (reflectedLen > 0.01f) {
                    playerState.velX = (reflectedX / reflectedLen) * ARMS_WALL_KICK_VEL_XZ;
                    playerState.velZ = (reflectedZ / reflectedLen) * ARMS_WALL_KICK_VEL_XZ;
                    armsWallJumpAngle = atan2f(-(reflectedX / reflectedLen), (reflectedZ / reflectedLen));
                } else {
                    playerState.velX = awayX * ARMS_WALL_KICK_VEL_XZ;
                    playerState.velZ = awayZ * ARMS_WALL_KICK_VEL_XZ;
                    armsWallJumpAngle = atan2f(-awayX, awayZ);
                }

                playerState.velY = ARMS_WALL_KICK_VEL_Y;
                playerState.playerAngle = armsWallJumpAngle;
                armsIsWallJumping = true;

                playerState.canMove = false;
                playerState.canRotate = false;

                playerState.wallHitTimer = 0;

                // allow a glide after a wall kick
                armsHasDoubleJumped = false;
                armsIsGliding = false;
                playerState.isGliding = false;

                attach_anim_if_different(&armsAnimJump, &torsoSkel);
                t3d_anim_set_time(&armsAnimJump, 0.0f);
                t3d_anim_set_playing(&armsAnimJump, true);

                spawn_dust_particles(cubeX - awayX * 5.0f, cubeY, cubeZ - awayZ * 5.0f, 3);

                debugf("Arms wall kick! Away: %.2f, %.2f\n", awayX, awayZ);
            }
            // B in the air: spin / glide, can cancel a wall jump
            else if (pressed.b && !armsHasDoubleJumped && !armsIsGliding) {
                armsHasDoubleJumped = true;
                armsIsGliding = true;
                playerState.isGliding = true;
                armsSpinTime = 0.0f;
                // cancelling the wall jump gives control back
                armsIsWallJumping = false;
                playerState.canMove = true;
                playerState.canRotate = true;
                // small up boost + forward push
                playerState.velY = 2.0f;
                float forwardBoost = 4.0f;
                playerState.velX += sinf(playerState.playerAngle) * forwardBoost;
                playerState.velZ += cosf(playerState.playerAngle) * forwardBoost;
                attach_anim_if_different(&armsAnimAtkSpin, &torsoSkel);
                t3d_anim_set_time(&armsAnimAtkSpin, 0.0f);
                t3d_anim_set_playing(&armsAnimAtkSpin, true);
            }
            else if (!armsIsGliding && armsAnimJump.animRef) {
                if (skeleton_is_valid(&torsoSkel) && anim_is_safe_to_update(&armsAnimJump)) t3d_anim_update(&armsAnimJump, deltaTime);
            }
        }
        else if (isLanding) {
            // landing, A cancels it into another jump
            bool wantsJump = (pressed.a || jumpBufferTimer > 0.0f || held.a);
            bool canJump = (playerState.canJump || isLanding);

            if (wantsJump && canJump) {
                isLanding = false;
                isJumping = true;
                playerState.velY = 8.0f;
                playerState.isGrounded = false;
                playerState.canJump = false;
                armsHasDoubleJumped = false;
                jumpBufferTimer = 0.0f;
                coyoteTimer = 0.0f;

                spawn_dust_particles(cubeX, cubeY, cubeZ, 2);

                attach_anim_if_different(&armsAnimJump, &torsoSkel);
                t3d_anim_set_time(&armsAnimJump, 0.0f);
                t3d_anim_set_playing(&armsAnimJump, true);
            } else if (armsAnimJumpLand.animRef) {
                playerState.canJump = true;  // keep canJump so the landing can be cancelled
                if (skeleton_is_valid(&torsoSkel) && anim_is_safe_to_update(&armsAnimJumpLand)) t3d_anim_update(&armsAnimJumpLand, deltaTime);
                // moving cancels the landing, same as torso
                joypad_inputs_t aimInputs = get_game_inputs();
                float rawAimX = -apply_deadzone(aimInputs.stick_x / 128.0f);
                float rawAimY = apply_deadzone(aimInputs.stick_y / 128.0f);
                if (rawAimX != 0.0f || rawAimY != 0.0f) {
                    isLanding = false;
                    t3d_anim_set_playing(&armsAnimJumpLand, false);
                    playerState.canMove = true;
                    playerState.canRotate = true;
                    playerState.canJump = true;
                }
                else if (!armsAnimJumpLand.isPlaying) {
                    isLanding = false;
                    playerState.canMove = true;
                    playerState.canRotate = true;
                    playerState.canJump = true;
                }
            } else {
                isLanding = false;
            }
        }
        else {
            if (pressed.b && playerState.isGrounded && !armsIsSpinning && !armsIsWhipping) {
                armsIsSpinning = true;
                armsSpinTime = 0.0f;
                playerState.canMove = true;
                playerState.canRotate = true;
                attach_anim_if_different(&armsAnimAtkSpin, &torsoSkel);
                t3d_anim_set_time(&armsAnimAtkSpin, 0.0f);
                t3d_anim_set_playing(&armsAnimAtkSpin, true);
            }
            // whip attack was removed.
            // A = plain jump (no charge), with coyote time + buffer
            else if ((pressed.a || jumpBufferTimer > 0.0f) && (playerState.isGrounded || coyoteTimer > 0.0f) && (playerState.canJump || isLanding)) {
                isLanding = false;
                isJumping = true;
                isLanding = false;
                playerState.velY = 8.0f;  // lower than the other modes
                wav64_play(&sfxJumpSound, 2);
                playerState.isGrounded = false;
                playerState.canJump = false;
                armsHasDoubleJumped = false;
                armsIsGliding = false;
                coyoteTimer = 0.0f;
                jumpBufferTimer = 0.0f;
                jumpPeakY = cubeY;
                attach_anim_if_different(&armsAnimJump, &torsoSkel);
                t3d_anim_set_time(&armsAnimJump, 0.0f);
                t3d_anim_set_playing(&armsAnimJump, true);
            }
            else if (playerState.isSliding && playerState.isGrounded) {
                if (armsAnimSlide.animRef) {
                    attach_anim_if_different(&armsAnimSlide, &torsoSkel);
                    if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&armsAnimSlide, deltaTime);
                }
                float slopeDirX = playerState.slopeNormalX;
                float slopeDirZ = playerState.slopeNormalZ;
                float targetAngle = atan2f(-slopeDirX, slopeDirZ);
                float angleDiff = targetAngle - playerState.playerAngle;
                while (angleDiff > 3.14159265f) angleDiff -= 6.28318530f;
                while (angleDiff < -3.14159265f) angleDiff += 6.28318530f;
                const float SLIDE_TURN_SPEED = 8.0f;
                float maxTurn = SLIDE_TURN_SPEED * deltaTime;
                if (angleDiff > maxTurn) angleDiff = maxTurn;
                else if (angleDiff < -maxTurn) angleDiff = -maxTurn;
                playerState.playerAngle += angleDiff;
            }
            // two walk speeds by stick magnitude
            else if (isMoving) {
                float stickMag = sqrtf(playerState.velX * playerState.velX + playerState.velZ * playerState.velZ);
                float walkThreshold = 3.0f;  // Threshold for fast walk

                if (stickMag > walkThreshold && armsAnimWalk2.animRef) {
                    attach_anim_if_different(&armsAnimWalk2, &torsoSkel);
                    if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&armsAnimWalk2, deltaTime);
                } else if (armsAnimWalk1.animRef) {
                    attach_anim_if_different(&armsAnimWalk1, &torsoSkel);
                    if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&armsAnimWalk1, deltaTime);
                }
            }
            else if (playerState.isGrounded) {
                attach_anim_if_different(&armsAnimIdle, &torsoSkel);
                if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&armsAnimIdle, deltaTime);
            }
            else {
                attach_anim_if_different(&armsAnimIdle, &torsoSkel);
                if (skeleton_is_valid(&torsoSkel)) t3d_anim_update(&armsAnimIdle, deltaTime);
            }
        }

        // arms landing
        if (isJumping && playerState.isGrounded) {
            armsHasDoubleJumped = false;
            armsIsGliding = false;
            armsIsWallJumping = false;
            playerState.isGliding = false;
            playerState.canMove = true;
            playerState.canRotate = true;

            // buffered jump on landing: check before clearing isJumping so the state
            // stays continuous
            if (jumpBufferTimer > 0.0f || held.a || pressed.a) {
                isLanding = false;
                playerState.velY = 8.0f;
                playerState.isGrounded = false;
                playerState.canJump = false;
                armsHasDoubleJumped = false;
                jumpBufferTimer = 0.0f;
                coyoteTimer = 0.0f;

                spawn_dust_particles(cubeX, cubeY, cubeZ, 2);

                attach_anim_if_different(&armsAnimJump, &torsoSkel);
                t3d_anim_set_time(&armsAnimJump, 0.0f);
                t3d_anim_set_playing(&armsAnimJump, true);
            } else {
                isJumping = false;
                isLanding = true;

                // landing squash, same as torso
                float fallDistance = jumpPeakY - cubeY;
                if (fallDistance < 0) fallDistance = 0;
                float squashAmount = fallDistance / 300.0f;  // 0.0 to 1.0 over 300 units
                if (squashAmount > 1.0f) squashAmount = 1.0f;
                landingSquash = squashAmount * 0.75f;  // 0.0 to 0.75
                chargeSquash = 0.0f;
                squashScale = 1.0f - landingSquash;
                squashVelocity = 0.0f;

                // 200+ units of fall: shake + stars
                if (fallDistance > 200.0f) {
                    float shakeStrength = 6.0f + (fallDistance - 200.0f) / 50.0f;
                    if (shakeStrength > 15.0f) shakeStrength = 15.0f;
                    trigger_screen_shake(shakeStrength);
                    spawn_impact_stars();
                }

                int dustCount = 2 + (int)(squashAmount * 2);
                spawn_dust_particles(cubeX, cubeY, cubeZ, dustCount);

                if (armsAnimJumpLand.animRef) {
                    attach_anim_if_different(&armsAnimJumpLand, &torsoSkel);
                    t3d_anim_set_time(&armsAnimJumpLand, 0.0f);
                    t3d_anim_set_playing(&armsAnimJumpLand, true);
                } else {
                    isLanding = false;
                    playerState.canJump = true;
                }
            }
        }

        if (armsIsWallJumping && !playerState.isGrounded) {
            playerState.playerAngle = armsWallJumpAngle;
        }
        // walked off an edge and landed: still reset the double jump
        else if (playerState.isGrounded && armsHasDoubleJumped) {
            armsHasDoubleJumped = false;
            armsIsGliding = false;
            playerState.isGliding = false;
        }

        if (skeleton_is_valid(&torsoSkel)) {
            t3d_skeleton_update(&torsoSkel);
        }
    }
    // Fullbody (legs)
    else if (currentPart == PART_LEGS && fbHasAnims) {
        joypad_buttons_t pressed = get_game_buttons_pressed();
        joypad_buttons_t held = get_game_buttons_held();

        const float LONG_JUMP_SPEED = 8.0f;      // Forward speed during long jump
        const float LONG_JUMP_HEIGHT = 9.0f;    // Vertical velocity for long jump

        // hover = A while crouched and standing still (propeller jump)
        const float HOVER_WINDUP_TIME = 0.3f;           // Wind-up delay before launch
        const float HOVER_ASCENT_DURATION = 1.0f;       // Duration of ascent phase (seconds)
        const float HOVER_PROPULSION = 7.0f;            // Constant upward propulsion during ascent
        const float HOVER_HORIZONTAL_FACTOR = 1.0f;     // tilt -> horizontal speed (doubled)
        const float HOVER_FALL_SPEED = -2.5f;           // Slow spin descent speed
        const float HOVER_AIR_CONTROL = 0.5f;           // Horizontal control during descent
        const float HOVER_MAX_HORIZONTAL_SPEED = 6.0f;  // Max horizontal speed during descent
        const float HOVER_TILT_ANGLE_MAX = 45.0f;       // max tilt in degrees (was 35)
        const float HOVER_TILT_LERP_SPEED = 8.0f;       // How fast tilt responds to stick
        const float HOVER_TILT_DECAY = 120.0f;          // Tilt decay rate when stick neutral (deg/s)
        const float HOVER_FACING_LERP_SPEED = 10.0f;    // How fast facing rotates toward tilt direction

        // jump buffer, not during long jump / hover since those already used the jump
        if (pressed.a && !playerState.isGrounded && !isJumping && !fbIsLongJumping && !fbIsBackflipping && !fbIsCrouching && !fbIsHovering) {
            jumpBufferTimer = JUMP_BUFFER_TIME;
            debugf("DEBUG: JUMP BUFFER triggered (airborne A press)\n");
        }
        if (jumpBufferTimer > 0.0f) {
            jumpBufferTimer -= deltaTime;
        }

        // wall jump grace frames
        #define FB_WALL_JUMP_GRACE_FRAMES 5
        static int fbFramesSinceGrounded = 0;
        if (playerState.isGrounded) {
            fbFramesSinceGrounded = 0;
        } else if (fbFramesSinceGrounded < 100) {
            fbFramesSinceGrounded++;
        }

        bool wantsCrouch = held.z;
        float currentSpeed = sqrtf(playerState.velX * playerState.velX + playerState.velZ * playerState.velZ);

        if (pressed.a) {
            debugf("DEBUG: A pressed - grounded=%d crouch=%d wantsCrouch=%d windUp=%d hover=%d speed=%.2f\n",
                   playerState.isGrounded, fbIsCrouching, wantsCrouch, fbCrouchJumpWindup, fbIsHovering, currentSpeed);
        }

        static bool fbWasCrouchingPrev = false;
        static bool fbWasSlidingPrev = false;

        if (playerIsDead) {
            fbIsCrouching = false;
            fbIsLongJumping = false;
            fbIsBackflipping = false;
            fbIsHovering = false;
            fbHoverTime = 0.0f;
            fbHoverTiltX = 0.0f;
            fbHoverTiltZ = 0.0f;
            fbHoverTiltVelX = 0.0f;
            fbHoverTiltVelZ = 0.0f;
            fbIsSpinning = false;
            fbIsSpinningAir = false;
            fbSpinTime = 0.0f;
            fbIsCharging = false;
            fbChargeTime = 0.0f;
            fbIsCrouchAttacking = false;
            fbCrouchAttackTime = 0.0f;
            fbIsWallJumping = false;
            fbCrouchJumpWindup = false;
            fbCrouchJumpWindupTime = 0.0f;
            disableNormalJump = (currentPart == PART_TORSO || currentPart == PART_ARMS);
            if (fbAnimDeath.animRef != NULL) {
                attach_anim_if_different(&fbAnimDeath, &torsoSkel);
                t3d_anim_update(&fbAnimDeath, deltaTime);
            }
        }
        else if (playerIsHurt) {
            fbIsCrouching = false;
            playerHurtAnimTime += deltaTime;

            if (playerCurrentPainAnim != NULL && playerCurrentPainAnim->animRef != NULL) {
                if (!playerCurrentPainAnim->isPlaying || playerHurtAnimTime > playerCurrentPainAnim->animRef->duration) {
                    playerIsHurt = false;
                    playerHurtAnimTime = 0.0f;
                    playerCurrentPainAnim = NULL;
                } else {
                    attach_anim_if_different(playerCurrentPainAnim, &torsoSkel);
                    t3d_anim_update(playerCurrentPainAnim, deltaTime);
                }
            } else {
                playerIsHurt = false;
                playerHurtAnimTime = 0.0f;
                playerCurrentPainAnim = NULL;
            }
        }
        // ground spin (B, not crouched)
        else if (fbIsSpinning && playerState.isGrounded) {
            fbSpinTime += deltaTime;
            // 0.5s if there's no anim
            float spinDuration = fbAnimSpinAtk.animRef ? fbAnimSpinAtk.animRef->duration : 0.5f;

            if (fbAnimSpinAtk.animRef != NULL) {
                attach_anim_if_different(&fbAnimSpinAtk, &torsoSkel);
                t3d_anim_update(&fbAnimSpinAtk, deltaTime);
            }

            // can move for the first 55%, like arms
            float spinProgress = fbSpinTime / spinDuration;
            if (spinProgress < 0.55f) {
                playerState.canMove = true;
                playerState.canRotate = true;
            } else {
                playerState.canMove = false;
                playerState.canRotate = false;
                playerState.velX *= 0.8f;
                playerState.velZ *= 0.8f;
            }

            if (fbSpinTime >= spinDuration) {
                fbIsSpinning = false;
                fbSpinTime = 0.0f;
                playerState.canMove = true;
                playerState.canRotate = true;
                playerState.velX = 0.0f;
                playerState.velZ = 0.0f;
            }

            static int fbSpinElectricFrame = 0;
            fbSpinElectricFrame++;
            if (fbSpinElectricFrame >= 3) {
                spawn_electric_particles(cubeX, cubeY + 10.0f, cubeZ, 2);
                fbSpinElectricFrame = 0;
            }
        }
        // air spin (B)
        else if (fbIsSpinningAir && !playerState.isGrounded) {
            fbSpinTime += deltaTime;
            // 0.6s if there's no anim
            float airSpinDuration = fbAnimSpinAir.animRef ? fbAnimSpinAir.animRef->duration : 0.6f;

            // caps fall speed instead of touching gravity
            const float FB_AIR_SPIN_MAX_FALL = -3.0f;
            if (playerState.velY < FB_AIR_SPIN_MAX_FALL) {
                playerState.velY = FB_AIR_SPIN_MAX_FALL;
            }

            if (fbAnimSpinAir.animRef != NULL) {
                attach_anim_if_different(&fbAnimSpinAir, &torsoSkel);
                t3d_anim_update(&fbAnimSpinAir, deltaTime);
            }
            static int fbAirSpinElectricFrame = 0;
            fbAirSpinElectricFrame++;
            if (fbAirSpinElectricFrame >= 3) {
                spawn_electric_particles(cubeX, cubeY + 10.0f, cubeZ, 2);
                fbAirSpinElectricFrame = 0;
            }
            if (playerState.isGrounded) {
                fbIsSpinningAir = false;
                fbSpinTime = 0.0f;
            } else if (fbSpinTime >= airSpinDuration) {
                fbIsSpinningAir = false;
                fbSpinTime = 0.0f;
            }
        }
        // spin charge (Z + hold B), ground only
        else if (fbIsCharging && !playerState.isGrounded) {
            fbIsCharging = false;
            fbChargeTime = 0.0f;
            playerState.canMove = true;
            playerState.canRotate = true;
            debugf("FB: Spin charge canceled (left ground)\n");
        }
        else if (fbIsCharging && playerState.isGrounded) {
            fbChargeTime += deltaTime;
            if (fbAnimSpinCharge.animRef != NULL) {
                attach_anim_if_different(&fbAnimSpinCharge, &torsoSkel);
                // hold last frame once finished
                float animTime = t3d_anim_get_time(&fbAnimSpinCharge);
                if (animTime < fbAnimSpinCharge.animRef->duration) {
                    t3d_anim_update(&fbAnimSpinCharge, deltaTime);
                }
            }
            // more sparks the longer you charge
            static int fbChargeElectricFrame = 0;
            fbChargeElectricFrame++;
            int particleCount = 3 + (int)(fbChargeTime * 2.0f);  // More particles over time
            if (particleCount > 8) particleCount = 8;
            if (fbChargeElectricFrame >= 2) {
                spawn_electric_particles(cubeX, cubeY + 10.0f, cubeZ, particleCount);
                fbChargeElectricFrame = 0;
            }
            playerState.velX = 0.0f;
            playerState.velZ = 0.0f;
            // release B -> charged spin
            if (!held.b) {
                fbIsCharging = false;
                float chargedTime = fbChargeTime;
                fbChargeTime = 0.0f;
                fbIsSpinning = true;
                fbSpinTime = 0.0f;
                fbIsCrouching = false;
                playerState.canMove = true;
                playerState.canRotate = true;
                if (fbAnimSpinAtk.animRef != NULL) {
                    attach_anim_if_different(&fbAnimSpinAtk, &torsoSkel);
                    t3d_anim_set_time(&fbAnimSpinAtk, 0.0f);
                    t3d_anim_set_playing(&fbAnimSpinAtk, true);
                }
                spawn_electric_particles(cubeX, cubeY + 10.0f, cubeZ, 10 + (int)(chargedTime * 5.0f));
                debugf("FB: Spin charge released! (charged %.2fs)\n", chargedTime);
            }
        }
        // crouch attack (crouch + C-down)
        else if (fbIsCrouchAttacking) {
            fbCrouchAttackTime += deltaTime;
            if (fbAnimCrouchAttack.animRef != NULL) {
                attach_anim_if_different(&fbAnimCrouchAttack, &torsoSkel);
                t3d_anim_update(&fbAnimCrouchAttack, deltaTime);
                if (fbCrouchAttackTime >= fbAnimCrouchAttack.animRef->duration) {
                    fbIsCrouchAttacking = false;
                    fbCrouchAttackTime = 0.0f;
                    fbIsCrouching = false;
                    playerState.canMove = true;
                    playerState.canRotate = true;
                }
            } else {
                fbIsCrouchAttacking = false;
                fbCrouchAttackTime = 0.0f;
                fbIsCrouching = false;
                playerState.canMove = true;
                playerState.canRotate = true;
            }
            playerState.velX *= 0.5f;
            playerState.velZ *= 0.5f;
        }
        // sliding
        else if (playerState.isSliding && playerState.isGrounded) {
            idleFrames = 0;
            playingFidget = false;
            fbIsCrouching = false;
            playerState.canRotate = false;  // We handle rotation manually

            // face downhill, same as torso
            float slopeDirX = playerState.slopeNormalX;
            float slopeDirZ = playerState.slopeNormalZ;

            float targetAngle = atan2f(-slopeDirX, slopeDirZ);

            float angleDiff = targetAngle - playerState.playerAngle;
            while (angleDiff > 3.14159265f) angleDiff -= 6.28318530f;
            while (angleDiff < -3.14159265f) angleDiff += 6.28318530f;

            // rad/s
            const float SLIDE_TURN_SPEED = 8.0f;
            float maxTurn = SLIDE_TURN_SPEED * deltaTime;
            if (angleDiff > maxTurn) angleDiff = maxTurn;
            else if (angleDiff < -maxTurn) angleDiff = -maxTurn;

            playerState.playerAngle += angleDiff;
            while (playerState.playerAngle > 3.14159265f) playerState.playerAngle -= 6.28318530f;
            while (playerState.playerAngle < -3.14159265f) playerState.playerAngle += 6.28318530f;

            if (fbAnimSlide.animRef != NULL) {
                attach_anim_if_different(&fbAnimSlide, &torsoSkel);
                t3d_anim_update(&fbAnimSlide, deltaTime);
            } else if (fbAnimCrouch.animRef != NULL) {
                // no slide anim, use crouch
                attach_anim_if_different(&fbAnimCrouch, &torsoSkel);
                t3d_anim_update(&fbAnimCrouch, deltaTime);
            }
        }
        // long jump / backflip
        else if ((fbIsLongJumping || fbIsBackflipping) && !playerState.isGrounded) {
            // B cancels a long jump into a spin
            if (pressed.b && fbIsLongJumping && !fbIsSpinningAir) {
                fbIsLongJumping = false;
                fbLongJumpSpeed = 0.0f;
                fbIsSpinningAir = true;
                fbSpinTime = 0.0f;
                playerState.canMove = true;
                playerState.canRotate = true;
                if (fbAnimSpinAir.animRef != NULL) {
                    attach_anim_if_different(&fbAnimSpinAir, &torsoSkel);
                    t3d_anim_set_time(&fbAnimSpinAir, 0.0f);
                    t3d_anim_set_playing(&fbAnimSpinAir, true);
                }
                debugf("FB: Long jump canceled into air spin!\n");
            }
            else if (fbIsLongJumping && fbAnimLongJump.animRef != NULL) {
                attach_anim_if_different(&fbAnimLongJump, &torsoSkel);
                t3d_anim_update(&fbAnimLongJump, deltaTime);
            }
            // backflip uses the hover anim
            else if (fbAnimCrouchJumpHover.animRef != NULL) {
                attach_anim_if_different(&fbAnimCrouchJumpHover, &torsoSkel);
                t3d_anim_update(&fbAnimCrouchJumpHover, deltaTime);
            } else if (fbAnimJump.animRef != NULL) {
                attach_anim_if_different(&fbAnimJump, &torsoSkel);
                t3d_anim_update(&fbAnimJump, deltaTime);
            }

            // long jump keeps momentum with air friction. no wall jumps, you're committed
            // unless you cancel with B
            if (fbIsLongJumping) {
                const float LONG_JUMP_AIR_FRICTION = 0.97f;  // Per-frame decay (0.97 = ~3% per frame)
                fbLongJumpSpeed *= LONG_JUMP_AIR_FRICTION;

                // slow enough: hand back to normal air control
                if (fbLongJumpSpeed < 1.0f) {
                    fbIsLongJumping = false;
                    fbLongJumpSpeed = 0.0f;
                    playerState.canMove = true;
                    playerState.canRotate = true;
                } else {
                    float angle = playerState.playerAngle;
                    playerState.velX = -sinf(angle) * fbLongJumpSpeed;
                    playerState.velZ = cosf(angle) * fbLongJumpSpeed;
                }
            }
        }
        // crouch jump wind-up
        else if (fbCrouchJumpWindup) {
            fbCrouchJumpWindupTime += deltaTime;

            // pin to the ground during wind-up
            playerState.velY = 0.0f;
            playerState.isGrounded = true;
            playerState.canMove = false;
            playerState.canRotate = false;

            // Z cancels
            if (pressed.z) {
                fbCrouchJumpWindup = false;
                fbCrouchJumpWindupTime = 0.0f;
                playerState.canMove = true;
                playerState.canRotate = true;
                disableNormalJump = (currentPart == PART_TORSO || currentPart == PART_ARMS);
                debugf("FB: Crouch jump wind-up CANCELED!\n");
            }
            else if (fbAnimCrouchJump.animRef != NULL) {
                attach_anim_if_different(&fbAnimCrouchJump, &torsoSkel);
                t3d_anim_update(&fbAnimCrouchJump, deltaTime);
            }

            if (fbCrouchJumpWindupTime >= HOVER_WINDUP_TIME) {
                fbCrouchJumpWindup = false;
                fbCrouchJumpWindupTime = 0.0f;
                fbCrouchJumpRising = true;
                fbIsHovering = true;
                fbHoverTime = 0.0f;
                fbIsCrouching = false;
                isJumping = true;
                playerState.canMove = false;   // Control is via tilt, not normal movement
                playerState.canRotate = false;
                playerState.velX = 0.0f;
                playerState.velZ = 0.0f;
                playerState.velY = HOVER_PROPULSION;
                playerState.isGrounded = false;
                playerState.isGliding = true;  // tells controls_update to skip gravity
                fbHoverTiltX = 0.0f;
                fbHoverTiltZ = 0.0f;
                fbHoverTiltVelX = 0.0f;
                fbHoverTiltVelZ = 0.0f;
                debugf("FB: Hover ascent started!\n");
            }
        }
        // Hover (propeller jump). Steering matches normal movement:
        //   stick up -> +Z, down -> -Z, right -> -X, left -> +X
        // the model faces, tilts and moves in the stick direction.
        else if (fbIsHovering) {
            // landing during descent ends the hover
            bool hoverEnded = false;
            if (!fbCrouchJumpRising && playerState.isGrounded) {
                fbIsHovering = false;
                fbHoverTime = 0.0f;
                fbHoverTiltX = 0.0f;
                fbHoverTiltZ = 0.0f;
                playerState.canMove = true;
                playerState.canRotate = true;
                playerState.isGliding = false;
                disableNormalJump = (currentPart == PART_TORSO || currentPart == PART_ARMS);
                debugf("FB: Hover ended - landed\n");
                hoverEnded = true;
            }

            if (!hoverEnded) {
            fbHoverTime += deltaTime;

            // don't snap to ground while rising
            if (fbCrouchJumpRising) {
                playerState.isGrounded = false;  // Force airborne during ascent
            }

            joypad_inputs_t inputs = joypad_get_inputs(JOYPAD_PORT_1);
            float stickX = inputs.stick_x / 128.0f;
            float stickY = inputs.stick_y / 128.0f;

            if (fabsf(stickX) < 0.15f) stickX = 0.0f;
            if (fabsf(stickY) < 0.15f) stickY = 0.0f;

            // stick -> world dir, -stickX for X like normal movement
            float targetWorldX = -stickX;  // Right on stick = -X in world (matches normal movement)
            float targetWorldZ = stickY;   // Up on stick = +Z in world

            float stickMag = sqrtf(targetWorldX * targetWorldX + targetWorldZ * targetWorldZ);
            if (stickMag > 1.0f) {
                targetWorldX /= stickMag;
                targetWorldZ /= stickMag;
                stickMag = 1.0f;
            }

            // ascent
            if (fbCrouchJumpRising) {
                if (fbHoverTime >= HOVER_ASCENT_DURATION) {
                    fbCrouchJumpRising = false;  // Transition to descent
                    playerState.isGliding = false;
                    debugf("FB: Hover ascent ended, entering descent\n");
                } else {
                    // gravity off while rising
                    playerState.isGliding = true;

                    // fixed propulsion, split between up and sideways by tilt
                    float tiltMag = sqrtf(fbHoverTiltX * fbHoverTiltX + fbHoverTiltZ * fbHoverTiltZ);
                    float tiltRatio = tiltMag / HOVER_TILT_ANGLE_MAX;  // 0 to 1
                    if (tiltRatio > 1.0f) tiltRatio = 1.0f;

                    // more tilt = more sideways, but at max tilt it's still 60% up
                    float horizontalFactor = tiltRatio * HOVER_HORIZONTAL_FACTOR;
                    float verticalFactor = 1.0f - (horizontalFactor * 0.6f);  // At max tilt: 0.76 vertical

                    playerState.velY = HOVER_PROPULSION * verticalFactor;

                    if (tiltMag > 0.5f) {
                        float tiltDirX = fbHoverTiltX / tiltMag;
                        float tiltDirZ = fbHoverTiltZ / tiltMag;
                        float horizSpeed = HOVER_PROPULSION * horizontalFactor;
                        playerState.velX = tiltDirX * horizSpeed;
                        playerState.velZ = tiltDirZ * horizSpeed;
                    } else {
                        // barely tilted: mostly straight up
                        playerState.velX *= 0.9f;  // Dampen any existing horizontal
                        playerState.velZ *= 0.9f;
                    }

                    if (stickMag > 0.01f) {
                        float targetTiltX = targetWorldX * HOVER_TILT_ANGLE_MAX * stickMag;
                        float targetTiltZ = targetWorldZ * HOVER_TILT_ANGLE_MAX * stickMag;

                        float tiltLerpSpeed = HOVER_TILT_LERP_SPEED * deltaTime;
                        fbHoverTiltX += (targetTiltX - fbHoverTiltX) * tiltLerpSpeed;
                        fbHoverTiltZ += (targetTiltZ - fbHoverTiltZ) * tiltLerpSpeed;

                        // targetWorldX is already -stickX, no extra negation
                        float targetAngle = atan2f(targetWorldX, targetWorldZ);
                        float angleDiff = targetAngle - playerState.playerAngle;
                        while (angleDiff > M_PI) angleDiff -= 2.0f * M_PI;
                        while (angleDiff < -M_PI) angleDiff += 2.0f * M_PI;

                        float rotSpeed = HOVER_FACING_LERP_SPEED * deltaTime;
                        if (fabsf(angleDiff) < rotSpeed) {
                            playerState.playerAngle = targetAngle;
                        } else {
                            playerState.playerAngle += (angleDiff > 0 ? rotSpeed : -rotSpeed);
                        }
                    } else {
                        // no input: tilt decays back to neutral
                        float decayRate = HOVER_TILT_DECAY * deltaTime;
                        if (fabsf(fbHoverTiltX) < decayRate) fbHoverTiltX = 0.0f;
                        else fbHoverTiltX -= (fbHoverTiltX > 0 ? decayRate : -decayRate);
                        if (fabsf(fbHoverTiltZ) < decayRate) fbHoverTiltZ = 0.0f;
                        else fbHoverTiltZ -= (fbHoverTiltZ > 0 ? decayRate : -decayRate);
                    }

                    if (fbAnimCrouchJumpHover.animRef != NULL) {
                        attach_anim_if_different(&fbAnimCrouchJumpHover, &torsoSkel);
                        t3d_anim_update(&fbAnimCrouchJumpHover, deltaTime);
                    } else if (fbAnimJump.animRef != NULL) {
                        attach_anim_if_different(&fbAnimJump, &torsoSkel);
                        t3d_anim_update(&fbAnimJump, deltaTime);
                    }
                }
            }

            // descent
            if (!fbCrouchJumpRising) {
                // gravity back on
                playerState.isGliding = false;

                // Z cancels the hover, fall normally
                if (pressed.z) {
                    fbIsHovering = false;
                    fbHoverTime = 0.0f;
                    fbHoverTiltX = 0.0f;
                    fbHoverTiltZ = 0.0f;
                    playerState.canMove = true;
                    playerState.canRotate = true;
                    disableNormalJump = (currentPart == PART_TORSO || currentPart == PART_ARMS);
                    debugf("FB: Hover canceled with Z!\n");
                }
                // no wall jumps while hovering
                {
                    playerState.velX += targetWorldX * HOVER_AIR_CONTROL * stickMag;
                    playerState.velZ += targetWorldZ * HOVER_AIR_CONTROL * stickMag;

                    float hSpeed = sqrtf(playerState.velX * playerState.velX + playerState.velZ * playerState.velZ);
                    if (hSpeed > HOVER_MAX_HORIZONTAL_SPEED) {
                        float scale = HOVER_MAX_HORIZONTAL_SPEED / hSpeed;
                        playerState.velX *= scale;
                        playerState.velZ *= scale;
                    }

                    // slow spinning fall
                    if (playerState.velY < HOVER_FALL_SPEED) {
                        playerState.velY = HOVER_FALL_SPEED;
                    }

                    if (stickMag > 0.3f) {
                        // descent needs the opposite sign here, not sure why
                        float targetAngle = atan2f(-targetWorldX, targetWorldZ);
                        float angleDiff = targetAngle - playerState.playerAngle;
                        while (angleDiff > M_PI) angleDiff -= 2.0f * M_PI;
                        while (angleDiff < -M_PI) angleDiff += 2.0f * M_PI;
                        float rotSpeed = HOVER_FACING_LERP_SPEED * 0.5f * deltaTime;
                        if (fabsf(angleDiff) < rotSpeed) {
                            playerState.playerAngle = targetAngle;
                        } else {
                            playerState.playerAngle += (angleDiff > 0 ? rotSpeed : -rotSpeed);
                        }
                    }

                    float decayRate = HOVER_TILT_DECAY * deltaTime;
                    if (fabsf(fbHoverTiltX) < decayRate) fbHoverTiltX = 0.0f;
                    else fbHoverTiltX -= (fbHoverTiltX > 0 ? decayRate : -decayRate);
                    if (fabsf(fbHoverTiltZ) < decayRate) fbHoverTiltZ = 0.0f;
                    else fbHoverTiltZ -= (fbHoverTiltZ > 0 ? decayRate : -decayRate);

                    if (fbAnimCrouchJumpHover.animRef != NULL) {
                        attach_anim_if_different(&fbAnimCrouchJumpHover, &torsoSkel);
                        t3d_anim_update(&fbAnimCrouchJumpHover, deltaTime);
                    } else if (fbAnimJump.animRef != NULL) {
                        attach_anim_if_different(&fbAnimJump, &torsoSkel);
                        t3d_anim_update(&fbAnimJump, deltaTime);
                    }
                }
            }
            }  // end if (!hoverEnded)
        }
        // normal jump. only when actually airborne and not crouching
        else if (!playerState.isGrounded && !wantsCrouch) {
            if (!fbIsLongJumping && !fbIsBackflipping) {
                fbIsCrouching = false;
            }

            // wall kick, same grace rule as the other modes
            bool fbPastGracePeriod = fbFramesSinceGrounded >= FB_WALL_JUMP_GRACE_FRAMES;
            if (playerState.wallHitTimer > 0 && pressed.a && !playerState.isGrounded && fbPastGracePeriod) {
                debugf("DEBUG: WALL KICK triggered (airborne)\n");
                #define FB_WALL_KICK_VEL_Y 8.0f
                #define FB_WALL_KICK_VEL_XZ 4.0f

                float awayX = playerState.wallNormalX;
                float awayZ = playerState.wallNormalZ;

                // reflect facing off the wall, same as arms
                float facingX = -sinf(playerState.playerAngle);
                float facingZ = cosf(playerState.playerAngle);
                float dot = facingX * awayX + facingZ * awayZ;
                float reflectedX = facingX - 2.0f * dot * awayX;
                float reflectedZ = facingZ - 2.0f * dot * awayZ;

                // blend 50/50 with the straight away direction so bounces are more consistent
                float len = sqrtf(reflectedX * reflectedX + reflectedZ * reflectedZ);
                if (len > 0.01f) {
                    reflectedX /= len;
                    reflectedZ /= len;
                    reflectedX = reflectedX * 0.5f + awayX * 0.5f;
                    reflectedZ = reflectedZ * 0.5f + awayZ * 0.5f;
                    len = sqrtf(reflectedX * reflectedX + reflectedZ * reflectedZ);
                    if (len > 0.01f) {
                        reflectedX /= len;
                        reflectedZ /= len;
                    }
                    fbWallJumpAngle = atan2f(-reflectedX, reflectedZ);
                } else {
                    fbWallJumpAngle = atan2f(-awayX, awayZ);
                }

                playerState.velY = FB_WALL_KICK_VEL_Y;
                playerState.velX = reflectedX * FB_WALL_KICK_VEL_XZ;
                playerState.velZ = reflectedZ * FB_WALL_KICK_VEL_XZ;
                playerState.playerAngle = fbWallJumpAngle;
                fbIsWallJumping = true;

                playerState.canMove = false;
                playerState.canRotate = false;

                playerState.wallHitTimer = 0;

                debugf("FB: Wall kick! angle=%.2f\n", fbWallJumpAngle);
            }

            // B in the air = air spin
            if (pressed.b && !fbIsSpinningAir && !fbIsHovering) {
                fbIsSpinningAir = true;
                fbSpinTime = 0.0f;
                if (fbAnimSpinAir.animRef != NULL) {
                    attach_anim_if_different(&fbAnimSpinAir, &torsoSkel);
                    t3d_anim_set_time(&fbAnimSpinAir, 0.0f);
                    t3d_anim_set_playing(&fbAnimSpinAir, true);
                }
                debugf("FB: Air spin attack!\n");
            }
            else if (!fbIsSpinningAir && fbAnimJump.animRef != NULL) {
                attach_anim_if_different(&fbAnimJump, &torsoSkel);
                if (!fbAnimJump.isPlaying) {
                    t3d_anim_set_time(&fbAnimJump, 0.0f);
                    t3d_anim_set_playing(&fbAnimJump, true);
                }
                float animTime = fbAnimJump.animRef ? t3d_anim_get_time(&fbAnimJump) : 0.0f;
                float animDuration = fbAnimJump.animRef ? fbAnimJump.animRef->duration : 1.0f;
                if (animTime < animDuration) {
                    t3d_anim_update(&fbAnimJump, deltaTime);
                }
            }
        }
        // crouching (Z). stays crouched if already crouching, grounded flickers
        else if (wantsCrouch && (playerState.isGrounded || fbIsCrouching)) {
            if (!fbWasCrouchingPrev && fbAnimCrouch.animRef != NULL) {
                t3d_anim_set_time(&fbAnimCrouch, 0.0f);
                t3d_anim_set_playing(&fbAnimCrouch, true);
            }
            fbIsCrouching = true;
            idleFrames = 0;
            playingFidget = false;

            // crouch + A: long jump if moving, hover if still
            if (pressed.a && !fbCrouchJumpWindup && !fbIsLongJumping) {
                debugf("DEBUG: CROUCH BLOCK A - speed=%.2f\n", currentSpeed);
                if (currentSpeed > 0.1f) {
                    // long jump
                    fbIsLongJumping = true;
                    fbIsCrouching = false;
                    isJumping = true;
                    playerState.isGrounded = false;
                    playerState.velY = LONG_JUMP_HEIGHT;

                    if (fbAnimLongJump.animRef != NULL) {
                        t3d_anim_set_time(&fbAnimLongJump, 0.0f);
                        t3d_anim_set_playing(&fbAnimLongJump, true);
                    }

                    // facing: -sinf for X, +cosf for Z
                    const float LONG_JUMP_LAUNCH_SPEED = 6.0f;
                    fbLongJumpSpeed = LONG_JUMP_LAUNCH_SPEED;
                    float angle = playerState.playerAngle;
                    playerState.velX = -sinf(angle) * LONG_JUMP_LAUNCH_SPEED;
                    playerState.velZ = cosf(angle) * LONG_JUMP_LAUNCH_SPEED;

                    spawn_dust_particles(cubeX, cubeY, cubeZ, 4);

                    if (fbAnimCrouchJump.animRef != NULL) {
                        attach_anim_if_different(&fbAnimCrouchJump, &torsoSkel);
                        t3d_anim_set_time(&fbAnimCrouchJump, 0.0f);
                        t3d_anim_set_playing(&fbAnimCrouchJump, true);
                    }
                    debugf("FB: LONG JUMP from crouch! speed=%.2f\n", currentSpeed);
                } else {
                    // hover: start the wind-up
                    fbCrouchJumpWindup = true;
                    fbCrouchJumpWindupTime = 0.0f;
                    playerState.canMove = false;
                    playerState.canRotate = false;
                    // pin to the ground now, don't wait for the wind-up handler next frame
                    playerState.velY = 0.0f;
                    playerState.isGrounded = true;
                    disableNormalJump = true;
                    if (fbAnimCrouchJump.animRef != NULL) {
                        attach_anim_if_different(&fbAnimCrouchJump, &torsoSkel);
                        t3d_anim_set_time(&fbAnimCrouchJump, 0.0f);
                        t3d_anim_set_playing(&fbAnimCrouchJump, true);
                    }
                    debugf("FB: Crouch jump wind-up started!\n");
                }
            }
            // Z + C-left = crouch attack
            else if (held.z && pressed.c_left && !fbIsCrouchAttacking) {
                fbIsCrouchAttacking = true;
                fbCrouchAttackTime = 0.0f;
                playerState.canMove = false;
                playerState.canRotate = false;
                if (fbAnimCrouchAttack.animRef != NULL) {
                    attach_anim_if_different(&fbAnimCrouchAttack, &torsoSkel);
                    t3d_anim_set_time(&fbAnimCrouchAttack, 0.0f);
                    t3d_anim_set_playing(&fbAnimCrouchAttack, true);
                }
                debugf("FB: Crouch attack!\n");
            }
            // Z + hold B = spin charge
            else if (held.b && !fbIsCharging && !fbIsCrouchAttacking) {
                fbIsCharging = true;
                fbChargeTime = 0.0f;
                playerState.canMove = false;
                playerState.canRotate = false;
                if (fbAnimSpinCharge.animRef != NULL) {
                    attach_anim_if_different(&fbAnimSpinCharge, &torsoSkel);
                    t3d_anim_set_time(&fbAnimSpinCharge, 0.0f);
                    t3d_anim_set_playing(&fbAnimSpinCharge, true);
                }
                debugf("FB: Spin charge started!\n");
            }
            else {
                // no movement input while crouched, but let velocity settle (long jump needs it)
                playerState.canMove = false;
                playerState.velX *= 0.95f;
                playerState.velZ *= 0.95f;

                // play once, hold last frame
                if (fbAnimCrouch.animRef != NULL) {
                    attach_anim_if_different(&fbAnimCrouch, &torsoSkel);
                    float animTime = t3d_anim_get_time(&fbAnimCrouch);
                    float animDuration = fbAnimCrouch.animRef->duration;
                    if (animTime < animDuration) {
                        t3d_anim_update(&fbAnimCrouch, deltaTime);
                    }
                }
            }
        }
        // walk / run
        else if (isMoving) {
            fbIsCrouching = false;
            idleFrames = 0;
            playingFidget = false;

            // B while running = ground spin
            if (pressed.b && !fbIsSpinning) {
                fbIsSpinning = true;
                fbSpinTime = 0.0f;
                if (fbAnimSpinAtk.animRef != NULL) {
                    attach_anim_if_different(&fbAnimSpinAtk, &torsoSkel);
                    t3d_anim_set_time(&fbAnimSpinAtk, 0.0f);
                    t3d_anim_set_playing(&fbAnimSpinAtk, true);
                }
                debugf("FB: Ground spin attack!\n");
            }
            // speed buff -> ninja run
            else if (buffSpeedTimer > 0.0f && currentSpeed > 3.0f && fbAnimRunNinja.animRef != NULL) {
                attach_anim_if_different(&fbAnimRunNinja, &torsoSkel);
                t3d_anim_update(&fbAnimRunNinja, deltaTime);
            }
            else if (currentSpeed > 3.0f && fbAnimRun.animRef != NULL) {
                attach_anim_if_different(&fbAnimRun, &torsoSkel);
                t3d_anim_update(&fbAnimRun, deltaTime);
            } else if (fbAnimWalk.animRef != NULL) {
                attach_anim_if_different(&fbAnimWalk, &torsoSkel);
                t3d_anim_update(&fbAnimWalk, deltaTime);
            }
        }
        // idle
        else {
            fbIsCrouching = false;
            if (playingFidget && fbAnimWait.animRef != NULL) {
                fidgetPlayTime += deltaTime;
                float fidgetDuration = fbAnimWait.animRef->duration;
                if (fidgetPlayTime < fidgetDuration) {
                    t3d_anim_update(&fbAnimWait, deltaTime);
                } else {
                    playingFidget = false;
                    fidgetPlayTime = 0.0f;
                    idleFrames = 0;
                }
            }
            else if (idleFrames >= IDLE_WAIT_FRAMES && fbAnimWait.animRef != NULL) {
                playingFidget = true;
                fidgetPlayTime = 0.0f;
                idleFrames = 0;
                attach_anim_if_different(&fbAnimWait, &torsoSkel);
                t3d_anim_set_time(&fbAnimWait, 0.0f);
                t3d_anim_set_playing(&fbAnimWait, true);
            }
            else if (fbAnimIdle.animRef != NULL) {
                idleFrames++;
                attach_anim_if_different(&fbAnimIdle, &torsoSkel);
                t3d_anim_update(&fbAnimIdle, deltaTime);
            }
        }

        if (!playerState.isGrounded && playerState.velY > 0) {
            if (cubeY > jumpPeakY) jumpPeakY = cubeY;
        }

        static bool fbWasAirborne = false;
        static bool fbJustLandedFromSpecial = false;  // Prevents immediate jump after landing from special jumps
        if (!playerState.isGrounded) {
            fbWasAirborne = true;
            fbJustLandedFromSpecial = false;
        } else if (fbWasAirborne) {
            fbWasAirborne = false;
            isJumping = false;
            // remember this before the flags get cleared
            fbJustLandedFromSpecial = fbIsLongJumping || fbIsBackflipping || fbIsHovering || fbIsSpinningAir;
            if (fbJustLandedFromSpecial) {
                jumpBufferTimer = 0.0f;
            }
            fbIsLongJumping = false;
            fbIsBackflipping = false;
            fbLongJumpSpeed = 0.0f;
            fbIsHovering = false;
            fbHoverTime = 0.0f;
            fbHoverTiltX = 0.0f;
            fbHoverTiltZ = 0.0f;
            fbHoverTiltVelX = 0.0f;
            fbHoverTiltVelZ = 0.0f;
            fbCrouchJumpWindup = false;
            fbCrouchJumpWindupTime = 0.0f;
            fbCrouchJumpRising = false;
            fbIsSpinningAir = false;
            fbSpinTime = 0.0f;
            fbIsWallJumping = false;
            playerState.canMove = true;
            playerState.canRotate = true;
            playerState.isGliding = false;
            disableNormalJump = (currentPart == PART_TORSO || currentPart == PART_ARMS);

            float fallDistance = jumpPeakY - cubeY;
            if (fallDistance < 0) fallDistance = 0;
            float squashAmount = fallDistance / 300.0f;
            if (squashAmount > 1.0f) squashAmount = 1.0f;
            landingSquash = squashAmount * 0.75f;
            chargeSquash = 0.0f;
            squashScale = 1.0f - landingSquash;
            squashVelocity = 0.0f;

            if (fallDistance > 200.0f) {
                float shakeStrength = 6.0f + (fallDistance - 200.0f) / 50.0f;
                if (shakeStrength > 15.0f) shakeStrength = 15.0f;
                trigger_screen_shake(shakeStrength);
                spawn_impact_stars();
            }
            spawn_dust_particles(cubeX, cubeY, cubeZ, 2 + (int)(squashAmount * 2));
            jumpPeakY = cubeY;
        }

        // Jump input. Crouch jumps are handled above, and the landing frame of a special
        // jump is skipped so a held A doesn't double jump.
        bool wantsJump = pressed.a || jumpBufferTimer > 0.0f;
        if (wantsJump && playerState.isGrounded && !isJumping && !fbIsLongJumping && !fbIsBackflipping && !fbCrouchJumpWindup && !fbIsHovering && !fbIsCrouching && !wantsCrouch && !fbJustLandedFromSpecial) {
            debugf("DEBUG: JUMP INPUT BLOCK entered! wantsJump=%d buffer=%.2f\n", wantsJump, jumpBufferTimer);
            jumpBufferTimer = 0.0f;
            jumpPeakY = cubeY;

            // crouch special jumps (not right after a hover launch)
            if (fbIsCrouching && !fbIsHovering) {
                debugf("DEBUG: JUMP INPUT - crouch special jump path\n");
                if (currentSpeed > 0.1f) {
                    // long jump
                    fbIsLongJumping = true;
                    fbIsCrouching = false;
                    isJumping = true;
                    playerState.isGrounded = false;
                    playerState.velY = LONG_JUMP_HEIGHT;

                    if (fbAnimLongJump.animRef != NULL) {
                        t3d_anim_set_time(&fbAnimLongJump, 0.0f);
                        t3d_anim_set_playing(&fbAnimLongJump, true);
                    }

                    // facing: -sinf for X, +cosf for Z
                    fbLongJumpSpeed = LONG_JUMP_SPEED;
                    float angle = playerState.playerAngle;
                    playerState.velX = -sinf(angle) * LONG_JUMP_SPEED;
                    playerState.velZ = cosf(angle) * LONG_JUMP_SPEED;

                    spawn_dust_particles(cubeX, cubeY, cubeZ, 4);

                    if (fbAnimCrouchJump.animRef != NULL) {
                        attach_anim_if_different(&fbAnimCrouchJump, &torsoSkel);
                        t3d_anim_set_time(&fbAnimCrouchJump, 0.0f);
                        t3d_anim_set_playing(&fbAnimCrouchJump, true);
                    }
                    debugf("LONG JUMP! speed=%.2f\n", LONG_JUMP_SPEED);
                } else {
                }
            } else {
                debugf("DEBUG: NORMAL JUMP triggered! velY=%.2f\n", controlConfig.jumpForce);
                isJumping = true;
                playerState.isGrounded = false;
                playerState.velY = controlConfig.jumpForce;
                wav64_play(&sfxJumpSound, 2);
            }
        }

        bool isCurrentlyCrouching = wantsCrouch && playerState.isGrounded;
        if (fbWasCrouchingPrev && !isCurrentlyCrouching) {
            playerState.canMove = true;
        }
        fbWasCrouchingPrev = isCurrentlyCrouching;

        bool isCurrentlySliding = playerState.isSliding && playerState.isGrounded;
        if (fbWasSlidingPrev && !isCurrentlySliding) {
            playerState.canRotate = true;
        }
        fbWasSlidingPrev = isCurrentlySliding;

        // face the wall during a wall jump, same as arms
        if (fbIsWallJumping && !playerState.isGrounded) {
            playerState.playerAngle = fbWallJumpAngle;
        }

        if (skeleton_is_valid(&torsoSkel)) {
            t3d_skeleton_update(&torsoSkel);
        }
    }
    // Head (basic squash only)
    else if (currentPart == PART_HEAD) {
        // uses the torso model with head_ anims
        if (!playerState.isGrounded && playerState.velY > 0) {
            if (cubeY > jumpPeakY) jumpPeakY = cubeY;
        }

        static bool headWasAirborne = false;
        if (!playerState.isGrounded) {
            headWasAirborne = true;
        } else if (headWasAirborne) {
            headWasAirborne = false;
            float fallDistance = jumpPeakY - cubeY;
            if (fallDistance < 0) fallDistance = 0;
            float squashAmount = fallDistance / 300.0f;
            if (squashAmount > 1.0f) squashAmount = 1.0f;
            landingSquash = squashAmount * 0.75f;
            chargeSquash = 0.0f;
            squashScale = 1.0f - landingSquash;
            squashVelocity = 0.0f;

            if (fallDistance > 200.0f) {
                float shakeStrength = 6.0f + (fallDistance - 200.0f) / 50.0f;
                if (shakeStrength > 15.0f) shakeStrength = 15.0f;
                trigger_screen_shake(shakeStrength);
                spawn_impact_stars();
            }
            spawn_dust_particles(cubeX, cubeY, cubeZ, 2 + (int)(squashAmount * 2));
            jumpPeakY = cubeY;
        }

        if (torsoHasAnims && skeleton_is_valid(&torsoSkel)) {
            t3d_skeleton_update(&torsoSkel);
        }
    }
    // legs without anims loaded
    else if (currentPart == PART_LEGS && !fbHasAnims) {
        static bool fbNoAnimDebug = false;
        if (!fbNoAnimDebug) {
            debugf("WARNING: LEGS mode but fbHasAnims=false! Check animation loading.\n");
            fbNoAnimDebug = true;
        }
        if (skeleton_is_valid(&torsoSkel)) {
            t3d_skeleton_update(&torsoSkel);
        }
    }
    // debug: arms mode without anims
    else if (currentPart == PART_ARMS && !armsHasAnims) {
        static bool armsNoAnimDebug = false;
        if (!armsNoAnimDebug) {
            debugf("WARNING: ARMS mode but armsHasAnims=false! Check animation loading.\n");
            armsNoAnimDebug = true;
        }
    }
    uint32_t perfAnimTime = get_ticks() - perfAnimStart;

    // Decos. Skipped during transitions, the deco data may be half torn down.
    uint32_t perfStart = get_ticks();
    HEAP_CHECK("pre_deco_update");
    if (!isTransitioning) {
        map_set_player_pos(&mapRuntime, cubeX, cubeY, cubeZ);
        mapRuntime.playerVelY = playerState.velY;  // For platform detection

        // decos set this back to true if we're on oil
        mapRuntime.playerOnOil = false;

        map_update_decorations(&mapRuntime, deltaTime);
    }
    HEAP_CHECK("post_deco_update");

    // Spin attack hits
    if (spinHitCooldown > 0.0f) {
        spinHitCooldown -= deltaTime;
    }

    // clear the hit mask between spins
    if (!armsIsSpinning && !armsIsGliding && !fbIsSpinning && !fbIsSpinningAir && !fbIsCrouchAttacking) {
        spinHitEnemies = 0;
    }

    bool isSpinAttacking = (armsIsSpinning || armsIsGliding) && currentPart == PART_ARMS;
    isSpinAttacking = isSpinAttacking || ((fbIsSpinning || fbIsSpinningAir || fbIsCrouchAttacking) && currentPart == PART_LEGS);
    if (isSpinAttacking) {
        // horizontal radius, has to be bigger than the slime collision radius (~51)
        float spinRadius = 55.0f;  // Horizontal reach

        for (int i = 0; i < mapRuntime.decoCount && i < MAX_DECORATIONS; i++) {
            DecoInstance* deco = &mapRuntime.decorations[i];
            if (!deco->active) continue;

            // slimes (regular + lava)
            if (deco->type == DECO_SLIME || deco->type == DECO_SLIME_LAVA) {
                // just split from a parent
                if (deco->state.slime.invincibleTimer > 0.0f) continue;
                if (deco->state.slime.isDying) continue;
                // one hit per spin
                if (i < 64 && (spinHitEnemies & (1ULL << i))) continue;

                float dx = deco->posX - cubeX;
                float dz = deco->posZ - cubeZ;

                // slimes are short, center is near the base
                float slimeCenterY = deco->posY + 2.0f * deco->scaleY;
                float playerCenterY = cubeY + 5.0f;  // Player center (arms are short)
                float dy = slimeCenterY - playerCenterY;

                // vertical range scales with slime size
                float distSq = dx * dx + dz * dz;
                float verticalRange = 10.0f + 5.0f * deco->scaleY;  // Flatter hitbox

                if (distSq < spinRadius * spinRadius && dy > -verticalRange && dy < verticalRange) {
                    // gentle knockback, no vertical pop
                    float knockDist = sqrtf(dx * dx + dz * dz);
                    if (knockDist > 0.1f) {
                        float knockX = dx / knockDist;
                        float knockZ = dz / knockDist;
                        deco->state.slime.velX = knockX * 1.5f;
                        deco->state.slime.velZ = knockZ * 1.5f;
                        deco->state.slime.velY = 0.0f;  // No vertical pop
                    }

                    deco->state.slime.jiggleVelX += ((rand() % 400) - 200) / 25.0f;
                    deco->state.slime.jiggleVelZ += ((rand() % 400) - 200) / 25.0f;
                    deco->state.slime.stretchY = 0.5f;  // Big squash
                    deco->state.slime.stretchVelY = -4.0f;

                    deco->state.slime.health--;

                    // deco AI is deferred, force an update next frame
                    deco_force_update(deco);

                    spawn_oil_particles(deco->posX, deco->posY, deco->posZ, 15);

                    if (deco->state.slime.health <= 0) {
                        deco->state.slime.isDying = true;
                        deco->state.slime.deathTimer = 0.0f;
                        if (deco->scaleX >= 0.7f) {  // SLIME_SCALE_MEDIUM or larger
                            deco->state.slime.pendingSplit = true;
                        }
                        game_trigger_hitstop(0.12f);
                    }

                    if (i < 64) spinHitEnemies |= (1ULL << i);

                    debugf("Spin hit slime %d! HP: %d\n", deco->id, deco->state.slime.health);
                }
            }

            // rats
            if (deco->type == DECO_RAT) {
                if (i < 64 && (spinHitEnemies & (1ULL << i))) continue;

                float dx = deco->posX - cubeX;
                float dz = deco->posZ - cubeZ;
                float dy = deco->posY - cubeY;

                float distSq = dx * dx + dz * dz;
                float verticalRange = 30.0f;

                if (distSq < spinRadius * spinRadius && dy > -verticalRange && dy < verticalRange) {
                    // one hit kill
                    deco->active = false;
                    spawn_oil_particles(deco->posX, deco->posY, deco->posZ, 8);
                    if (i < 64) spinHitEnemies |= (1ULL << i);
                    game_trigger_hitstop(0.12f);
                    debugf("Spin killed rat %d!\n", deco->id);
                }
            }

            // security droids, only vulnerable while shooting (sec_shoot)
            if (deco->type == DECO_DROID_SEC && !deco->state.droid.isDead) {
                bool isVulnerable = (deco->state.droid.shootAnimTimer > 0);
                
                // blocking or already hit
                if (!isVulnerable || (i < 64 && (spinHitEnemies & (1ULL << i)))) continue;

                float dx = deco->posX - cubeX;
                float dz = deco->posZ - cubeZ;
                float dy = deco->posY - cubeY;

                float distSq = dx * dx + dz * dz;
                float verticalRange = 30.0f;

                if (distSq < spinRadius * spinRadius && dy > -verticalRange && dy < verticalRange) {
                    deco->state.droid.health--;

                    if (deco->state.droid.health <= 0) {
                        deco->state.droid.isDead = true;
                        deco->state.droid.deathTimer = 0.0f;
                        spawn_oil_particles(deco->posX, deco->posY + 10.0f, deco->posZ, 12);
                        debugf("Spin killed droid %d!\n", deco->id);

                        if (deco->activationId > 0) {
                            activation_set(deco->activationId, true);
                            debugf("Droid %d death triggered activation %d\n", deco->id, deco->activationId);
                        }
                    } else {
                        // getting hit interrupts the shot
                        deco->state.droid.shootAnimTimer = 0.0f;
                        deco->state.droid.shootCooldown = DROID_SHOOT_COOLDOWN;
                        deco->state.droid.hasFiredProjectile = false;
                        spawn_oil_particles(deco->posX, deco->posY + 10.0f, deco->posZ, 4);
                        debugf("Spin hit droid %d! HP: %d\n", deco->id, deco->state.droid.health);
                    }

                    if (i < 64) spinHitEnemies |= (1ULL << i);
                    game_trigger_hitstop(0.12f);
                }
            }

            // sniper turrets
            if (deco->type == DECO_TURRET && !deco->state.turret.isDead) {
                if (i < 64 && (spinHitEnemies & (1ULL << i))) continue;

                float dx = deco->posX - cubeX;
                float dz = deco->posZ - cubeZ;
                float dy = deco->posY - cubeY;

                float distSq = dx * dx + dz * dz;
                float verticalRange = 40.0f;

                if (distSq < spinRadius * spinRadius && dy > -verticalRange && dy < verticalRange) {
                    deco->state.turret.health--;

                    if (deco->state.turret.health <= 0) {
                        deco->state.turret.isDead = true;
                        deco->state.turret.isActive = false;
                        spawn_oil_particles(deco->posX, deco->posY + 5.0f, deco->posZ, 15);
                        spawn_oil_particles(deco->posX, deco->posY + 20.0f, deco->posZ, 20);
                        spawn_oil_particles(deco->posX, deco->posY + 35.0f, deco->posZ, 15);
                        debugf("Spin destroyed turret %d!\n", deco->id);
                    } else {
                        spawn_oil_particles(deco->posX, deco->posY + 15.0f, deco->posZ, 8);
                        debugf("Spin hit turret %d! HP: %d\n", deco->id, deco->state.turret.health);
                    }

                    if (i < 64) spinHitEnemies |= (1ULL << i);
                    game_trigger_hitstop(0.12f);
                }
            }

            // pulse turrets
            if (deco->type == DECO_TURRET_PULSE && !deco->state.pulseTurret.isDead) {
                if (i < 64 && (spinHitEnemies & (1ULL << i))) continue;

                float dx = deco->posX - cubeX;
                float dz = deco->posZ - cubeZ;
                float dy = deco->posY - cubeY;

                float distSq = dx * dx + dz * dz;
                float verticalRange = 40.0f;

                if (distSq < spinRadius * spinRadius && dy > -verticalRange && dy < verticalRange) {
                    deco->state.pulseTurret.health--;

                    if (deco->state.pulseTurret.health <= 0) {
                        deco->state.pulseTurret.isDead = true;
                        deco->state.pulseTurret.isActive = false;
                        spawn_oil_particles(deco->posX, deco->posY + 5.0f, deco->posZ, 15);
                        spawn_oil_particles(deco->posX, deco->posY + 20.0f, deco->posZ, 20);
                        spawn_oil_particles(deco->posX, deco->posY + 35.0f, deco->posZ, 15);
                        debugf("Spin destroyed pulse turret %d!\n", deco->id);
                    } else {
                        spawn_oil_particles(deco->posX, deco->posY + 15.0f, deco->posZ, 8);
                        debugf("Spin hit pulse turret %d! HP: %d\n", deco->id, deco->state.pulseTurret.health);
                    }

                    if (i < 64) spinHitEnemies |= (1ULL << i);
                    game_trigger_hitstop(0.12f);
                }
            }
        }
    }

    playerState.onOilPuddle = mapRuntime.playerOnOil;

    // conveyor push
    if (playerState.isGrounded && !debugFlyMode) {
        for (int i = 0; i < mapRuntime.decoCount; i++) {
            DecoInstance* deco = &mapRuntime.decorations[i];
            if (deco->active && deco->type == DECO_CONVEYERLARGE &&
                deco->state.conveyor.playerOnBelt) {
                float pushSpeed = deco->state.conveyor.speed * deltaTime;
                cubeX += deco->state.conveyor.pushX * pushSpeed;
                cubeZ += deco->state.conveyor.pushZ * pushSpeed;
                break;  // Only apply one conveyor at a time
            }
        }
    }

    // fan lift (DECO_FAN and DECO_FAN2), horizontal movement still allowed
    if (!debugFlyMode) {
        for (int i = 0; i < mapRuntime.decoCount; i++) {
            DecoInstance* deco = &mapRuntime.decorations[i];
            bool isInFanStream = (deco->type == DECO_FAN && deco->state.fan.playerInStream) ||
                                 (deco->type == DECO_FAN2 && deco->state.fan2.playerInStream);
            if (deco->active && isInFanStream) {
                // constant lift up to max height
                float fanTopY = deco->posY + 10.0f * deco->scaleY;
                float maxHeight = fanTopY + FAN_BLOW_HEIGHT * deco->scaleY;

                // FAN2 is weaker
                float blowForce = (deco->type == DECO_FAN2) ? FAN2_BLOW_FORCE : FAN_BLOW_FORCE;
                float targetVelY = blowForce * deco->scaleY;

                // ease off near the top
                float distToMax = maxHeight - cubeY;
                if (distToMax < 30.0f && distToMax > 0.0f) {
                    targetVelY *= (distToMax / 30.0f);  // Ease out near top
                }

                if (playerState.velY < targetVelY) {
                    playerState.velY += targetVelY * 0.2f;
                    if (playerState.velY > targetVelY) playerState.velY = targetVelY;
                }

                playerState.isGrounded = false;
                isJumping = true;
                break;  // Only apply one fan at a time
            }
        }
    }

    uint32_t perfDecoUpdate = get_ticks() - perfStart;

    update_particles(deltaTime);

    update_death_decals(deltaTime);

    update_impact_stars(deltaTime);

    update_screen_shake(deltaTime);

    if (playerInvincibilityTimer > 0.0f) {
        playerInvincibilityTimer -= deltaTime;
        playerInvincibilityFlashFrame++;
        if (playerInvincibilityTimer <= 0.0f) {
            playerInvincibilityTimer = 0.0f;
            playerInvincibilityFlashFrame = 0;
        }
    }

    // deco collisions, not while dead/transitioning/debug
    perfStart = get_ticks();
    if (!playerIsDead && !debugFlyMode && !isTransitioning) {
        map_check_deco_collisions(&mapRuntime, cubeX, cubeY, cubeZ, playerRadius);

        // turret shots, 1 damage each
        if (!playerIsHurt && !playerIsRespawning) {
            if (map_check_turret_projectiles(&mapRuntime, cubeX, cubeY, cubeZ, playerRadius, PLAYER_HEIGHT)) {
                player_take_damage(1);
            }
            // pulse turret homing shots, 1 damage each
            if (map_check_pulse_turret_projectiles(&mapRuntime, cubeX, cubeY, cubeZ, playerRadius, PLAYER_HEIGHT)) {
                player_take_damage(1);
            }
        }
    }
    uint32_t perfDecoCollision = get_ticks() - perfStart;

    static int perfFrameCount = 0;
    static uint32_t perfAnimTotal = 0;
    static uint32_t perfDecoUpdateTotal = 0;
    static uint32_t perfDecoCollisionTotal = 0;
    static uint32_t perfCollisionTotal = 0;
    static uint32_t perfWallTotal = 0;
    static uint32_t perfDecoWallTotal = 0;
    static uint32_t perfGroundTotal = 0;
    static uint32_t perfDecoGroundTotal = 0;
    static uint32_t perfFrameStart = 0;

    if (perfFrameCount == 0) {
        perfFrameStart = get_ticks();
    }

    perfAnimTotal += perfAnimTime;
    perfDecoUpdateTotal += perfDecoUpdate;
    perfDecoCollisionTotal += perfDecoCollision;
    perfCollisionTotal += perfCollisionTime;
    perfWallTotal += perfWallTime;
    perfDecoWallTotal += perfDecoWallTime;
    perfGroundTotal += perfGroundTime;
    perfDecoGroundTotal += perfDecoGroundTime;
    perfFrameCount++;

    if (perfFrameCount >= 60) {
        uint32_t frameTime = get_ticks() - perfFrameStart;
        float avgFPS = 60.0f / (frameTime / (float)TICKS_PER_SECOND);
        // TICKS_PER_SECOND is 46875000, ~47 ticks per us
        #define TICKS_TO_US_AVG(t) ((int)((t) * 1000000ULL / TICKS_PER_SECOND / 60))
        // 33333us budget per frame at 30fps
        int cpuLogicUs = TICKS_TO_US_AVG(perfAnimTotal + perfCollisionTotal + perfDecoUpdateTotal + perfDecoCollisionTotal);
        int frameUs = (int)(frameTime * 1000000ULL / TICKS_PER_SECOND / 60);
        g_lastFrameUs = frameUs;
        int budgetLeft = 33333 - frameUs;
        debugf("=== PERF (60f avg) FPS=%.1f Frame=%dus CPU=%dus Budget=%dus ===\n",
            avgFPS, frameUs, cpuLogicUs, budgetLeft);
        debugf("  Player: Anim=%dus Collision=%dus (Wall=%d Gnd=%d DecoWall=%d DecoGnd=%d)\n",
            TICKS_TO_US_AVG(perfAnimTotal),
            TICKS_TO_US_AVG(perfCollisionTotal),
            TICKS_TO_US_AVG(perfWallTotal),
            TICKS_TO_US_AVG(perfGroundTotal),
            TICKS_TO_US_AVG(perfDecoWallTotal),
            TICKS_TO_US_AVG(perfDecoGroundTotal));
        debugf("  Decos: Update=%dus Collision=%dus\n",
            TICKS_TO_US_AVG(perfDecoUpdateTotal),
            TICKS_TO_US_AVG(perfDecoCollisionTotal));
        if (g_slimeUpdateCount > 0) {
            debugf("  Slime (%d): Ground=%dus DecoGnd=%dus Wall=%dus Math=%dus Spring=%dus\n",
                g_slimeUpdateCount / 60,
                TICKS_TO_US_AVG(g_slimeGroundTicks),
                TICKS_TO_US_AVG(g_slimeDecoGroundTicks),
                TICKS_TO_US_AVG(g_slimeWallTicks),
                TICKS_TO_US_AVG(g_slimeMathTicks),
                TICKS_TO_US_AVG(g_slimeSpringTicks));
        }
        debugf("  Render: Total=%dus Map=%dus Deco=%dus Player=%dus Shadow=%dus HUD=%dus\n",
            TICKS_TO_US_AVG(g_renderTotalTicks),
            TICKS_TO_US_AVG(g_renderMapTicks),
            TICKS_TO_US_AVG(g_renderDecoTicks),
            TICKS_TO_US_AVG(g_renderPlayerTicks),
            TICKS_TO_US_AVG(g_renderShadowTicks),
            TICKS_TO_US_AVG(g_renderHUDTicks));
        debugf("  Other: Audio=%dus Input=%dus Camera=%dus\n",
            TICKS_TO_US_AVG(g_audioTicks),
            TICKS_TO_US_AVG(g_inputTicks),
            TICKS_TO_US_AVG(g_cameraTicks));

        g_slimeGroundTicks = 0;
        g_slimeDecoGroundTicks = 0;
        g_slimeWallTicks = 0;
        g_slimeMathTicks = 0;
        g_slimeSpringTicks = 0;
        g_slimeUpdateCount = 0;
        g_renderMapTicks = 0;
        g_renderDecoTicks = 0;
        g_renderPlayerTicks = 0;
        g_renderShadowTicks = 0;
        g_renderHUDTicks = 0;
        g_renderTotalTicks = 0;
        g_audioTicks = 0;
        g_inputTicks = 0;
        g_cameraTicks = 0;
        #undef TICKS_TO_US_AVG
        perfFrameCount = 0;
        perfAnimTotal = 0;
        perfDecoUpdateTotal = 0;
        perfDecoCollisionTotal = 0;
        perfCollisionTotal = 0;
        perfWallTotal = 0;
        perfDecoWallTotal = 0;
        perfGroundTotal = 0;
        perfDecoGroundTotal = 0;
    }

    // death iris
    if (playerIsDead && !playerIsRespawning) {
        playerDeathTimer += deltaTime;

        T3DVec3 playerWorld = {{cubeX, cubeY + 10.0f, cubeZ}};  // Slightly above feet
        T3DVec3 playerScreen = {{0, 0, -1}};  // z < 0 skips the iris update
        t3d_viewport_calc_viewspace_pos(&viewport, &playerScreen, &playerWorld);

        if (playerScreen.v[2] > 0) {
            irisTargetX = playerScreen.v[0];
            irisTargetY = playerScreen.v[1];
        }

        // start the iris once the death anim has played
        if (playerDeathTimer > DEATH_ANIMATION_TIME) {
            if (!irisActive) {
                irisActive = true;
                irisRadius = 400.0f;  // Start larger than screen
                irisCenterX = 160.0f;  // Start at screen center
                irisCenterY = 120.0f;
                // start at screen center, garbage values here crash the RDP
                irisTargetX = 160.0f;
                irisTargetY = 120.0f;
                irisPaused = false;
                irisPauseTimer = 0.0f;
            }

            float centerLerp = 0.15f;
            irisCenterX += (irisTargetX - irisCenterX) * centerLerp;
            irisCenterY += (irisTargetY - irisCenterY) * centerLerp;

            if (irisPaused) {
                // hold the small circle for a beat
                irisPauseTimer += deltaTime;
                if (irisPauseTimer >= IRIS_PAUSE_DURATION) {
                    irisPaused = false;
                }
            } else if (irisRadius > IRIS_PAUSE_RADIUS && !irisPaused && irisPauseTimer == 0.0f) {
                float shrinkSpeed = irisRadius * 0.06f;
                if (shrinkSpeed < 3.0f) shrinkSpeed = 3.0f;
                irisRadius -= shrinkSpeed;

                if (irisRadius <= IRIS_PAUSE_RADIUS) {
                    irisRadius = IRIS_PAUSE_RADIUS;
                    irisPaused = true;
                    irisPauseTimer = 0.0f;
                }
            } else if (irisRadius > 0.0f) {
                float shrinkSpeed = irisRadius * 0.12f;  // Faster closing
                if (shrinkSpeed < 2.0f) shrinkSpeed = 2.0f;
                irisRadius -= shrinkSpeed;
                if (irisRadius < 0.0f) irisRadius = 0.0f;
            }

            // respawn keys off fadeAlpha
            fadeAlpha = (irisRadius <= 0.0f) ? 1.0f : 0.0f;

            // closed: respawn
            if (irisRadius <= 0.0f && !playerIsRespawning) {
                playerIsRespawning = true; g_playerIsRespawning = true;

                playerHealth = maxPlayerHealth;
                playerIsDead = false;
                playerIsHurt = false;
                playerHurtAnimTime = 0.0f;
                playerCurrentPainAnim = NULL;
                playerInvincibilityTimer = 0.0f;
                playerInvincibilityFlashFrame = 0;
                playerDeathTimer = 0.0f;

                // buttons, lasers, moving platforms etc
                activation_reset_all();

                // checkpoint, else level start
                debugf("Respawn: g_checkpointActive=%d, checkpoint=(%.1f, %.1f, %.1f)\n",
                       g_checkpointActive, g_checkpointX, g_checkpointY, g_checkpointZ);
                if (g_checkpointActive) {
                    cubeX = g_checkpointX;
                    cubeY = g_checkpointY;
                    cubeZ = g_checkpointZ;
                    debugf("Respawning at CHECKPOINT: (%.1f, %.1f, %.1f)\n", cubeX, cubeY, cubeZ);
                } else {
                    bool foundSpawn = false;
                    for (int i = 0; i < mapRuntime.decoCount; i++) {
                        DecoInstance* deco = &mapRuntime.decorations[i];
                        if (deco->type == DECO_PLAYERSPAWN && deco->active) {
                            cubeX = deco->posX;
                            cubeY = deco->posY;
                            cubeZ = deco->posZ;
                            foundSpawn = true;
                            debugf("Respawning at PLAYERSPAWN: (%.1f, %.1f, %.1f)\n", cubeX, cubeY, cubeZ);
                            break;
                        }
                    }
                    if (!foundSpawn) {
                        const LevelData* level = ALL_LEVELS[currentLevel];
                        cubeX = level->playerStartX;
                        cubeY = level->playerStartY;
                        cubeZ = level->playerStartZ;
                        debugf("Respawning at LEVEL START (fallback): (%.1f, %.1f, %.1f)\n", cubeX, cubeY, cubeZ);
                    }
                }

                // snap to ground, but if that fails trust the checkpoint, the player was just
                // standing there (moving platforms can make the ground check miss)
                float groundY = maploader_get_ground_height(&mapLoader, cubeX, cubeY + 100.0f, cubeZ);
                if (groundY > INVALID_GROUND_Y) {
                    cubeY = groundY;
                    debugf("Snapped to ground at Y=%.1f\n", groundY);
                } else if (g_checkpointActive) {
                    debugf("WARNING: No ground at checkpoint (%.1f, %.1f, %.1f), using checkpoint Y anyway\n", cubeX, cubeY, cubeZ);
                } else {
                    // no checkpoint and no ground: last resort, PlayerSpawn
                    debugf("WARNING: No ground at respawn pos (%.1f, %.1f, %.1f), searching for spawn...\n", cubeX, cubeY, cubeZ);
                    for (int i = 0; i < mapRuntime.decoCount; i++) {
                        DecoInstance* deco = &mapRuntime.decorations[i];
                        if (deco->type == DECO_PLAYERSPAWN && deco->active) {
                            cubeX = deco->posX;
                            cubeY = deco->posY;
                            cubeZ = deco->posZ;
                            groundY = maploader_get_ground_height(&mapLoader, cubeX, cubeY + 100.0f, cubeZ);
                            if (groundY > INVALID_GROUND_Y) {
                                cubeY = groundY;
                            }
                            debugf("Fallback to PLAYERSPAWN: (%.1f, %.1f, %.1f)\n", cubeX, cubeY, cubeZ);
                            break;
                        }
                    }
                }
                prevCubeX = cubeX; prevCubeY = cubeY; prevCubeZ = cubeZ;
                renderCubeX = cubeX; renderCubeY = cubeY; renderCubeZ = cubeZ;
                playerState.velX = 0.0f;
                playerState.velY = 0.0f;
                playerState.velZ = 0.0f;
                playerState.isGrounded = false;

                isCharging = false;
                isJumping = false;
                isLanding = false;
                jumpAnimPaused = false;
                jumpChargeTime = 0.0f;
                jumpComboCount = 0;
                jumpComboTimer = 0.0f;
                idleFrames = 0;
                playingFidget = false;
                fidgetPlayTime = 0.0f;

                armsIsSpinning = false;
                armsIsWhipping = false;
                armsHasDoubleJumped = false;
                armsIsGliding = false;
                armsIsWallJumping = false;
                armsSpinTime = 0.0f;
                armsWhipTime = 0.0f;
                spinHitCooldown = 0.0f;

                torsoIsWallJumping = false;
                wallJumpInputBuffer = 0;

                // controls come back when the iris opens
                playerState.canMove = false;
                playerState.canRotate = false;
                playerState.canJump = false;
                playerState.isGliding = false;
                playerState.isSliding = false;

                if (currentPart == PART_TORSO && torsoHasAnims && torsoAnimIdle.animRef != NULL) {
                    t3d_anim_attach(&torsoAnimIdle, &torsoSkel);
                    t3d_anim_set_time(&torsoAnimIdle, 0.0f);
                    t3d_anim_set_playing(&torsoAnimIdle, true);
                    t3d_anim_update(&torsoAnimIdle, 0.0f);
                    if (skeleton_is_valid(&torsoSkel)) {
                        t3d_skeleton_update(&torsoSkel);
                    }
                    debugf("Reset to idle animation on respawn\n");
                } else if (currentPart == PART_ARMS && armsHasAnims && armsAnimIdle.animRef != NULL) {
                    t3d_anim_attach(&armsAnimIdle, &torsoSkel);
                    t3d_anim_set_time(&armsAnimIdle, 0.0f);
                    t3d_anim_set_playing(&armsAnimIdle, true);
                    t3d_anim_update(&armsAnimIdle, 0.0f);
                    if (skeleton_is_valid(&torsoSkel)) {
                        t3d_skeleton_update(&torsoSkel);
                    }
                    debugf("Reset to idle animation on respawn (arms mode)\n");
                }

                // reload decos
                rspq_wait();
                map_runtime_free(&mapRuntime);
                map_runtime_init(&mapRuntime, FB_COUNT, VISIBILITY_RANGE);
                currentlyAttachedAnim = NULL;
                level_load(currentLevel, &mapLoader, &mapRuntime);
                mapRuntime.mapLoader = &mapLoader;  // turret raycasts need it

                game_clear_fog_override();

                if (lightingState.hasCheckpointLighting) {
                    restore_checkpoint_lighting();
                } else {
                    init_lighting_state(currentLevel);
                }

                currentPart = (RobotParts)level_get_body_part(currentLevel);

                // let TransitionCollisions fire again
                for (int i = 0; i < mapRuntime.decoCount; i++) {
                    DecoInstance* deco = &mapRuntime.decorations[i];
                    if (deco->type == DECO_TRANSITIONCOLLISION && deco->active) {
                        deco->state.transition.triggered = false;
                    }
                }

                // first PlayerSpawn, unless respawning at a checkpoint
                if (!g_checkpointActive) {
                    for (int i = 0; i < mapRuntime.decoCount; i++) {
                        DecoInstance* deco = &mapRuntime.decorations[i];
                        if (deco->type == DECO_PLAYERSPAWN && deco->active) {
                            cubeX = deco->posX;
                            cubeY = deco->posY;
                            cubeZ = deco->posZ;
                            break;
                        }
                    }
                }

                // stay black, start the hold timer
                fadeAlpha = 1.0f;
                playerRespawnDelayTimer = 0.0f;
                debugf("Player respawned!\n");
            }
        }
    }

    // iris back open after the hold
    if (playerIsRespawning) {
        playerRespawnDelayTimer += deltaTime;

        if (playerRespawnDelayTimer > RESPAWN_HOLD_TIME) {
            float fadeInProgress = (playerRespawnDelayTimer - RESPAWN_HOLD_TIME) / RESPAWN_FADE_IN_TIME;

            irisRadius = fadeInProgress * 400.0f;
            if (irisRadius > 400.0f) irisRadius = 400.0f;

            T3DVec3 playerWorld = {{cubeX, cubeY + 10.0f, cubeZ}};
            T3DVec3 playerScreen = {{0, 0, -1}};  // z < 0 skips the iris update
            t3d_viewport_calc_viewspace_pos(&viewport, &playerScreen, &playerWorld);
            if (playerScreen.v[2] > 0) {
                irisCenterX = playerScreen.v[0];
                irisCenterY = playerScreen.v[1];
            }

            fadeAlpha = 1.0f - fadeInProgress;
            if (fadeAlpha <= 0.0f) {
                fadeAlpha = 0.0f;
                playerIsRespawning = false; g_playerIsRespawning = false;
                playerRespawnDelayTimer = 0.0f;
                irisActive = false;
                irisRadius = 400.0f;

                // snap to ground so we don't hover
                float groundY = maploader_get_ground_height(&mapLoader, cubeX, cubeY + 50.0f, cubeZ);
                if (groundY > -9000.0f) {
                    cubeY = groundY;
                    prevCubeX = cubeX; prevCubeY = groundY; prevCubeZ = cubeZ;
                    renderCubeX = cubeX; renderCubeY = groundY; renderCubeZ = cubeZ;
                    playerState.isGrounded = true;
                    playerState.velY = 0.0f;
                    isJumping = false;
                    isLanding = false;
                }

                playerState.canMove = true;
                playerState.canRotate = true;
                playerState.canJump = true;
            }
        }
    }

    // pre-transition: wait, slide whistle, thud, Psyops logo, then the real transition
    if (isPreTransitioning) {
        preTransitionTimer += deltaTime;

        // 2s: slide whistle
        if (preTransitionTimer >= PRE_TRANSITION_WAIT_TIME && preTransitionTimer - deltaTime < PRE_TRANSITION_WAIT_TIME) {
            wav64_play(&sfxSlideWhistle, 2);
        }

        // 3.5s: thud
        float thudTime = PRE_TRANSITION_WAIT_TIME + PRE_TRANSITION_THUD_TIME;
        if (preTransitionTimer >= thudTime && preTransitionTimer - deltaTime < thudTime) {
            wav64_play(&sfxMetallicThud, 3);
        }

        // 4s: logo
        float logoStartTime = PRE_TRANSITION_WAIT_TIME + PRE_TRANSITION_THUD_TIME + PRE_TRANSITION_LOGO_DELAY;
        if (preTransitionTimer >= logoStartTime && preTransitionTimer - deltaTime < logoStartTime) {
            if (preTransitionLogo == NULL) {
                rspq_wait();
                preTransitionLogo = sprite_load("rom:/Logo.sprite");
            }
        }

        // then start the actual transition
        float totalPreTransitionTime = PRE_TRANSITION_WAIT_TIME + PRE_TRANSITION_THUD_TIME + PRE_TRANSITION_LOGO_DELAY + PRE_TRANSITION_LOGO_TIME;
        if (preTransitionTimer >= totalPreTransitionTime) {
            start_actual_level_transition();
        }
    }

    if (isTransitioning) {
        transitionTimer += deltaTime;

        // fade out
        if (transitionTimer <= TRANSITION_FADE_OUT_TIME) {
            fadeAlpha = transitionTimer / TRANSITION_FADE_OUT_TIME;
            if (fadeAlpha > 1.0f) fadeAlpha = 1.0f;
        }
        // load when fully black
        else if (transitionTimer > TRANSITION_FADE_OUT_TIME &&
                 transitionTimer <= TRANSITION_FADE_OUT_TIME + TRANSITION_HOLD_TIME) {
            fadeAlpha = 1.0f;

            // only once, at the start of this phase
            if (transitionTimer - deltaTime <= TRANSITION_FADE_OUT_TIME) {
                debugf("Loading level %d via scene reinit...\n", targetTransitionLevel);

                int spawnToUse = targetTransitionSpawn;

                currentLevel = (LevelID)targetTransitionLevel;
                selectedLevelID = targetTransitionLevel;

                // full scene deinit/init handles models, lighting, music, cutscenes etc
                deinit_game_scene();
                init_game_scene();

                // non-default spawn point
                if (spawnToUse > 0) {
                    int spawnIndex = 0;
                    for (int i = 0; i < mapRuntime.decoCount; i++) {
                        DecoInstance* deco = &mapRuntime.decorations[i];
                        if (deco->type == DECO_PLAYERSPAWN && deco->active) {
                            if (spawnIndex == spawnToUse) {
                                cubeX = deco->posX;
                                cubeY = deco->posY;
                                cubeZ = deco->posZ;
                                float groundY = maploader_get_ground_height(&mapLoader, cubeX, cubeY + 50.0f, cubeZ);
                                if (groundY > -9000.0f) {
                                    cubeY = groundY;
                                }
                                prevCubeX = cubeX; prevCubeY = cubeY; prevCubeZ = cubeZ;
                                renderCubeX = cubeX; renderCubeY = cubeY; renderCubeZ = cubeZ;
                                smoothCamX = cubeX;
                                smoothCamY = cubeY + 49.0f;
                                smoothCollisionCamX = cubeX;
                                smoothCollisionCamY = cubeY + 49.0f;
                                smoothCollisionCamZ = cubeZ - 120.0f;
                                camPos.v[0] = cubeX;
                                camPos.v[1] = cubeY + 49.0f;
                                camPos.v[2] = cubeZ - 120.0f;
                                camTarget.v[0] = cubeX;
                                camTarget.v[1] = cubeY;
                                debugf("Level transition: Using spawn point %d at (%.1f, %.1f, %.1f)\n",
                                    spawnToUse, cubeX, cubeY, cubeZ);
                                break;
                            }
                            spawnIndex++;
                        }
                    }
                }

                // init_game_scene reset these
                isTransitioning = true;
                transitionTimer = TRANSITION_FADE_OUT_TIME + 0.01f;  // In hold phase, past the load trigger
                fadeAlpha = 1.0f;  // Keep screen black

                debugf("Level transition complete!\n");
            }
        }
        // fade in
        else if (transitionTimer > TRANSITION_FADE_OUT_TIME + TRANSITION_HOLD_TIME) {
            float fadeInProgress = (transitionTimer - TRANSITION_FADE_OUT_TIME - TRANSITION_HOLD_TIME) / TRANSITION_FADE_IN_TIME;
            fadeAlpha = 1.0f - fadeInProgress;
            if (fadeAlpha < 0.0f) fadeAlpha = 0.0f;

            if (fadeAlpha <= 0.0f) {
                isTransitioning = false;
                transitionTimer = 0.0f;
            }
        }
    }

    level_banner_update(&levelBanner, deltaTime);

    if (tutorialActive) {
        joypad_poll();  // controls_update is skipped, so poll here
    }
    tutorial_update(JOYPAD_PORT_1);

    // no pause during demos, tutorials, cutscenes etc
    joypad_buttons_t pressedStart = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    if (pressedStart.start && !isPaused && !playerIsDead && !isTransitioning && !g_demoMode && !tutorialActive && !cs2Playing && !cs3Playing && !cs4Playing) {
        show_pause_menu();
    }

    // debug: L+R+Z = level complete
    if (debugFlyMode) {
        joypad_buttons_t held = joypad_get_buttons_held(JOYPAD_PORT_1);
        if (held.l && held.r && pressedStart.z) {
            game_show_level_complete();
        }
    }

}

void draw_game_scene(void) {
    HEAP_CHECK("draw_start");

    uint32_t renderStart = get_ticks();

    // Interpolate between previous and current position for rendering. Physics is
    // fixed step but frames don't always line up, this smooths it out, mostly when
    // frames drop.
#if FRAME_PACING_ENABLED
    renderCubeX = prevCubeX + (cubeX - prevCubeX) * frameLerpFactor;
    renderCubeY = prevCubeY + (cubeY - prevCubeY) * frameLerpFactor;
    renderCubeZ = prevCubeZ + (cubeZ - prevCubeZ) * frameLerpFactor;
#else
    renderCubeX = cubeX;
    renderCubeY = cubeY;
    renderCubeZ = cubeZ;
#endif

    surface_t *disp = display_get();
    surface_t *zbuf = display_get_zbuf();
    rdpq_attach(disp, zbuf);

    // background lerps toward the fog override color if one is active, otherwise
    // the level background
    uint8_t levelBgR, levelBgG, levelBgB;
    level_get_bg_color(currentLevel, &levelBgR, &levelBgG, &levelBgB);

    float targetBgR, targetBgG, targetBgB;
    if (fogOverrideActive) {
        targetBgR = fogOverrideR;
        targetBgG = fogOverrideG;
        targetBgB = fogOverrideB;
    } else {
        targetBgR = levelBgR;
        targetBgG = levelBgG;
        targetBgB = levelBgB;
    }

    // first frame or after a level change
    if (!bgLerpInitialized) {
        bgLerpR = levelBgR;
        bgLerpG = levelBgG;
        bgLerpB = levelBgB;
        bgLerpInitialized = true;
    }

    float lerpSpeed = BG_LERP_SPEED * DELTA_TIME;
    bgLerpR += (targetBgR - bgLerpR) * lerpSpeed;
    bgLerpG += (targetBgG - bgLerpG) * lerpSpeed;
    bgLerpB += (targetBgB - bgLerpB) * lerpSpeed;

    uint8_t bgR = (uint8_t)(bgLerpR < 0 ? 0 : (bgLerpR > 255 ? 255 : bgLerpR));
    uint8_t bgG = (uint8_t)(bgLerpG < 0 ? 0 : (bgLerpG > 255 ? 255 : bgLerpG));
    uint8_t bgB = (uint8_t)(bgLerpB < 0 ? 0 : (bgLerpB > 255 ? 255 : bgLerpB));
    rdpq_clear(RGBA32(bgR, bgG, bgB, 0xFF));
    rdpq_clear_z(0xFFFC);

    t3d_frame_start();
    t3d_viewport_attach(&viewport);

    // camera + shake
    T3DVec3 shakenCamPos = {{camPos.v[0] + shakeOffsetX, camPos.v[1] + shakeOffsetY, camPos.v[2]}};
    t3d_viewport_set_projection(&viewport, T3D_DEG_TO_RAD(70.0f), 10.0f, 1000.0f);
    t3d_viewport_look_at(&viewport, &shakenCamPos, &camTarget, &(T3DVec3){{0, 1, 0}});

    // Two lights: the map light is static (level data) and only hits stage
    // geometry; the entity light can be changed by DECO_LIGHT_TRIGGER and hits
    // the player and decos.

    // ambient hits everything, triggers can change it
    uint8_t ambientColor[4] = {lightingState.ambientR, lightingState.ambientG, lightingState.ambientB, 0xFF};

    // map light
    uint8_t mapLightColor[4] = {lightingState.directionalR, lightingState.directionalG, lightingState.directionalB, 0xFF};
    float mapLightDirX, mapLightDirY, mapLightDirZ;
    level_get_light_direction(currentLevel, &mapLightDirX, &mapLightDirY, &mapLightDirZ);
    T3DVec3 mapLightDir = {{mapLightDirX, mapLightDirY, mapLightDirZ}};
    t3d_vec3_norm(&mapLightDir);

    t3d_light_set_ambient(ambientColor);
    t3d_light_set_directional(0, mapLightColor, &mapLightDir);

    // level point light, if any
    int lightCount = 1;  // Start with directional light
    float levelLightX, levelLightY, levelLightZ;
    if (level_get_point_light(currentLevel, &levelLightX, &levelLightY, &levelLightZ)) {
        uint8_t levelLightColor[4] = {255, 255, 255, 0xFF};
        T3DVec3 levelLightPos = {{levelLightX, levelLightY, levelLightZ}};
        t3d_light_set_point(lightCount, levelLightColor, &levelLightPos, 2000.0f, false);
        lightCount++;
    }

    // DECO_LIGHT point lights (map geometry)
    for (int i = 0; i < mapRuntime.decoCount && lightCount < 7; i++) {
        DecoInstance* inst = &mapRuntime.decorations[i];
        if (!inst->active || inst->type != DECO_LIGHT) continue;

        uint8_t decoLightColor[4] = {
            inst->state.light.colorR,
            inst->state.light.colorG,
            inst->state.light.colorB,
            0xFF
        };
        T3DVec3 decoLightPos = {{inst->posX, inst->posY, inst->posZ}};
        t3d_light_set_point(lightCount, decoLightColor, &decoLightPos, inst->state.light.radius, false);
        lightCount++;
    }

    // map light count, no DECO_LIGHT_NOMAP or buff light
    t3d_light_set_count(lightCount);

    // party fog overrides level fog. rdpq_mode_fog() sets up the blender, fog
    // doesn't work without it
    if (partyFogIntensity > 0.01f) {
        uint8_t partyR, partyG, partyB;
        hsv_to_rgb(partyFogHue, 0.5f, 0.6f, &partyR, &partyG, &partyB);  // Subtle colors
        rdpq_mode_fog(RDPQ_FOG_STANDARD);
        rdpq_set_fog_color(RGBA32(partyR, partyG, partyB, 255));

        // starts close but thin, a haze rather than a wall
        float fogNear = 60.0f - (partyFogIntensity * 30.0f);    // 60 -> 30 (close to camera)
        float fogFar = 450.0f - (partyFogIntensity * 100.0f);   // 450 -> 350 (far enough to see scene)
        t3d_fog_set_range(fogNear, fogFar);
        t3d_fog_set_enabled(true);
    } else {
        // per-level fog, DECO_FOGCOLOR can override
        uint8_t fogR, fogG, fogB;
        float fogNear, fogFar;
        bool fogEnabled = level_get_fog_settings(currentLevel, &fogR, &fogG, &fogB, &fogNear, &fogFar);

        // DECO_FOGCOLOR reads this
        currentFogR = fogR;
        currentFogG = fogG;
        currentFogB = fogB;
        currentFogNear = fogNear;
        currentFogFar = fogFar;

        if (fogOverrideActive && fogEnabled) {
            fogR = fogOverrideR;
            fogG = fogOverrideG;
            fogB = fogOverrideB;
            fogNear = fogOverrideNear;
            fogFar = fogOverrideFar;
        }

        if (fogEnabled) {
            rdpq_mode_fog(RDPQ_FOG_STANDARD);
            rdpq_set_fog_color(RGBA32(fogR, fogG, fogB, 255));
            t3d_fog_set_range(fogNear, fogFar);
            t3d_fog_set_enabled(true);
        } else {
            rdpq_mode_fog(0);
            t3d_fog_set_enabled(false);
        }
    }

    HEAP_CHECK("pre_maps");

    uint32_t mapStart = get_ticks();
    maploader_draw_culled(&mapLoader, frameIdx, &viewport);
    g_renderMapTicks += get_ticks() - mapStart;

    // flush so the RDP buffer doesn't overflow
    rspq_flush();

    // full sync after the maps, left in from chasing an RSP hang
    rspq_wait();

    HEAP_CHECK("post_maps");

    // switch to the entity light for decos and the player
    uint8_t entityLightColor[4] = {lightingState.entityDirectR, lightingState.entityDirectG, lightingState.entityDirectB, 0xFF};
    T3DVec3 entityLightDir = {{lightingState.entityLightDirX, lightingState.entityLightDirY, lightingState.entityLightDirZ}};
    t3d_vec3_norm(&entityLightDir);
    t3d_light_set_directional(0, entityLightColor, &entityLightDir);

    // DECO_LIGHT_NOMAP: decos/player only
    for (int i = 0; i < mapRuntime.decoCount && lightCount < 7; i++) {
        DecoInstance* inst = &mapRuntime.decorations[i];
        if (!inst->active || inst->type != DECO_LIGHT_NOMAP) continue;

        uint8_t decoLightColor[4] = {
            inst->state.light.colorR,
            inst->state.light.colorG,
            inst->state.light.colorB,
            0xFF
        };
        T3DVec3 decoLightPos = {{inst->posX, inst->posY, inst->posZ}};
        t3d_light_set_point(lightCount, decoLightColor, &decoLightPos, inst->state.light.radius, false);
        lightCount++;
    }

    // blue light around the player while a buff is active
    bool hasBuff = buffJumpActive || buffGlideActive || buffSpeedTimer > 0.0f;
    if (hasBuff && lightCount < 7) {
        uint8_t buffLightColor[4] = {80, 160, 255, 0xFF};  // Light blue
        T3DVec3 playerLightPos = {{cubeX, cubeY + 10.0f, cubeZ}};
        t3d_light_set_point(lightCount, buffLightColor, &playerLightPos, 120.0f, false);
        lightCount++;
    }

    t3d_light_set_count(lightCount);

    uint32_t decoRenderStart = get_ticks();
    float checkX = debugFlyMode ? debugCamX : cubeX;

    // models may be mid-reload during transitions, drawing them is a use-after-free
    bool skipDecoDrawing = isTransitioning &&
        transitionTimer > TRANSITION_FADE_OUT_TIME &&
        transitionTimer <= TRANSITION_FADE_OUT_TIME + TRANSITION_HOLD_TIME;

    int decoDrawCount = 0;  // for the periodic RDP flush
    for (int i = 0; i < mapRuntime.decoCount && !skipDecoDrawing; i++) {
        DecoInstance* deco = &mapRuntime.decorations[i];
        if (!deco->active || deco->type == DECO_NONE) continue;

        float dist = fabsf(deco->posX - checkX);
        float visRange = (deco->type == DECO_COG) ? COG_VISIBILITY_RANGE : DECO_VISIBILITY_RANGE;
        // HOTPIPE has a baked model offset, STAGE7/LEVEL3_STREAM always draw, so no culling
        if (deco->type != DECO_HOTPIPE && deco->type != DECO_STAGE7 && deco->type != DECO_LEVEL3_STREAM && dist > visRange) continue;

        // triggers only show in debug mode
        if (deco->type == DECO_PLAYERSPAWN && !debugFlyMode) continue;
        if (deco->type == DECO_DAMAGECOLLISION && !debugFlyMode) continue;
        if (deco->type == DECO_DAMAGECUBE_LIGHT && !debugFlyMode) continue;
        if (deco->type == DECO_TRANSITIONCOLLISION && !debugFlyMode) continue;
        if (deco->type == DECO_DIALOGUETRIGGER && !debugFlyMode) continue;
        if (deco->type == DECO_INTERACTTRIGGER && !debugFlyMode) continue;
        if (deco->type == DECO_PATROLPOINT && !debugFlyMode) continue;
        if (deco->type == DECO_PAIN_TUBE && !debugFlyMode) continue;
        if (deco->type == DECO_CHECKPOINT && !debugFlyMode) continue;
        if (deco->type == DECO_RAT && g_demoMode) continue;  // Hide rats in demo mode

        if (deco->type == DECO_PLAYERSPAWN && debugFlyMode) {
            DecoTypeRuntime* spawnType = map_get_deco_type(&mapRuntime, DECO_PLAYERSPAWN);
            if (spawnType && spawnType->model) {
                int matIdx = frameIdx * MAX_DECORATIONS + i;
                float renderYOffset = 0.2f;
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                rdpq_set_mode_standard();
                rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                rdpq_set_prim_color(RGBA32(0, 255, 0, 128));  // Semi-transparent green

                t3d_model_draw(spawnType->model);
                t3d_matrix_pop(1);
            }
            continue;
        }

        if (deco->type == DECO_DAMAGECOLLISION && debugFlyMode) {
            DecoTypeRuntime* damageType = map_get_deco_type(&mapRuntime, DECO_DAMAGECOLLISION);
            if (damageType && damageType->model) {
                int matIdx = frameIdx * MAX_DECORATIONS + i;
                float renderYOffset = 0.2f;
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                rdpq_set_mode_standard();
                rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                rdpq_set_prim_color(RGBA32(255, 0, 0, 128));  // Semi-transparent red

                t3d_model_draw(damageType->model);
                t3d_matrix_pop(1);
            }
            continue;
        }

        if (deco->type == DECO_TRANSITIONCOLLISION && debugFlyMode) {
            DecoTypeRuntime* transitionType = map_get_deco_type(&mapRuntime, DECO_TRANSITIONCOLLISION);
            if (transitionType && transitionType->model) {
                int matIdx = frameIdx * MAX_DECORATIONS + i;
                float renderYOffset = 0.2f;
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                rdpq_set_mode_standard();
                rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                rdpq_set_prim_color(RGBA32(0, 255, 255, 128));  // Semi-transparent cyan

                t3d_model_draw(transitionType->model);
                t3d_matrix_pop(1);
            }
            continue;
        }

        // DialogueTrigger (yellow)
        if (deco->type == DECO_DIALOGUETRIGGER && debugFlyMode) {
            // borrow the BlueCube from PLAYERSPAWN
            DecoTypeRuntime* cubeType = map_get_deco_type(&mapRuntime, DECO_PLAYERSPAWN);
            if (cubeType && cubeType->model) {
                int matIdx = frameIdx * MAX_DECORATIONS + i;
                // BlueCube is 128 wide (-64..64), scale to the trigger radius
                float radius = deco->state.dialogueTrigger.triggerRadius;
                float scale = radius / 64.0f;
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){scale, scale * 0.3f, scale},  // Flatter to look like a zone
                    (float[3]){0.0f, 0.0f, 0.0f},
                    (float[3]){deco->posX, deco->posY + 5.0f, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                rdpq_set_mode_standard();
                rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                rdpq_set_prim_color(RGBA32(255, 255, 0, 100));  // Semi-transparent yellow

                t3d_model_draw(cubeType->model);
                t3d_matrix_pop(1);
            }
            continue;
        }

        // InteractTrigger (orange)
        if (deco->type == DECO_INTERACTTRIGGER && debugFlyMode) {
            // borrow the BlueCube from PLAYERSPAWN
            DecoTypeRuntime* cubeType = map_get_deco_type(&mapRuntime, DECO_PLAYERSPAWN);
            if (cubeType && cubeType->model) {
                int matIdx = frameIdx * MAX_DECORATIONS + i;
                // BlueCube is 128 wide (-64..64), scale to the trigger radius
                float radius = deco->state.interactTrigger.triggerRadius;
                float scale = radius / 64.0f;
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){scale, scale * 0.3f, scale},
                    (float[3]){0.0f, 0.0f, 0.0f},
                    (float[3]){deco->posX, deco->posY + 5.0f, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                rdpq_set_mode_standard();
                rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                rdpq_set_prim_color(RGBA32(255, 165, 0, 100));  // Semi-transparent orange

                t3d_model_draw(cubeType->model);
                t3d_matrix_pop(1);
            }
            continue;
        }

        DecoTypeRuntime* decoType = map_get_deco_type(&mapRuntime, deco->type);
        if (decoType && decoType->model) {
            int matIdx = frameIdx * MAX_DECORATIONS + i;
            // tiny lift against z-fighting
            float renderYOffset = 0.2f;

            // SIGN: tilt around the global Z axis, needs quats
            if (deco->type == DECO_SIGN) {
                // Y first (baseRotY + 180)
                fm_quat_t quatY, quatZ, quatFinal;
                fm_vec3_t axisY = {{0, 1, 0}};
                fm_vec3_t axisZ = {{0, 0, 1}};
                fm_quat_from_axis_angle(&quatY, &axisY, deco->state.sign.baseRotY + 3.14159265f);
                // then global Z (tilt)
                fm_quat_from_axis_angle(&quatZ, &axisZ, deco->state.sign.tilt);
                // global space: Z * Y
                fm_quat_mul(&quatFinal, &quatZ, &quatY);

                t3d_mat4fp_from_srt(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    quatFinal.v,
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
            } else if (deco->type == DECO_BOLT) {
                // pre-collected bolts aren't spawned anymore, this is just a safety check
                if (deco->state.bolt.wasPreCollected) {
                    continue;
                }

                // pulse scale as a cheap glow
                float pulse = sinf(deco->state.bolt.spinAngle * 3.0f) * 0.15f + 1.0f;  // Oscillate 0.85 to 1.15
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX * pulse, deco->scaleY * pulse, deco->scaleZ * pulse},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
            } else if (deco->type == DECO_SLIME || deco->type == DECO_SLIME_LAVA) {
                // slime jiggle: squash/stretch plus shear
                float jigX = deco->state.slime.jiggleX;
                float jigZ = deco->state.slime.jiggleZ;
                float stretchY = deco->state.slime.stretchY;

                // keep volume: Y squash widens X/Z
                float stretchXZ = 1.0f + (1.0f - stretchY) * 0.5f;

                float slimeYOffset = renderYOffset + 1.0f;

                // shake after a merge
                float shakeOffX = 0.0f, shakeOffZ = 0.0f;
                if (deco->state.slime.shakeTimer > 0.0f) {
                    float shakeIntensity = deco->state.slime.shakeTimer * 8.0f * deco->scaleX;
                    shakeOffX = sinf(deco->state.slime.shakeTimer * 60.0f) * shakeIntensity;
                    shakeOffZ = cosf(deco->state.slime.shakeTimer * 45.0f) * shakeIntensity * 0.7f;
                }

                T3DMat4FP* mat = &decoMatFP[matIdx];
                t3d_mat4fp_from_srt_euler(mat,
                    (float[3]){deco->scaleX * stretchXZ, deco->scaleY * stretchY, deco->scaleZ * stretchXZ},
                    (float[3]){0.0f, deco->rotY, 0.0f},
                    (float[3]){deco->posX + shakeOffX, deco->posY + slimeYOffset, deco->posZ + shakeOffZ}
                );

                // Shear by poking the fixed point matrix directly: X += shearX * Y,
                // Z += shearZ * Y, i.e. column 1 (Y input) of rows 0 (X) and 2 (Z).
                // T3DMat4FP is m[row].i[col] (int) / .f[col] (frac), 16.16
                float shearScale = 2.5f;  // Strong shear for wobbly effect
                float shearX = jigX * shearScale;
                float shearZ = jigZ * shearScale;

                int32_t shearX_fp = (int32_t)(shearX * 65536.0f);
                int32_t shearZ_fp = (int32_t)(shearZ * 65536.0f);

                int32_t existingX = ((int32_t)mat->m[0].i[1] << 16) | mat->m[0].f[1];
                int32_t existingZ = ((int32_t)mat->m[2].i[1] << 16) | mat->m[2].f[1];

                existingX += shearX_fp;
                existingZ += shearZ_fp;

                mat->m[0].i[1] = (int16_t)(existingX >> 16);
                mat->m[0].f[1] = (uint16_t)(existingX & 0xFFFF);
                mat->m[2].i[1] = (int16_t)(existingZ >> 16);
                mat->m[2].f[1] = (uint16_t)(existingZ & 0xFFFF);
            } else if (deco->type == DECO_ROUNDBUTTON) {
                // ROUNDBUTTON: base stays put, top moves down when pressed
                float baseY = deco->posY + renderYOffset;  // Base stays fixed
                float topY = deco->posY + renderYOffset - 3.0f - deco->state.button.pressDepth;  // Top starts lower, moves down when pressed

                // separate matrix slots for the two parts
                int matIdxBottom = matIdx;
                int matIdxTop = frameIdx * MAX_DECORATIONS + MAX_DECORATIONS - 3;

                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdxBottom],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, baseY, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdxBottom]);
                t3d_model_draw(decoType->model);
                t3d_matrix_pop(1);

                if (mapRuntime.buttonTopModel) {
                    t3d_mat4fp_from_srt_euler(&decoMatFP[matIdxTop],
                        (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                        (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                        (float[3]){deco->posX, topY, deco->posZ}
                    );
                    t3d_matrix_push(&decoMatFP[matIdxTop]);
                    t3d_model_draw(mapRuntime.buttonTopModel);
                    t3d_matrix_pop(1);
                }
                decoDrawCount += 2;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;  // handled, skip the normal draw path
            } else if (deco->type == DECO_FAN) {
                // FAN: static base, top spins when active
                float baseY = deco->posY + renderYOffset;

                int matIdxBottom = matIdx;
                int matIdxTop = frameIdx * MAX_DECORATIONS + MAX_DECORATIONS - 4;

                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdxBottom],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, baseY, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdxBottom]);
                t3d_model_draw(decoType->model);
                t3d_matrix_pop(1);

                if (mapRuntime.fanTopModel) {
                    float spinRotY = deco->rotY + deco->state.fan.spinAngle;
                    t3d_mat4fp_from_srt_euler(&decoMatFP[matIdxTop],
                        (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                        (float[3]){deco->rotX, spinRotY, deco->rotZ},
                        (float[3]){deco->posX, baseY, deco->posZ}
                    );
                    t3d_matrix_push(&decoMatFP[matIdxTop]);
                    t3d_model_draw(mapRuntime.fanTopModel);
                    t3d_matrix_pop(1);
                }
                decoDrawCount += 2;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;  // handled, skip the normal draw path
            } else if (deco->type == DECO_LASERWALL || deco->type == DECO_LASER) {
                // LASER: full wall when on, just the frame when off
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                if (deco->state.laser.isOn) {
                    t3d_model_draw(decoType->model);
                } else {
                    if (mapRuntime.laserOffModel) {
                        t3d_model_draw(mapRuntime.laserOffModel);
                    }
                }

                t3d_matrix_pop(1);
                decoDrawCount++;
                if ((decoDrawCount & 3) == 0) rspq_flush();
                continue;  // handled, skip the normal draw path
            } else if (deco->type == DECO_CONVEYERLARGE) {
                // CONVEYOR: frame + scrolling belt
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                t3d_model_draw(decoType->model);

                if (mapRuntime.conveyorBeltModel) {
                    conveyor_belt_init_uvs(mapRuntime.conveyorBeltModel);

                    bool isActive = (deco->activationId == 0) || activation_get(deco->activationId);
                    if (isActive) {
                        conveyor_belt_scroll_uvs(conveyor_get_offset());
                    }
                    t3d_model_draw(mapRuntime.conveyorBeltModel);
                }

                t3d_matrix_pop(1);
                decoDrawCount += 2;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;  // handled, skip the normal draw path
            } else if (deco->type == DECO_TOXICPIPE) {
                // TOXICPIPE: pipe + scrolling goo
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                t3d_model_draw(decoType->model);

                if (mapRuntime.toxicPipeRunningModel) {
                    toxic_running_init_uvs(mapRuntime.toxicPipeRunningModel);
                    toxic_running_scroll_uvs(deco->state.toxicPipe.textureOffset);
                    t3d_model_draw(mapRuntime.toxicPipeRunningModel);
                }

                t3d_matrix_pop(1);
                decoDrawCount += 2;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_TOXICRUNNING) {
                // TOXICRUNNING: scrolling texture
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                toxic_running_init_uvs(decoType->model);
                toxic_running_scroll_uvs(deco->state.toxicRunning.textureOffset);
                t3d_model_draw(decoType->model);

                t3d_matrix_pop(1);
                decoDrawCount++;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_LAVAFLOOR) {
                // LAVAFLOOR: scrolling texture
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                lavafloor_init_uvs(decoType->model);
                lavafloor_scroll_uvs(lavafloor_get_offset());
                t3d_model_draw(decoType->model);

                t3d_matrix_pop(1);
                decoDrawCount++;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_LAVAFALLS) {
                // LAVAFALLS: scrolls down
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                lavafalls_init_uvs(decoType->model);
                lavafalls_scroll_uvs(lavafalls_get_offset());
                t3d_model_draw(decoType->model);

                t3d_matrix_pop(1);
                decoDrawCount++;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_FAN2) {
                // FAN2: skinned
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                if (deco->hasOwnSkeleton) {
                    t3d_model_draw_skinned(decoType->model, &deco->skeleton);
                } else {
                    t3d_model_draw(decoType->model);
                }

                t3d_matrix_pop(1);
                decoDrawCount++;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_CHARGEPAD) {
                // CHARGEPAD: faint blue glow when active
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                if (deco->state.chargepad.glowing) {
                    uint8_t blueAmbient[4] = {100, 140, 200, 0xFF};
                    t3d_light_set_ambient(blueAmbient);
                }

                t3d_model_draw(decoType->model);

                if (deco->state.chargepad.glowing) {
                    t3d_light_set_ambient(ambientColor);
                }

                t3d_matrix_pop(1);
                decoDrawCount++;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_JUKEBOX) {
                // JUKEBOX: skinned model + scrolling FX overlay
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                if (deco->hasOwnSkeleton && skeleton_is_valid(&deco->skeleton)) {
                    t3d_model_draw_skinned(decoType->model, &deco->skeleton);
                } else if (decoType->hasSkeleton && skeleton_is_valid(&decoType->skeleton)) {
                    t3d_model_draw_skinned(decoType->model, &decoType->skeleton);
                } else {
                    t3d_model_draw(decoType->model);
                }

                // the FX overlay shares the main skeleton
                if (mapRuntime.jukeboxFxModel) {
                    jukebox_fx_init_uvs(mapRuntime.jukeboxFxModel);
                    jukebox_fx_scroll_uvs(deco->state.jukebox.textureOffset);
                    if (deco->hasOwnSkeleton && skeleton_is_valid(&deco->skeleton)) {
                        t3d_model_draw_skinned(mapRuntime.jukeboxFxModel, &deco->skeleton);
                    } else if (decoType->hasSkeleton && skeleton_is_valid(&decoType->skeleton)) {
                        t3d_model_draw_skinned(mapRuntime.jukeboxFxModel, &decoType->skeleton);
                    } else {
                        t3d_model_draw(mapRuntime.jukeboxFxModel);
                    }
                }

                t3d_matrix_pop(1);
                decoDrawCount += 2;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_MONITORTABLE) {
                // MONITORTABLE: table + scrolling screen
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                t3d_model_draw(decoType->model);

                if (mapRuntime.monitorScreenModel) {
                    monitor_screen_init_uvs(mapRuntime.monitorScreenModel);
                    monitor_screen_scroll_uvs(deco->state.monitorTable.textureOffset);
                    t3d_model_draw(mapRuntime.monitorScreenModel);
                }

                t3d_matrix_pop(1);
                decoDrawCount += 2;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_TURRET) {
                if (deco->state.turret.isDead) continue;

                // TURRET: rotating cannon, static base, projectiles
                float baseY = deco->posY + renderYOffset;
                float cannonY = baseY + TURRET_CANNON_HEIGHT * deco->scaleY;

                int matIdxCannon = matIdx;
                int matIdxBase = frameIdx * MAX_DECORATIONS + MAX_DECORATIONS + 5;  // Slot beyond MAX_DECORATIONS

                // quats so the pitch happens in the cannon's local frame (after yaw)
                T3DQuat quatYaw, quatPitch, quatCombined;
                float axisY[3] = {0.0f, 1.0f, 0.0f};
                float axisX[3] = {1.0f, 0.0f, 0.0f};
                t3d_quat_from_rotation(&quatYaw, axisY, -deco->state.turret.cannonRotY);
                t3d_quat_from_rotation(&quatPitch, axisX, deco->state.turret.cannonRotX);
                t3d_quat_mul(&quatCombined, &quatYaw, &quatPitch);

                t3d_mat4fp_from_srt(&decoMatFP[matIdxCannon],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    quatCombined.v,
                    (float[3]){deco->posX, cannonY, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdxCannon]);

                if (deco->hasOwnSkeleton) {
                    t3d_skeleton_update(&deco->skeleton);
                    t3d_model_draw_skinned(decoType->model, &deco->skeleton);
                } else {
                    t3d_model_draw(decoType->model);
                }
                t3d_matrix_pop(1);

                if (mapRuntime.turretBaseModel) {
                    t3d_mat4fp_from_srt_euler(&decoMatFP[matIdxBase],
                        (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                        (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                        (float[3]){deco->posX, baseY, deco->posZ}
                    );
                    t3d_matrix_push(&decoMatFP[matIdxBase]);
                    t3d_model_draw(mapRuntime.turretBaseModel);
                    t3d_matrix_pop(1);
                }

                // only fired projectiles, not the one held in front of the cannon
                if (mapRuntime.turretRailModel && deco->state.turret.activeProjectiles > 0) {
                    // reset render state before the projectiles
                    t3d_tri_sync();
                    rspq_flush();

                    for (int p = 0; p < TURRET_MAX_PROJECTILES; p++) {
                        if (deco->state.turret.projLife[p] <= 0.0f) continue;

                        // projectile slots live past MAX_DECORATIONS so they don't collide
                        int matIdxProj = frameIdx * MAX_DECORATIONS + MAX_DECORATIONS + 10 + p;

                        // uses the cannon rotation from when it fired
                        float projRotX = deco->state.turret.projRotX[p];
                        float projRotY = deco->state.turret.projRotY[p];

                        T3DQuat projQuatYaw, projQuatPitch, projQuatCombined;
                        float axisY[3] = {0.0f, 1.0f, 0.0f};
                        float axisX[3] = {1.0f, 0.0f, 0.0f};
                        t3d_quat_from_rotation(&projQuatYaw, axisY, -projRotY);
                        t3d_quat_from_rotation(&projQuatPitch, axisX, projRotX);
                        t3d_quat_mul(&projQuatCombined, &projQuatYaw, &projQuatPitch);

                        // own slot, sharing with the cannon flickered. 1.5x so you can see them
                        t3d_mat4fp_from_srt(&decoMatFP[matIdxProj],
                            (float[3]){deco->scaleX * 1.5f, deco->scaleY * 1.5f, deco->scaleZ * 1.5f},
                            projQuatCombined.v,
                            (float[3]){deco->state.turret.projPosX[p], deco->state.turret.projPosY[p], deco->state.turret.projPosZ[p]}
                        );
                        t3d_matrix_push(&decoMatFP[matIdxProj]);
                        t3d_model_draw(mapRuntime.turretRailModel);
                        t3d_matrix_pop(1);
                    }
                }

                // base + cannon + up to 4 projectiles
                decoDrawCount += 2 + deco->state.turret.activeProjectiles;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_DROID_SEC) {
                if (deco->state.droid.isDead) continue;

                // SECURITY DROID: body, then projectiles
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);
                
                if (deco->hasOwnSkeleton && skeleton_is_valid(&deco->skeleton)) {
                    t3d_model_draw_skinned(decoType->model, &deco->skeleton);
                } else {
                    t3d_model_draw(decoType->model);
                }
                t3d_matrix_pop(1);

                if (mapRuntime.pulseTurretProjectileModel && deco->state.droid.activeProjectiles > 0) {
                    t3d_tri_sync();
                    rspq_flush();
                    
                    for (int p = 0; p < DROID_MAX_PROJECTILES; p++) {
                        if (deco->state.droid.projLife[p] <= 0.0f) continue;

                        // projectile slots live past MAX_DECORATIONS so they don't collide
                        int matIdxProj = frameIdx * MAX_DECORATIONS + MAX_DECORATIONS + 20 + p;

                        // grow from 0.2x to 1x over 1.5s
                        float baseScale = 1.0f;
                        float lifeRemaining = deco->state.droid.projLife[p];
                        float lifeElapsed = DROID_BULLET_LIFETIME - lifeRemaining;

                        float growDuration = 1.5f;
                        float growMult = 1.0f;
                        if (lifeElapsed < growDuration) {
                            float growProgress = lifeElapsed / growDuration;
                            growMult = 0.2f + (0.8f * growProgress);
                        }
                        float projScale = baseScale * growMult;

                        t3d_mat4fp_from_srt_euler(&decoMatFP[matIdxProj],
                            (float[3]){projScale, projScale, projScale},
                            (float[3]){0.0f, 0.0f, 0.0f},
                            (float[3]){deco->state.droid.projPosX[p], deco->state.droid.projPosY[p], deco->state.droid.projPosZ[p]}
                        );
                        t3d_matrix_push(&decoMatFP[matIdxProj]);
                        t3d_model_draw(mapRuntime.pulseTurretProjectileModel);
                        t3d_matrix_pop(1);
                    }
                }

                // body + up to 4 projectiles
                decoDrawCount += 1 + deco->state.droid.activeProjectiles;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else if (deco->type == DECO_TURRET_PULSE) {
                if (deco->state.pulseTurret.isDead) continue;

                // PULSE TURRET: rotating cannon, static base, homing projectiles
                float baseY = deco->posY + renderYOffset;
                float cannonY = baseY + PULSE_TURRET_CANNON_HEIGHT * deco->scaleY;

                int matIdxCannon = matIdx;
                int matIdxBase = 110;  // fixed slot past the decorations

                // same quat setup as the sniper turret
                T3DQuat quatYaw, quatPitch, quatCombined;
                float axisY[3] = {0.0f, 1.0f, 0.0f};
                float axisX[3] = {1.0f, 0.0f, 0.0f};
                t3d_quat_from_rotation(&quatYaw, axisY, -deco->state.pulseTurret.cannonRotY);
                t3d_quat_from_rotation(&quatPitch, axisX, deco->state.pulseTurret.cannonRotX);
                t3d_quat_mul(&quatCombined, &quatYaw, &quatPitch);

                t3d_mat4fp_from_srt(&decoMatFP[matIdxCannon],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    quatCombined.v,
                    (float[3]){deco->posX, cannonY, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdxCannon]);

                if (deco->hasOwnSkeleton) {
                    t3d_skeleton_update(&deco->skeleton);
                    t3d_model_draw_skinned(decoType->model, &deco->skeleton);
                } else {
                    t3d_model_draw(decoType->model);
                }
                t3d_matrix_pop(1);

                if (mapRuntime.pulseTurretBaseModel) {
                    t3d_mat4fp_from_srt_euler(&decoMatFP[matIdxBase],
                        (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                        (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                        (float[3]){deco->posX, baseY, deco->posZ}
                    );
                    t3d_matrix_push(&decoMatFP[matIdxBase]);
                    t3d_model_draw(mapRuntime.pulseTurretBaseModel);
                    t3d_matrix_pop(1);
                }

                if (mapRuntime.pulseTurretProjectileModel && deco->state.pulseTurret.activeProjectiles > 0) {
                    t3d_tri_sync();
                    rspq_flush();

                    for (int p = 0; p < PULSE_TURRET_MAX_PROJECTILES; p++) {
                        if (deco->state.pulseTurret.projLife[p] <= 0.0f) continue;

                        // projectile slots live past MAX_DECORATIONS so they don't collide
                        int matIdxProj = frameIdx * MAX_DECORATIONS + MAX_DECORATIONS + 40 + p;

                        // orient along velocity
                        float velX = deco->state.pulseTurret.projVelX[p];
                        float velY = deco->state.pulseTurret.projVelY[p];
                        float velZ = deco->state.pulseTurret.projVelZ[p];
                        float velMag = sqrtf(velX*velX + velY*velY + velZ*velZ);

                        float projRotY = 0.0f;
                        float projRotX = 0.0f;
                        if (velMag > 0.1f) {
                            projRotY = atan2f(-velX, velZ);
                            projRotX = -atan2f(velY, sqrtf(velX*velX + velZ*velZ));
                        }

                        T3DQuat projQuatYaw, projQuatPitch, projQuatCombined;
                        float axisY[3] = {0.0f, 1.0f, 0.0f};
                        float axisX[3] = {1.0f, 0.0f, 0.0f};
                        t3d_quat_from_rotation(&projQuatYaw, axisY, -projRotY);
                        t3d_quat_from_rotation(&projQuatPitch, axisX, projRotX);
                        t3d_quat_mul(&projQuatCombined, &projQuatYaw, &projQuatPitch);

                        // grow over 3s (ease out), pulse, shrink at the end
                        float baseScale = 2.0f;
                        float lifeRemaining = deco->state.pulseTurret.projLife[p];
                        float lifeElapsed = PULSE_TURRET_PROJECTILE_LIFETIME - lifeRemaining;  // Time since fired

                        float growDuration = 3.0f;
                        float growMult = 1.0f;
                        if (lifeElapsed < growDuration) {
                            float growProgress = lifeElapsed / growDuration;
                            growMult = 0.2f + (0.8f * growProgress);
                        }

                        float pulseFreq = 6.0f;  // Pulses per second
                        float pulseAmount = 0.25f;  // +/- 25% scale variation
                        float pulse = 1.0f + sinf(lifeElapsed * pulseFreq * 6.28318f) * pulseAmount;

                        // shrink over the last 2s
                        float shrinkStart = 2.0f;
                        float shrinkMult = 1.0f;
                        if (lifeRemaining < shrinkStart) {
                            shrinkMult = lifeRemaining / shrinkStart;
                            if (shrinkMult < 0.1f) shrinkMult = 0.1f;
                        }
                        float finalScale = baseScale * growMult * pulse * shrinkMult;

                        t3d_mat4fp_from_srt(&decoMatFP[matIdxProj],
                            (float[3]){deco->scaleX * finalScale, deco->scaleY * finalScale, deco->scaleZ * finalScale},
                            projQuatCombined.v,
                            (float[3]){deco->state.pulseTurret.projPosX[p], deco->state.pulseTurret.projPosY[p], deco->state.pulseTurret.projPosZ[p]}
                        );
                        t3d_matrix_push(&decoMatFP[matIdxProj]);
                        t3d_model_draw(mapRuntime.pulseTurretProjectileModel);
                        t3d_matrix_pop(1);
                    }
                }

                // base + cannon + up to 4 projectiles
                decoDrawCount += 2 + deco->state.pulseTurret.activeProjectiles;
                if ((decoDrawCount & 1) == 0) rspq_flush();
                continue;
            } else {
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX, deco->scaleY, deco->scaleZ},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
            }
            t3d_matrix_push(&decoMatFP[matIdx]);

            // vertex-color-only models (slime etc)
            const DecoTypeDef* decoDef = &DECO_TYPES[deco->type];
            if (decoDef->vertexColorsOnly) {
                t3d_tri_sync();
                rdpq_sync_pipe();
                rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
            }

            // per-instance skeleton if there is one, else the shared one. t3d sets the
            // combiner from the model materials, don't override it
            if (!decoType->model) {
                t3d_matrix_pop(1);
                continue;
            }

            if (deco->hasOwnSkeleton && skeleton_is_valid(&deco->skeleton)) {
                if (!skeleton_matrices_valid(&deco->skeleton, "deco_own")) {
                    debugf("[CRASH] Deco %d (type %d) own skeleton corrupted!\n", i, deco->type);
                } else {
                    t3d_model_draw_skinned(decoType->model, &deco->skeleton);
                }
            } else if (decoType->hasSkeleton && skeleton_is_valid(&decoType->skeleton)) {
                if (!skeleton_matrices_valid(&decoType->skeleton, "deco_shared")) {
                    debugf("[CRASH] Deco %d (type %d) shared skeleton corrupted!\n", i, deco->type);
                } else {
                    t3d_model_draw_skinned(decoType->model, &decoType->skeleton);
                }
            } else {
                t3d_model_draw(decoType->model);
            }

            // reset the combiner so the next textured model draws right
            if (decoDef->vertexColorsOnly) {
                t3d_tri_sync();
                rdpq_sync_pipe();
                rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
            }

            t3d_matrix_pop(1);

            // flush every so often so the RDP buffer doesn't overflow
            decoDrawCount++;
            if (deco->hasOwnSkeleton || decoType->hasSkeleton) {
                rspq_flush();
            } else if ((decoDrawCount & 1) == 0) {
                rspq_flush();
            }
        }
    }

    // debug camera: highlight the selected deco
    if (debugFlyMode && !debugPlacementMode && debugHighlightedDecoIndex >= 0) {
        DecoInstance* deco = &mapRuntime.decorations[debugHighlightedDecoIndex];
        if (deco->active && deco->type != DECO_NONE) {
            DecoTypeRuntime* decoType = map_get_deco_type(&mapRuntime, deco->type);
            if (decoType && decoType->model) {
                int matIdx = frameIdx * MAX_DECORATIONS + MAX_DECORATIONS - 2;
                float highlightScale = 1.15f;  // 15% larger for outline effect
                float renderYOffset = 0.2f;
                t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                    (float[3]){deco->scaleX * highlightScale, deco->scaleY * highlightScale, deco->scaleZ * highlightScale},
                    (float[3]){deco->rotX, deco->rotY, deco->rotZ},
                    (float[3]){deco->posX, deco->posY + renderYOffset, deco->posZ}
                );
                t3d_matrix_push(&decoMatFP[matIdx]);

                rdpq_set_mode_standard();
                rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                int pulse = (frameIdx * 40) % 255;
                int pulseColor = 180 + (pulse > 127 ? 255 - pulse : pulse) / 2;
                rdpq_set_prim_color(RGBA32(255, pulseColor, 0, 160));  // Yellow-orange pulse

                if (deco->hasOwnSkeleton && skeleton_is_valid(&deco->skeleton)) {
                    t3d_model_draw_skinned(decoType->model, &deco->skeleton);
                } else if (decoType->hasSkeleton && skeleton_is_valid(&decoType->skeleton)) {
                    t3d_model_draw_skinned(decoType->model, &decoType->skeleton);
                } else {
                    t3d_model_draw(decoType->model);
                }
                t3d_matrix_pop(1);
            }
        }
    }

    // placement preview
    if (debugFlyMode && debugPlacementMode) {
        DecoTypeRuntime* previewType = map_get_deco_type(&mapRuntime, debugDecoType);
        if (previewType && previewType->model) {
            // dedicated slot after all decos
            int matIdx = frameIdx * MAX_DECORATIONS + MAX_DECORATIONS - 1;
            float renderYOffset = 0.2f;
            t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                (float[3]){debugDecoScaleX, debugDecoScaleY, debugDecoScaleZ},
                (float[3]){0.0f, debugDecoRotY, 0.0f},
                (float[3]){debugDecoX, debugDecoY + renderYOffset, debugDecoZ}
            );
            t3d_matrix_push(&decoMatFP[matIdx]);

            // t3d sets the combiner from the model materials, don't override it
            if (previewType->hasSkeleton && skeleton_is_valid(&previewType->skeleton)) {
                t3d_model_draw_skinned(previewType->model, &previewType->skeleton);
            } else {
                t3d_model_draw(previewType->model);
            }
            t3d_matrix_pop(1);
        }
    }

    // patrol point preview
    if (debugFlyMode && patrolPlacementMode) {
        DecoTypeRuntime* patrolType = map_get_deco_type(&mapRuntime, DECO_PATROLPOINT);
        if (patrolType && patrolType->model) {
            int matIdx = frameIdx * MAX_DECORATIONS + MAX_DECORATIONS - 2;
            t3d_mat4fp_from_srt_euler(&decoMatFP[matIdx],
                (float[3]){0.1f, 0.1f, 0.1f},  // Small scale for patrol point
                (float[3]){0.0f, 0.0f, 0.0f},
                (float[3]){debugDecoX, debugDecoY + 0.2f, debugDecoZ}
            );
            t3d_matrix_push(&decoMatFP[matIdx]);
            t3d_model_draw(patrolType->model);
            t3d_matrix_pop(1);
        }
    }

    // Squash/stretch springs: landing squash (< 1) springs back fast, jump
    // stretch (> 1) springs back slower.
    if (!isJumping || isCharging) {
        const float SQUASH_SPRING = 16.0f;    // 2x faster for landing recovery
        const float SQUASH_DAMPING = 8.0f;    // 2x damping
        float targetLandingSquash = 0.0f;
        float springForce = (targetLandingSquash - landingSquash) * SQUASH_SPRING;
        squashVelocity += springForce * DELTA_TIME;
        squashVelocity *= (1.0f - SQUASH_DAMPING * DELTA_TIME);
        landingSquash += squashVelocity * DELTA_TIME;

        if (landingSquash < 0.0f) landingSquash = 0.0f;
        if (landingSquash > 0.95f) landingSquash = 0.95f;

        squashScale = 1.0f - landingSquash - chargeSquash;

        if (squashScale < 0.05f) squashScale = 0.05f;
        if (squashScale > 1.3f) squashScale = 1.3f;
    } else {
        const float STRETCH_SPRING = 8.0f;
        const float STRETCH_DAMPING = 4.0f;
        float targetScale = 1.0f;
        float springForce = (targetScale - squashScale) * STRETCH_SPRING;
        squashVelocity += springForce * DELTA_TIME;
        squashVelocity *= (1.0f - STRETCH_DAMPING * DELTA_TIME);
        squashScale += squashVelocity * DELTA_TIME;

        if (squashScale < 0.05f) squashScale = 0.05f;
        if (squashScale > 1.3f) squashScale = 1.3f;
    }

    t3d_tri_sync();
    rdpq_sync_pipe();

    // flush so the RDP buffer doesn't overflow
    rspq_flush();

    HEAP_CHECK("post_decos");

    g_renderDecoTicks += get_ticks() - decoRenderStart;

    // Player. Blinks while invincible, skipped during transitions while models
    // are being swapped.
    uint32_t playerRenderStart = get_ticks();
    bool shouldRenderPlayer = !skipDecoDrawing &&
                              ((playerInvincibilityTimer <= 0.0f) ||
                               ((playerInvincibilityFlashFrame / INVINCIBILITY_FLASH_RATE) % 2 == 0));

    if (cutsceneFalloffPlaying && cutsceneModelLoaded && cutsceneModel) {
        float csScale = 0.40f;  // Same scale as player
        t3d_mat4fp_from_srt_euler(&roboMatFP[frameIdx],
            (float[3]){csScale, csScale, csScale},
            (float[3]){0.0f, cutsceneFalloffRotY, 0.0f},
            (float[3]){cutsceneFalloffX, cutsceneFalloffY, cutsceneFalloffZ}
        );
        t3d_matrix_push(&roboMatFP[frameIdx]);
        t3d_model_draw_skinned(cutsceneModel, &cutsceneSkel);
        t3d_matrix_pop(1);
        rspq_flush();
    }
    else if (shouldRenderPlayer && torsoModel && !cutscenePlayerHidden) {
        // squash Y, widen X/Z to keep the volume. cheat scale on top
        float baseScale = 0.40f * g_playerScaleCheat;
        float scaleY = baseScale * squashScale;
        float scaleXZ = baseScale * (1.0f + (1.0f - squashScale) * 0.5f);  // Expand as Y squashes

        // hover tilt is world-frame: the model leans toward the tilt direction
        // whatever way it's facing
        float tiltMag = sqrtf(fbHoverTiltX * fbHoverTiltX + fbHoverTiltZ * fbHoverTiltZ);
        if (fbIsHovering && tiltMag > 0.5f) {
            T3DQuat quatYaw, quatPitchWorld, quatRollWorld, quatTemp, quatCombined;
            float axisY[3] = {0.0f, 1.0f, 0.0f};
            float axisX[3] = {1.0f, 0.0f, 0.0f};  // World X axis (pitch axis for leaning toward +Z)
            float axisZ[3] = {0.0f, 0.0f, 1.0f};  // World Z axis (roll axis for leaning toward +X)

            // tiltZ leans toward world +Z (pitch around X). tiltX: negative X is screen
            // right, and a positive Z rotation tips toward -X, hence the negated roll
            float pitchRad = fbHoverTiltZ * (M_PI / 180.0f);   // Lean toward +Z = pitch forward
            float rollRad = -fbHoverTiltX * (M_PI / 180.0f);   // Negative tiltX -> positive roll -> lean screen right
            
            // yaw first, then roll around world Z, then pitch around world X
            t3d_quat_from_rotation(&quatYaw, axisY, playerState.playerAngle);
            t3d_quat_from_rotation(&quatPitchWorld, axisX, pitchRad);
            t3d_quat_from_rotation(&quatRollWorld, axisZ, rollRad);

            // right to left
            t3d_quat_mul(&quatTemp, &quatRollWorld, &quatYaw);        // roll * yaw
            t3d_quat_mul(&quatCombined, &quatPitchWorld, &quatTemp);  // pitch * (roll * yaw)
            
            t3d_mat4fp_from_srt(&roboMatFP[frameIdx],
                (float[3]){scaleXZ, scaleY, scaleXZ},
                quatCombined.v,
                (float[3]){renderCubeX, renderCubeY, renderCubeZ}
            );
        } else {
            t3d_mat4fp_from_srt_euler(&roboMatFP[frameIdx],
                (float[3]){scaleXZ, scaleY, scaleXZ},
                (float[3]){0.0f, playerState.playerAngle, 0.0f},
                (float[3]){renderCubeX, renderCubeY, renderCubeZ}
            );
        }
        
        t3d_matrix_push(&roboMatFP[frameIdx]);
        if (torsoModel && skeleton_is_valid(&torsoSkel)) {
            if (!skeleton_matrices_valid(&torsoSkel, "player")) {
                debugf("[CRASH] Player skeleton matrices corrupted! Skipping draw.\n");
            } else {
                // buff flash: swap in the FX texture
                bool useBuffFx = buffFlashState && buffFxSprite &&
                                 (buffJumpActive || buffGlideActive || buffSpeedTimer > 0.0f);
                sprite_t* savedTexture = NULL;

                if (useBuffFx) {
                    T3DObject* obj = t3d_model_get_object_by_index(torsoModel, 0);
                    if (obj && obj->material && obj->material->textureA.texture) {
                        savedTexture = obj->material->textureA.texture;
                        obj->material->textureA.texture = buffFxSprite;
                    }
                }

                t3d_model_draw_skinned(torsoModel, &torsoSkel);

                if (savedTexture) {
                    T3DObject* obj = t3d_model_get_object_by_index(torsoModel, 0);
                    if (obj && obj->material) {
                        obj->material->textureA.texture = savedTexture;
                    }
                }
            }
        }
        t3d_matrix_pop(1);

        // flush so the RDP buffer doesn't overflow
        rspq_flush();
    }
    g_renderPlayerTicks += get_ticks() - playerRenderStart;

    // Shadow: screen-space rdpq triangles, only while airborne
    uint32_t shadowRenderStart = get_ticks();
    if (shadowSprite && bestGroundY > -9000.0f && !playerState.isGrounded) {
        // interpolated position so it matches what's drawn
        float groundNX, groundNY, groundNZ;
        maploader_get_ground_height_normal(&mapLoader, renderCubeX, renderCubeY, renderCubeZ, &groundNX, &groundNY, &groundNZ);

        // smaller the higher you are
        float heightAboveGround = renderCubeY - bestGroundY;
        float shadowAlpha = fmaxf(0.0f, 1.0f - heightAboveGround / 150.0f);
        if (shadowAlpha > 0.0f) {
            float shadowScale = 6.0f * fmaxf(0.4f, 1.0f - heightAboveGround / 100.0f);
            float shadowY = bestGroundY + 1.0f;  // Slightly above ground

            // project the 4 corners onto the slope plane:
            // y = -(nx * dx + nz * dz) / ny
            float sz = shadowScale;
            T3DVec3 corners[4];
            float offsets[4][2] = {{-sz, -sz}, {sz, -sz}, {-sz, sz}, {sz, sz}};

            for (int c = 0; c < 4; c++) {
                float dx = offsets[c][0];
                float dz = offsets[c][1];
                float dy = 0.0f;
                if (fabsf(groundNY) > 0.01f) {
                    dy = -(groundNX * dx + groundNZ * dz) / groundNY;
                }
                corners[c] = (T3DVec3){{renderCubeX + dx, shadowY + dy, renderCubeZ + dz}};
            }

            T3DVec3 screenPos[4];
            for (int i = 0; i < 4; i++) {
                t3d_viewport_calc_viewspace_pos(&viewport, &screenPos[i], &corners[i]);
            }

            if (!(screenPos[0].v[2] < 0 && screenPos[1].v[2] < 0 && screenPos[2].v[2] < 0 && screenPos[3].v[2] < 0)) {
                // sync t3d before touching rdpq directly
                t3d_tri_sync();
                rdpq_sync_pipe();

                // mode first, then texture
                rdpq_set_mode_standard();
                rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
                rdpq_set_prim_color(RGBA32(0, 0, 0, (int)(shadowAlpha * 180)));
                rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

                rdpq_sprite_upload(TILE0, shadowSprite, NULL);

                // X, Y, S, T, INV_W
                float v0[] = {screenPos[0].v[0], screenPos[0].v[1], 0.0f, 0.0f, 1.0f};
                float v1[] = {screenPos[1].v[0], screenPos[1].v[1], 8.0f, 0.0f, 1.0f};
                float v2[] = {screenPos[2].v[0], screenPos[2].v[1], 0.0f, 8.0f, 1.0f};
                float v3[] = {screenPos[3].v[0], screenPos[3].v[1], 8.0f, 8.0f, 1.0f};

                rdpq_triangle(&TRIFMT_TEX, v0, v1, v2);
                rdpq_triangle(&TRIFMT_TEX, v2, v1, v3);
            }
        }
    }

    // Slime oil trail decals, as 3D quads so they depth test properly
    if (shadowSprite) {
        // unit quad, set up once
        int16_t *pos0 = t3d_vertbuffer_get_pos(decalVerts, 0);
        int16_t *pos1 = t3d_vertbuffer_get_pos(decalVerts, 1);
        int16_t *pos2 = t3d_vertbuffer_get_pos(decalVerts, 2);
        int16_t *pos3 = t3d_vertbuffer_get_pos(decalVerts, 3);
        pos0[0] = -1; pos0[1] = 0; pos0[2] = -1;
        pos1[0] =  1; pos1[1] = 0; pos1[2] = -1;
        pos2[0] = -1; pos2[1] = 0; pos2[2] =  1;
        pos3[0] =  1; pos3[1] = 0; pos3[2] =  1;

        // UV scale found by trial and error for the 8x8 texture.
        // verts: 0=(-1,-1) 1=(+1,-1) 2=(-1,+1) 3=(+1,+1), V goes down
        int16_t uvMax = 8 * 80;
        int16_t *uv0 = t3d_vertbuffer_get_uv(decalVerts, 0);
        int16_t *uv1 = t3d_vertbuffer_get_uv(decalVerts, 1);
        int16_t *uv2 = t3d_vertbuffer_get_uv(decalVerts, 2);
        int16_t *uv3 = t3d_vertbuffer_get_uv(decalVerts, 3);
        uv0[0] = 0;     uv0[1] = uvMax;
        uv1[0] = uvMax; uv1[1] = uvMax;
        uv2[0] = 0;     uv2[1] = 0;
        uv3[0] = uvMax; uv3[1] = 0;

        // tinted by prim color
        *t3d_vertbuffer_get_color(decalVerts, 0) = 0xFFFFFFFF;
        *t3d_vertbuffer_get_color(decalVerts, 1) = 0xFFFFFFFF;
        *t3d_vertbuffer_get_color(decalVerts, 2) = 0xFFFFFFFF;
        *t3d_vertbuffer_get_color(decalVerts, 3) = 0xFFFFFFFF;

        t3d_tri_sync();
        rdpq_sync_pipe();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_zbuf(true, false);  // Z compare but no write
        rdpq_sprite_upload(TILE0, shadowSprite, NULL);
        // no culling, both sides visible
        t3d_state_set_drawflags(T3D_FLAG_DEPTH | T3D_FLAG_TEXTURED);

        for (int i = 0; i < mapRuntime.decoCount; i++) {
            DecoInstance* deco = &mapRuntime.decorations[i];
            if (!deco->active || (deco->type != DECO_SLIME && deco->type != DECO_SLIME_LAVA)) continue;

            for (int d = 0; d < 5; d++) {
                float alpha = deco->state.slime.decalAlpha[d];
                if (alpha <= 0.01f) continue;

                float decalX = deco->state.slime.decalX[d];
                float decalY = deco->state.slime.decalY[d];
                float decalZ = deco->state.slime.decalZ[d];
                float decalScale = deco->state.slime.decalScale;

                // skip if the camera can't see it
                if (maploader_raycast_blocked(&mapLoader,
                    camPos.v[0], camPos.v[1], camPos.v[2],
                    decalX, decalY + 1.0f, decalZ)) {
                    continue;
                }

                // raised a bit against z-fighting
                t3d_mat4fp_from_srt_euler(decalMatFP,
                    (float[3]){decalScale, 1.0f, decalScale},
                    (float[3]){0, 0, 0},
                    (float[3]){decalX, decalY + 3.0f, decalZ}
                );

                // lava slimes orange, regular dark
                if (deco->type == DECO_SLIME_LAVA) {
                    rdpq_set_prim_color(RGBA32(255, 80, 20, (int)(alpha * 220)));  // Lava orange
                } else {
                    rdpq_set_prim_color(RGBA32(20, 20, 20, (int)(alpha * 200)));   // Oil dark
                }

                // re-upload every time, t3d may have trashed TMEM
                rdpq_sprite_upload(TILE0, shadowSprite, NULL);

                t3d_matrix_push(decalMatFP);
                t3d_vert_load(decalVerts, 0, 4);
                // 0-1-3 and 0-3-2
                t3d_tri_draw(0, 1, 3);
                t3d_tri_draw(0, 3, 2);
                t3d_matrix_pop(1);

                // flush so the matrix/verts are consumed before we overwrite them
                rspq_flush();
            }
        }
    }

    // Oil puddle decals, reuses the vertex data and mode from the slime decals
    if (shadowSprite) {
        t3d_tri_sync();
        rdpq_sync_pipe();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_zbuf(true, false);
        rdpq_sprite_upload(TILE0, shadowSprite, NULL);
        t3d_state_set_drawflags(T3D_FLAG_DEPTH | T3D_FLAG_TEXTURED);
        rdpq_set_prim_color(RGBA32(40, 20, 50, 180));

        for (int i = 0; i < mapRuntime.decoCount; i++) {
            DecoInstance* deco = &mapRuntime.decorations[i];
            if (!deco->active || deco->type != DECO_OILPUDDLE) continue;

            // skip if the camera can't see it
            if (maploader_raycast_blocked(&mapLoader,
                camPos.v[0], camPos.v[1], camPos.v[2],
                deco->posX, deco->posY + 1.0f, deco->posZ)) {
                continue;
            }

            float sz = deco->state.oilpuddle.radius;

            // raised a bit against z-fighting
            t3d_mat4fp_from_srt_euler(decalMatFP,
                (float[3]){sz, 1.0f, sz},
                (float[3]){0, 0, 0},
                (float[3]){deco->posX, deco->posY + 3.0f, deco->posZ}
            );

            // re-upload every time, t3d may have trashed TMEM
            rdpq_sprite_upload(TILE0, shadowSprite, NULL);

            t3d_matrix_push(decalMatFP);
            t3d_vert_load(decalVerts, 0, 4);
            t3d_tri_draw(0, 1, 3);
            t3d_tri_draw(0, 3, 2);
            t3d_matrix_pop(1);

            // flush so the matrix/verts are consumed before we overwrite them
            rspq_flush();
        }
    }

    // slime death splats, fading out
    if (shadowSprite) {
        t3d_tri_sync();
        rdpq_sync_pipe();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_zbuf(true, false);
        rdpq_sprite_upload(TILE0, shadowSprite, NULL);
        t3d_state_set_drawflags(T3D_FLAG_DEPTH | T3D_FLAG_TEXTURED);

        for (int i = 0; i < MAX_DEATH_DECALS; i++) {
            DeathDecal* decal = &g_deathDecals[i];
            if (!decal->active) continue;

            // lava slimes orange, regular dark
            uint8_t alpha = (uint8_t)(decal->alpha * 200.0f);
            if (alpha > 200) alpha = 200;
            if (decal->isLava) {
                rdpq_set_prim_color(RGBA32(255, 80, 20, alpha));  // Lava orange
            } else {
                rdpq_set_prim_color(RGBA32(20, 20, 20, alpha));   // Oil dark
            }

            t3d_mat4fp_from_srt_euler(decalMatFP,
                (float[3]){decal->scale, 1.0f, decal->scale},
                (float[3]){0, 0, 0},
                (float[3]){decal->x, decal->y + 3.0f, decal->z}
            );

            rdpq_sprite_upload(TILE0, shadowSprite, NULL);

            t3d_matrix_push(decalMatFP);
            t3d_vert_load(decalVerts, 0, 4);
            t3d_tri_draw(0, 1, 3);
            t3d_tri_draw(0, 3, 2);
            t3d_matrix_pop(1);

            rspq_flush();
        }
    }

    HEAP_CHECK("pre_particles");

    // particles, screen-space quads
    {
        bool hasActiveParticles = false;
        for (int i = 0; i < MAX_PARTICLES; i++) {
            if (g_particles[i].active) {
                hasActiveParticles = true;
                break;
            }
        }

        if (hasActiveParticles) {
            rdpq_sync_pipe();
            rdpq_set_mode_standard();
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_mode_zbuf(true, false);  // Enable depth test (compare), disable depth write

            for (int i = 0; i < MAX_PARTICLES; i++) {
                Particle* p = &g_particles[i];
                if (!p->active) continue;

                T3DVec3 worldPos = {{p->x, p->y, p->z}};
                T3DVec3 screenPos;
                t3d_viewport_calc_viewspace_pos(&viewport, &screenPos, &worldPos);

                if (screenPos.v[2] <= 0) continue;

                float lifeRatio = p->life / p->maxLife;
                uint8_t alpha = (uint8_t)(180.0f * lifeRatio);

                float halfSize = p->size;
                float sx = screenPos.v[0];
                float sy = screenPos.v[1];

                if (sx < -halfSize || sx > 256 + halfSize || sy < -halfSize || sy > 240 + halfSize) continue;

                rdpq_set_prim_color(RGBA32(p->r, p->g, p->b, alpha));

                // quad with depth, screenPos.v[2] is the viewport depth
                float depth = screenPos.v[2];
                float v0[] = {sx - halfSize, sy - halfSize, depth};
                float v1[] = {sx + halfSize, sy - halfSize, depth};
                float v2[] = {sx - halfSize, sy + halfSize, depth};
                float v3[] = {sx + halfSize, sy + halfSize, depth};

                rdpq_triangle(&TRIFMT_ZBUF, v0, v1, v2);
                rdpq_triangle(&TRIFMT_ZBUF, v2, v1, v3);
            }
            rdpq_sync_pipe();  // flush so particle tris don't pile up in the RDP buffer
        }
    }

    // impact stars around the head
    if (g_impactStarsTimer > 0.0f) {
        rdpq_sync_pipe();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

        // fade out over the last 0.5s
        float fadeRatio = g_impactStarsTimer < 0.5f ? (g_impactStarsTimer / 0.5f) : 1.0f;
        uint8_t alpha = (uint8_t)(220.0f * fadeRatio);

        // interpolated position
        for (int i = 0; i < IMPACT_STAR_COUNT; i++) {
            float angle = g_impactStarsAngle + (float)i * (6.28318f / IMPACT_STAR_COUNT);
            float offsetX = cosf(angle) * IMPACT_STAR_RADIUS;
            float offsetZ = sinf(angle) * IMPACT_STAR_RADIUS;

            T3DVec3 starWorld = {{renderCubeX + offsetX, renderCubeY + IMPACT_STAR_HEIGHT, renderCubeZ + offsetZ}};
            T3DVec3 starScreen;
            t3d_viewport_calc_viewspace_pos(&viewport, &starScreen, &starWorld);

            if (starScreen.v[2] <= 0) continue;

            float sx = starScreen.v[0];
            float sy = starScreen.v[1];

            if (sx < -10 || sx > 330 || sy < -10 || sy > 250) continue;

            rdpq_set_prim_color(RGBA32(255, 255, 0, alpha));

            float starSize = 4.0f;
            float innerSize = 1.5f;

            float top[] = {sx, sy - starSize};
            float topL[] = {sx - innerSize, sy};
            float topR[] = {sx + innerSize, sy};
            rdpq_triangle(&TRIFMT_FILL, top, topL, topR);

            float right[] = {sx + starSize, sy};
            float rightT[] = {sx, sy - innerSize};
            float rightB[] = {sx, sy + innerSize};
            rdpq_triangle(&TRIFMT_FILL, right, rightT, rightB);

            float bottom[] = {sx, sy + starSize};
            float bottomL[] = {sx - innerSize, sy};
            float bottomR[] = {sx + innerSize, sy};
            rdpq_triangle(&TRIFMT_FILL, bottom, bottomL, bottomR);

            float left[] = {sx - starSize, sy};
            float leftT[] = {sx, sy - innerSize};
            float leftB[] = {sx, sy + innerSize};
            rdpq_triangle(&TRIFMT_FILL, left, leftT, leftB);
        }
    }

    // Jump arc preview, torso only, drawn in 3D once past the hop threshold
    if (isCharging && jumpChargeTime >= hopThreshold && currentPart == PART_TORSO && arcDotVerts) {
        // flat shaded so the dots stay bright
        t3d_tri_sync();
        rdpq_sync_pipe();
        rdpq_set_mode_standard();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);  // Flat color for bright visibility
        t3d_state_set_drawflags(T3D_FLAG_DEPTH | T3D_FLAG_CULL_BACK);

        // has to match the real jump: combo power, chargepad buff, horizontal scale
        float comboPowerMult = (jumpComboCount == 0) ? JUMP_COMBO_POWER_MULT_1 :
                               (jumpComboCount == 1) ? JUMP_COMBO_POWER_MULT_2 :
                                                       JUMP_COMBO_POWER_MULT_3;
        float predictedVelY = (chargeJumpEarlyBase + jumpChargeTime * chargeJumpEarlyMultiplier) * comboPowerMult;
        if (buffJumpActive) {
            predictedVelY *= 2.0f;
        }

        float aimMag = sqrtf(jumpAimX * jumpAimX + jumpAimY * jumpAimY);
        if (aimMag > 1.0f) aimMag = 1.0f;

        const float HORIZONTAL_SCALE = 0.4f;
        float predictedForward = (3.0f + 2.0f * jumpChargeTime) * FPS_SCALE * aimMag * comboPowerMult;
        float predictedVelX, predictedVelZ;
        if (aimMag > 0.1f) {
            predictedVelX = (jumpAimX / aimMag) * predictedForward * HORIZONTAL_SCALE;
            predictedVelZ = (jumpAimY / aimMag) * predictedForward * HORIZONTAL_SCALE;
        } else {
            predictedVelX = 0.0f;
            predictedVelZ = 0.0f;
        }

        // simulate the trajectory, ground check only every 10 frames (it's expensive)
        float simVelX = predictedVelX;
        float simVelY = predictedVelY;
        float simVelZ = predictedVelZ;
        float simX = cubeX;
        float simY = cubeY;
        float simZ = cubeZ;
        float landX = cubeX, landY = groundLevel, landZ = cubeZ;

        const int maxDots = 6;
        int dotInterval = 4;
        int dotsDrawn = 0;

        for (int frame = 0; frame < 60; frame++) {
            simX += simVelX;
            simY += simVelY;
            simZ += simVelZ;
            simVelY -= GRAVITY;

            if (frame % 10 == 0) {
                float groundY = maploader_get_ground_height(&mapLoader, simX, simY + 50.0f, simZ);
                if (groundY > INVALID_GROUND_Y + 10.0f) {
                    landY = groundY;
                }
            }

            if (simY <= landY + 2.0f) {
                landX = simX;
                landZ = simZ;
                break;
            }

            // arc dots are little cubes, colored by combo step
            if (frame > 2 && frame % dotInterval == 0 && dotsDrawn < maxDots) {
                float dotSize = 3.0f;  // World units
                t3d_mat4fp_from_srt_euler(&arcMatFP[dotsDrawn],
                    (float[3]){dotSize, dotSize, dotSize},
                    (float[3]){0, frame * 2.0f, 0},
                    (float[3]){simX, simY, simZ}
                );
                t3d_matrix_push(&arcMatFP[dotsDrawn]);
                // blue, orange, red for jumps 1/2/3
                color_t arcColor = (jumpComboCount == 0) ? RGBA32(100, 200, 255, 220) :  // Blue
                                   (jumpComboCount == 1) ? RGBA32(255, 165, 50, 220) :   // Orange
                                                           RGBA32(255, 50, 50, 220);     // Red
                rdpq_set_prim_color(arcColor);
                t3d_vert_load(arcDotVerts, 0, 8);
                // 12 tris, CCW
                t3d_tri_draw(3, 2, 6);
                t3d_tri_draw(3, 6, 7);
                t3d_tri_draw(1, 0, 4);
                t3d_tri_draw(1, 4, 5);
                t3d_tri_draw(7, 6, 5);
                t3d_tri_draw(7, 5, 4);
                t3d_tri_draw(0, 1, 2);
                t3d_tri_draw(0, 2, 3);
                t3d_tri_draw(2, 1, 5);
                t3d_tri_draw(2, 5, 6);
                t3d_tri_draw(0, 3, 7);
                t3d_tri_draw(0, 7, 4);
                t3d_matrix_pop(1);
                dotsDrawn++;
            }

            landX = simX;
            landZ = simZ;
        }

        // landing marker
        float dotSize = 5.0f;  // Larger for landing marker
        t3d_mat4fp_from_srt_euler(&arcMatFP[dotsDrawn],
            (float[3]){dotSize, dotSize, dotSize},
            (float[3]){0, 0, 0},
            (float[3]){landX, landY + 3.0f, landZ}
        );
        t3d_matrix_push(&arcMatFP[dotsDrawn]);
        rdpq_set_prim_color(RGBA32(255, 255, 100, 240));  // Yellow
        t3d_vert_load(arcDotVerts, 0, 8);
        t3d_tri_draw(3, 2, 6); t3d_tri_draw(3, 6, 7);
        t3d_tri_draw(1, 0, 4); t3d_tri_draw(1, 4, 5);
        t3d_tri_draw(7, 6, 5); t3d_tri_draw(7, 5, 4);
        t3d_tri_draw(0, 1, 2); t3d_tri_draw(0, 2, 3);
        t3d_tri_draw(2, 1, 5); t3d_tri_draw(2, 5, 6);
        t3d_tri_draw(0, 3, 7); t3d_tri_draw(0, 7, 4);
        t3d_matrix_pop(1);

        t3d_tri_sync();

        // camera lerps toward this
        jumpArcEndX = landX;
    } else {
        jumpArcEndX = cubeX;
    }

    HEAP_CHECK("pre_2d");

    // sync before going 2D
    t3d_tri_sync();
    rdpq_sync_pipe();
    rdpq_set_mode_standard();

    // debug: draw collision tris
    if (debugFlyMode && debugShowCollision) {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

        for (int s = 0; s < mapLoader.count; s++) {
            MapSegment* seg = &mapLoader.segments[s];
            if (!seg->active || !seg->collision) continue;

            CollisionMesh* mesh = seg->collision;
            for (int i = 0; i < mesh->count; i++) {
                CollisionTriangle* t = &mesh->triangles[i];

                // same 90 deg Y rotation and scale as the collision code
                float x0 = -t->z0 * seg->scaleX + seg->posX;
                float y0 = t->y0 * seg->scaleY + seg->posY;
                float z0 = t->x0 * seg->scaleZ + seg->posZ;
                float x1 = -t->z1 * seg->scaleX + seg->posX;
                float y1 = t->y1 * seg->scaleY + seg->posY;
                float z1 = t->x1 * seg->scaleZ + seg->posZ;
                float x2 = -t->z2 * seg->scaleX + seg->posX;
                float y2 = t->y2 * seg->scaleY + seg->posY;
                float z2 = t->x2 * seg->scaleZ + seg->posZ;

                float camX = debugFlyMode ? debugCamX : cubeX;
                float camZ = debugFlyMode ? debugCamZ : cubeZ;
                float centerX = (x0 + x1 + x2) / 3.0f;
                float centerZ = (z0 + z1 + z2) / 3.0f;
                float dist = sqrtf((centerX - camX) * (centerX - camX) + (centerZ - camZ) * (centerZ - camZ));
                if (dist > 300.0f) continue;

                float ux = x1 - x0, uy = y1 - y0, uz = z1 - z0;
                float vx = x2 - x0, vy = y2 - y0, vz = z2 - z0;
                float nx = uy * vz - uz * vy;
                float ny = uz * vx - ux * vz;
                float nz = ux * vy - uy * vx;
                float len = sqrtf(nx*nx + ny*ny + nz*nz);
                if (len > 0.001f) { nx /= len; ny /= len; nz /= len; }

                // green floor, red wall, blue ceiling
                color_t triColor;
                if (ny > 0.3f) {
                    triColor = RGBA32(0, 255, 0, 100);  // Floor/slope - green
                } else if (ny < -0.7f) {
                    triColor = RGBA32(0, 0, 255, 100);  // Ceiling - blue
                } else {
                    triColor = RGBA32(255, 0, 0, 100);  // Wall - red
                }

                T3DVec3 world0 = {{x0, y0, z0}};
                T3DVec3 world1 = {{x1, y1, z1}};
                T3DVec3 world2 = {{x2, y2, z2}};
                T3DVec4 clip0, clip1, clip2;

                t3d_mat4_mul_vec3(&clip0, &viewport.matCamProj, &world0);
                t3d_mat4_mul_vec3(&clip1, &viewport.matCamProj, &world1);
                t3d_mat4_mul_vec3(&clip2, &viewport.matCamProj, &world2);

                if (clip0.v[3] < 0.1f && clip1.v[3] < 0.1f && clip2.v[3] < 0.1f) continue;

                float screenW = 160.0f;  // Half screen width
                float screenH = 120.0f;  // Half screen height

                float sx0 = (clip0.v[3] > 0.1f) ? (screenW + clip0.v[0] / clip0.v[3] * screenW) : -1000;
                float sy0 = (clip0.v[3] > 0.1f) ? (screenH - clip0.v[1] / clip0.v[3] * screenH) : -1000;
                float sx1 = (clip1.v[3] > 0.1f) ? (screenW + clip1.v[0] / clip1.v[3] * screenW) : -1000;
                float sy1 = (clip1.v[3] > 0.1f) ? (screenH - clip1.v[1] / clip1.v[3] * screenH) : -1000;
                float sx2 = (clip2.v[3] > 0.1f) ? (screenW + clip2.v[0] / clip2.v[3] * screenW) : -1000;
                float sy2 = (clip2.v[3] > 0.1f) ? (screenH - clip2.v[1] / clip2.v[3] * screenH) : -1000;

                // crude clipping
                if (sx0 < -500 || sx0 > 820 || sy0 < -500 || sy0 > 740) continue;
                if (sx1 < -500 || sx1 > 820 || sy1 < -500 || sy1 > 740) continue;
                if (sx2 < -500 || sx2 > 820 || sy2 < -500 || sy2 > 740) continue;

                rdpq_set_prim_color(triColor);
                float v0[] = {sx0, sy0};
                float v1[] = {sx1, sy1};
                float v2[] = {sx2, sy2};
                rdpq_triangle(&TRIFMT_FILL, v0, v1, v2);
            }
        }

        // deco collision meshes (transparent blue)
        for (int d = 0; d < mapRuntime.decoCount; d++) {
            DecoInstance* deco = &mapRuntime.decorations[d];
            if (!deco->active || deco->type == DECO_NONE) continue;

            DecoTypeRuntime* decoType = &mapRuntime.decoTypes[deco->type];
            if (!decoType->loaded || !decoType->collision) continue;

            CollisionMesh* mesh = decoType->collision;

            // SIGN gets the same extra rotation as its visual (baseRotY + 180, tilt on Z)
            float signExtraRotY = 0.0f;
            float signTiltZ = 0.0f;
            if (deco->type == DECO_SIGN) {
                signExtraRotY = 3.14159265f;  // +180 deg to match visual
                signTiltZ = deco->state.sign.tilt;
            }
            float cosExtraY = cosf(signExtraRotY);
            float sinExtraY = sinf(signExtraRotY);
            float cosTiltZ = cosf(signTiltZ);
            float sinTiltZ = sinf(signTiltZ);

            for (int i = 0; i < mesh->count; i++) {
                CollisionTriangle* t = &mesh->triangles[i];

                // same 90 deg Y rotation and scale as the collision code
                float lx0 = -t->z0 * deco->scaleX;
                float ly0 = t->y0 * deco->scaleY;
                float lz0 = t->x0 * deco->scaleZ;
                float lx1 = -t->z1 * deco->scaleX;
                float ly1 = t->y1 * deco->scaleY;
                float lz1 = t->x1 * deco->scaleZ;
                float lx2 = -t->z2 * deco->scaleX;
                float ly2 = t->y2 * deco->scaleY;
                float lz2 = t->x2 * deco->scaleZ;

                if (deco->type == DECO_SIGN) {
                    float tx, ty;
                    tx = lx0 * cosTiltZ - ly0 * sinTiltZ; ty = lx0 * sinTiltZ + ly0 * cosTiltZ; lx0 = tx; ly0 = ty;
                    tx = lx1 * cosTiltZ - ly1 * sinTiltZ; ty = lx1 * sinTiltZ + ly1 * cosTiltZ; lx1 = tx; ly1 = ty;
                    tx = lx2 * cosTiltZ - ly2 * sinTiltZ; ty = lx2 * sinTiltZ + ly2 * cosTiltZ; lx2 = tx; ly2 = ty;

                    float tz;
                    tx = lx0 * cosExtraY + lz0 * sinExtraY; tz = -lx0 * sinExtraY + lz0 * cosExtraY; lx0 = tx; lz0 = tz;
                    tx = lx1 * cosExtraY + lz1 * sinExtraY; tz = -lx1 * sinExtraY + lz1 * cosExtraY; lx1 = tx; lz1 = tz;
                    tx = lx2 * cosExtraY + lz2 * sinExtraY; tz = -lx2 * sinExtraY + lz2 * cosExtraY; lx2 = tx; lz2 = tz;
                }

                float x0 = lx0 + deco->posX;
                float y0 = ly0 + deco->posY;
                float z0 = lz0 + deco->posZ;
                float x1 = lx1 + deco->posX;
                float y1 = ly1 + deco->posY;
                float z1 = lz1 + deco->posZ;
                float x2 = lx2 + deco->posX;
                float y2 = ly2 + deco->posY;
                float z2 = lz2 + deco->posZ;

                float camX = debugFlyMode ? debugCamX : cubeX;
                float camZ = debugFlyMode ? debugCamZ : cubeZ;
                float centerX = (x0 + x1 + x2) / 3.0f;
                float centerZ = (z0 + z1 + z2) / 3.0f;
                float dist = sqrtf((centerX - camX) * (centerX - camX) + (centerZ - camZ) * (centerZ - camZ));
                if (dist > 300.0f) continue;

                T3DVec3 world0 = {{x0, y0, z0}};
                T3DVec3 world1 = {{x1, y1, z1}};
                T3DVec3 world2 = {{x2, y2, z2}};
                T3DVec4 clip0, clip1, clip2;

                t3d_mat4_mul_vec3(&clip0, &viewport.matCamProj, &world0);
                t3d_mat4_mul_vec3(&clip1, &viewport.matCamProj, &world1);
                t3d_mat4_mul_vec3(&clip2, &viewport.matCamProj, &world2);

                if (clip0.v[3] < 0.1f && clip1.v[3] < 0.1f && clip2.v[3] < 0.1f) continue;

                float screenW = 160.0f;
                float screenH = 120.0f;

                float sx0 = (clip0.v[3] > 0.1f) ? (screenW + clip0.v[0] / clip0.v[3] * screenW) : -1000;
                float sy0 = (clip0.v[3] > 0.1f) ? (screenH - clip0.v[1] / clip0.v[3] * screenH) : -1000;
                float sx1 = (clip1.v[3] > 0.1f) ? (screenW + clip1.v[0] / clip1.v[3] * screenW) : -1000;
                float sy1 = (clip1.v[3] > 0.1f) ? (screenH - clip1.v[1] / clip1.v[3] * screenH) : -1000;
                float sx2 = (clip2.v[3] > 0.1f) ? (screenW + clip2.v[0] / clip2.v[3] * screenW) : -1000;
                float sy2 = (clip2.v[3] > 0.1f) ? (screenH - clip2.v[1] / clip2.v[3] * screenH) : -1000;

                if (sx0 < -500 || sx0 > 820 || sy0 < -500 || sy0 > 740) continue;
                if (sx1 < -500 || sx1 > 820 || sy1 < -500 || sy1 > 740) continue;
                if (sx2 < -500 || sx2 > 820 || sy2 < -500 || sy2 > 740) continue;

                rdpq_set_prim_color(RGBA32(0, 100, 255, 120));
                float v0[] = {sx0, sy0};
                float v1[] = {sx1, sy1};
                float v2[] = {sx2, sy2};
                rdpq_triangle(&TRIFMT_FILL, v0, v1, v2);
            }
        }
    }

    g_renderShadowTicks += get_ticks() - shadowRenderStart;

    // sync the pipe before going from triangles to 2D text, otherwise the RDP
    // can hang when incompatible commands collide
    rdpq_sync_pipe();
    rdpq_set_mode_standard();

    uint32_t hudStart = get_ticks();
    int activeCount = 0;
    for (int i = 0; i < mapLoader.count; i++) {
        if (mapLoader.segments[i].active) activeCount++;
    }

    if (debugFlyMode) {
        const char* modeStr = debugPlacementMode ? "[PLACE]" : "[CAM]";
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 10, "DEBUG %s", modeStr);
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 22, "Deco: %s", DECO_TYPES[debugDecoType].name);
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 34, "Placed: %d", mapRuntime.decoCount);

        if (debugPlacementMode) {
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 50, "Pos: %.1f %.1f %.1f", debugDecoX, debugDecoY, debugDecoZ);
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 62, "Rot: %.2f", debugDecoRotY);
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 74, "Scale: %.2f %.2f %.2f", debugDecoScaleX, debugDecoScaleY, debugDecoScaleZ);
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 188, "Stick=Move C-U/D=Y C-L/R=Rot");
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 200, "Z+Stick=ScaleXZ Z+C=ScaleY");
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 212, "A=Place B=Camera L/R=Type");
        } else {
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 50, "Cam: %.0f %.0f %.0f", debugCamX, debugCamY, debugCamZ);
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 62, "Collision: %s", debugShowCollision ? "ON" : "OFF");
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 188, "D-Left=Collision");
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 200, "Stick=Move C=Look A/Z=Up/Dn");
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 212, "B=Place D-Right=Del L/R=Type");

            // highlighted deco name, top right
            if (debugHighlightedDecoIndex >= 0) {
                DecoInstance* hlDeco = &mapRuntime.decorations[debugHighlightedDecoIndex];
                if (hlDeco->active && hlDeco->type != DECO_NONE && hlDeco->type < DECO_TYPE_COUNT) {
                    const char* typeName = DECO_TYPES[hlDeco->type].name;
                    rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 180, 10, "SELECT: %s", typeName);
                    rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 180, 22, "Pos: %.0f,%.0f,%.0f", hlDeco->posX, hlDeco->posY, hlDeco->posZ);
                    rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 180, 34, "[D-Right to delete]");
                }
            }
        }
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 10, 224, "D-Up=Exit Debug");
    } else {
        // normal HUD
        // health slides down from the top
        if (healthHudY > HEALTH_HUD_HIDE_Y + 1.0f) {
            // 0 = full health (3), 3 = dead (0)
            int healthIdx = maxPlayerHealth - playerHealth;
            if (healthIdx < 0) healthIdx = 0;
            if (healthIdx > 3) healthIdx = 3;

            sprite_t *healthSprite = healthSprites[healthIdx];
            if (healthSprite) {
                int spriteX = 128 - 32;  // Center the 64x64 sprite on 256px width (32x32 at 2x scale)
                int spriteY = (int)healthHudY;

                // sync tile before the next texture load (SYNC_LOAD warnings otherwise)
                rdpq_sync_tile();
                rdpq_set_mode_standard();
                rdpq_mode_alphacompare(1);

                // blink every 0.1s while flashing
                bool showSprite = true;
                if (healthFlashTimer > 0.0f) {
                    int flashPhase = (int)(healthFlashTimer * 10.0f) % 2;
                    showSprite = (flashPhase == 0);
                }

                if (showSprite) {
                    rdpq_sprite_blit(healthSprite, spriteX, spriteY, &(rdpq_blitparms_t){
                        .scale_x = 2.0f,
                        .scale_y = 2.0f
                    });
                }
            }
        }

        // bolt HUD slides in from the right
        if (screwHudX < SCREW_HUD_HIDE_X - 1.0f) {
            sprite_t *screwSprite = screwSprites[screwAnimFrame];
            if (screwSprite) {
                int spriteX = (int)screwHudX;
                int spriteY = 8;  // Top right, aligned with health bar

                // sync tile before the next texture load (SYNC_LOAD warnings otherwise)
                rdpq_sync_tile();
                rdpq_set_mode_standard();
                rdpq_mode_alphacompare(1);

                rdpq_sprite_blit(screwSprite, spriteX, spriteY, &(rdpq_blitparms_t){
                    .scale_x = 1.5f,
                    .scale_y = 1.5f
                });

                int collected = save_get_total_bolts_collected();
                int total = g_saveLevelInfo.totalBolts;
                rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, spriteX + 48, spriteY + 28, "%d/%d", collected, total);
            }
        }

        // golden screw HUD slides in from the left, under the bolt HUD
        if (goldenHudX > GOLDEN_HUD_HIDE_X + 1.0f) {
            sprite_t *goldenSprite = goldenSprites[goldenAnimFrame];
            if (goldenSprite) {
                int spriteX = (int)goldenHudX;
                int spriteY = (int)GOLDEN_HUD_SHOW_Y;

                rdpq_sync_tile();
                rdpq_set_mode_standard();
                rdpq_mode_alphacompare(1);

                rdpq_sprite_blit(goldenSprite, spriteX, spriteY, &(rdpq_blitparms_t){
                    .scale_x = 2.0f,
                    .scale_y = 2.0f
                });

                // offset for the 2x scale
                int collected = save_get_total_screwg_collected();
                int total = g_saveLevelInfo.totalScrewg;
                rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, spriteX + 48, spriteY + 28, "%d/%d", collected, total);
            }
        }

    }

    // red flash on damage
    if (hitFlashTimer > 0.0f) {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

        uint8_t flashAlpha = (uint8_t)(hitFlashTimer / 0.15f * 100.0f);  // Max 100 alpha
        rdpq_set_prim_color(RGBA32(255, 0, 0, flashAlpha));
        rdpq_fill_rectangle(0, 0, 256, 240);
    }

    // white flash on bolt pickup
    if (boltFlashTimer > 0.0f) {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

        uint8_t flashAlpha = (uint8_t)(boltFlashTimer / 0.1f * 80.0f);  // Max 80 alpha (less intense)
        rdpq_set_prim_color(RGBA32(255, 255, 255, flashAlpha));
        rdpq_fill_rectangle(0, 0, 256, 240);
    }

    // Iris (death/respawn)
    if (irisActive) {
        // The real iris (rdpq_triangle) crashed the RDP on hardware, so this is just an
        // alpha fade now: radius 400 = open (alpha 0), 0 = closed (alpha 255).
        // NaN/inf/denormals or values that overflow s13.2 will also crash, so validate.
        float r = irisRadius;

        if (isnan(r) || isinf(r) || r < 0.0f) {
            r = 0.0f;
        }
        if (r > 400.0f) {
            r = 400.0f;
        }

        int alpha = (int)((1.0f - (r / 400.0f)) * 255.0f);
        if (alpha < 0) alpha = 0;
        if (alpha > 255) alpha = 255;

        if (alpha > 0) {
            rdpq_sync_pipe();
            rdpq_set_mode_standard();
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_set_prim_color(RGBA32(0, 0, 0, (uint8_t)alpha));
            rdpq_fill_rectangle(0, 0, 256, 240);
        }
    }
    // pre-transition overlay (Psyops logo)
    else if (isPreTransitioning) {
        float waitProgress = preTransitionTimer / PRE_TRANSITION_WAIT_TIME;
        if (waitProgress > 1.0f) waitProgress = 1.0f;

        // black fades in during the wait, then stays solid
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        uint8_t bgAlpha = (uint8_t)(waitProgress * 255.0f);
        rdpq_set_prim_color(RGBA32(0, 0, 0, bgAlpha));
        rdpq_fill_rectangle(0, 0, 256, 240);

        float logoStartTime = PRE_TRANSITION_WAIT_TIME + PRE_TRANSITION_THUD_TIME + PRE_TRANSITION_LOGO_DELAY;
        if (preTransitionTimer >= logoStartTime && preTransitionLogo != NULL) {
            // logo fades in over 0.3s
            float logoTime = preTransitionTimer - logoStartTime;
            float logoAlpha = logoTime / 0.3f;
            if (logoAlpha > 1.0f) logoAlpha = 1.0f;

            rdpq_set_mode_standard();
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_set_prim_color(RGBA32(255, 255, 255, (uint8_t)(logoAlpha * 255.0f)));
            rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, 0), (TEX0, 0, PRIM, 0)));

            // 128x128, centered
            int logoW = preTransitionLogo->width;
            int logoH = preTransitionLogo->height;
            int logoX = (256 - logoW) / 2;
            int logoY = (240 - logoH) / 2;
            rdpq_sprite_blit(preTransitionLogo, logoX, logoY, NULL);
        }
    }
    // plain fade for level transitions
    else if (fadeAlpha > 0.0f) {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

        uint8_t alpha = (uint8_t)(fadeAlpha * 255.0f);
        rdpq_set_prim_color(RGBA32(0, 0, 0, alpha));
        rdpq_fill_rectangle(0, 0, 256, 240);
    }

    // countdown sits under the pause menu, only when not fading
    if (!irisActive && fadeAlpha <= 0.0f) {
        countdown_draw();
    }

    // demo "Press Start" overlay
    if (g_demoMode && g_demoOverlayDraw) {
        g_demoOverlayDraw();
    }

    if (isPaused) {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_set_prim_color(RGBA32(0, 0, 0, 160));
        rdpq_fill_rectangle(0, 0, 256, 240);

        if (isInOptionsMenu) {
            option_draw(&optionsMenu);
        } else {
            option_draw(&pauseMenu);
        }
    }

    // dialogue (interact triggers + cutscenes)
    if (scriptRunning || g_cutsceneActive) {
        dialogue_draw(&dialogueBox);
    }

    level_banner_draw(&levelBanner);

    tutorial_draw();

    // celebration overlay
    if (celebratePhase == CELEBRATE_UI_SHOWING || celebratePhase == CELEBRATE_FIREWORKS) {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

        // sparks are 2D: x is the screen offset from center, y is screen Y (inverted)
        int screenCenterX = SCREEN_WIDTH / 2;
        int screenBottomY = SCREEN_HEIGHT - 40;
        for (int i = 0; i < MAX_CELEBRATE_SPARKS; i++) {
            if (celebrateSparks[i].active) {
                int screenX = screenCenterX + (int)(celebrateSparks[i].x - celebrateWorldX);
                int screenY = screenBottomY - (int)(celebrateSparks[i].y - celebrateWorldY);

                if (screenX >= 0 && screenX < SCREEN_WIDTH && screenY >= 0 && screenY < SCREEN_HEIGHT) {
                    float lifeRatio = celebrateSparks[i].life / celebrateSparks[i].maxLife;
                    color_t c = CELEBRATE_COLORS[celebrateSparks[i].colorIdx];
                    c.a = (uint8_t)(lifeRatio * 255.0f);
                    rdpq_set_prim_color(c);
                    rdpq_fill_rectangle(screenX - 1, screenY - 1, screenX + 2, screenY + 2);
                }
            }
        }

        for (int i = 0; i < MAX_CELEBRATE_FIREWORKS; i++) {
            if (celebrateFireworks[i].active && !celebrateFireworks[i].exploded) {
                int screenX = screenCenterX + (int)(celebrateFireworks[i].x - celebrateWorldX);
                int screenY = screenBottomY - (int)(celebrateFireworks[i].y - celebrateWorldY);

                if (screenX >= 0 && screenX < SCREEN_WIDTH && screenY >= 0 && screenY < SCREEN_HEIGHT) {
                    color_t c = CELEBRATE_COLORS[celebrateFireworks[i].colorIdx];
                    rdpq_set_prim_color(c);
                    rdpq_fill_rectangle(screenX - 1, screenY, screenX + 2, screenY + 6);
                }
            }
        }

        if (celebratePhase == CELEBRATE_UI_SHOWING) {
            // sized to fit 256x240
            int boxW = 180, boxH = 140;
            int boxX = (SCREEN_WIDTH - boxW) / 2;
            int boxY = (SCREEN_HEIGHT - boxH) / 2 - 10;

            ui_draw_box(boxX, boxY, boxW, boxH, UI_COLOR_BG, UI_COLOR_BORDER);

            rdpq_set_mode_standard();
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_set_prim_color(UI_COLOR_TEXT);
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 24, boxY + 18, "LEVEL COMPLETE!");

            const char* levelName = get_level_name(currentLevel);
            if (levelName) {
                rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 50, boxY + 35, "%s", levelName);
            }

            int totalBolts = get_level_bolt_count(currentLevel);
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 16, boxY + 55,
                "Bolts: %d / %d", levelBoltsCollected, totalBolts);

            int mins = (int)(levelTime / 60.0f);
            int secs = (int)levelTime % 60;
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 16, boxY + 70,
                "Time:  %d:%02d", mins, secs);

            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 16, boxY + 85,
                "Deaths: %d", levelDeaths);

            // rank box inside the main box
            {
                int rankX = boxX + boxW - 64 - 8;
                int rankY = boxY + 45;
                int rankBoxW = 64;  // Wide enough for sprite borders (minimum 32 = 16+16 for corners)
                int rankBoxH = 64;


                // transparent so the parent box shows through
                ui_draw_box(rankX, rankY, rankBoxW, rankBoxH, RGBA32(0, 0, 0, 0), UI_COLOR_BORDER);

                // lazy load
                if (rankSprite == NULL || rankSpriteChar != celebrateRank) {
                    if (rankSprite != NULL) {
                        sprite_free(rankSprite);
                        rankSprite = NULL;
                    }
                    // wait for the RSP before loading from ROM
                    rspq_wait();
                    switch (celebrateRank) {
                        case 'S': rankSprite = sprite_load("rom:/S_Score.sprite"); break;
                        case 'A': rankSprite = sprite_load("rom:/A_Score.sprite"); break;
                        case 'B': rankSprite = sprite_load("rom:/B_Score.sprite"); break;
                        case 'C': rankSprite = sprite_load("rom:/C_Score.sprite"); break;
                        default:  rankSprite = sprite_load("rom:/D_Score.sprite"); break;
                    }
                    rankSpriteChar = celebrateRank;
                }

                // 16x16 scaled to 48x48, centered
                // sync tile first (SYNC_LOAD warnings otherwise)
                rdpq_sync_tile();
                rdpq_set_mode_standard();
                rdpq_mode_alphacompare(1);
                float rankScale = 3.0f;  // 16x16 * 3 = 48x48
                int spriteX = rankX + (rankBoxW - 48) / 2;
                int spriteY = rankY + (rankBoxH - 48) / 2;
                rdpq_sprite_blit(rankSprite, spriteX, spriteY, &(rdpq_blitparms_t){
                    .scale_x = rankScale,
                    .scale_y = rankScale
                });

                uint8_t bestRankVal = save_get_best_rank(currentLevel);
                char bestRankChar = save_rank_to_char(bestRankVal);
                if (bestRankChar != celebrateRank && bestRankVal > 0) {
                    rdpq_set_prim_color(RGBA32(0x88, 0x88, 0x88, 0xFF));
                    rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, rankX + 8, rankY + rankBoxH + 10, "Best: %c", bestRankChar);
                }

                rdpq_set_prim_color(UI_COLOR_TEXT);
            }

            int bonusMsgY = boxY + boxH - 22;
            if (levelDeaths == 0 && levelBoltsCollected == totalBolts) {
                rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 50, bonusMsgY, "PERFECT RUN!");
            } else if (levelDeaths == 0) {
                rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 55, bonusMsgY, "Deathless!");
            } else if (levelBoltsCollected == totalBolts) {
                rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 35, bonusMsgY, "All Bolts Found!");
            }

            // A = continue, B = menu, under the box
            int buttonY = boxY + boxH + 8;
            if (celebrateBlinkTimer < UI_BLINK_RATE) {
                rdpq_text_printf(NULL, 2, boxX + 20, buttonY, "a");
                rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 35, buttonY + 1, "Continue");

                rdpq_text_printf(NULL, 2, boxX + 110, buttonY, "b");
                rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, boxX + 125, buttonY + 1, "Menu");
            }
        }
    }

    // A prompt near interact triggers
    if (!isPaused && !scriptRunning && !playerIsDead && !playerIsHurt && !playerIsRespawning && !isTransitioning && !debugFlyMode) {
        for (int i = 0; i < mapRuntime.decoCount; i++) {
            DecoInstance* deco = &mapRuntime.decorations[i];
            if (deco->active && deco->type == DECO_INTERACTTRIGGER &&
                deco->state.interactTrigger.playerInRange && !deco->state.interactTrigger.interacting) {
                rdpq_textparms_t parms = {0};
                parms.align = ALIGN_RIGHT;
                parms.valign = VALIGN_BOTTOM;
                // font 2 is the button font
                rdpq_text_printf(&parms, 2, 305, 220, "a");  // 'a' is the A button glyph
                break;
            }
        }
    }

    // 100% completion popup
    if (rewardPopupActive && rewardPopupTimer > 0.0f) {
        int boxWidth = 220;
        int boxHeight = 56;
        int boxX = (SCREEN_WIDTH - boxWidth) / 2;
        int boxY = (SCREEN_HEIGHT - boxHeight) / 2 - 20;  // Slightly above center

        ui_draw_box(boxX, boxY, boxWidth, boxHeight, UI_COLOR_BG, UI_COLOR_BORDER);

        rdpq_sync_pipe();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

        // nudged right for the border sprites
        rdpq_set_prim_color(RGBA32(255, 215, 100, 255));
        const char* title = "100% COMPLETE!";
        int titleLen = 14;
        int titleX = boxX + (boxWidth - titleLen * 8) / 2 + 12;  // +12 offset for border
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, titleX, boxY + 20, "%s", title);

        // nudged right for the border sprites
        rdpq_set_prim_color(UI_COLOR_TEXT);
        const char* subtitle = "Check Main Menu for reward!";
        int subtitleLen = 27;
        int subtitleX = boxX + (boxWidth - subtitleLen * 8) / 2 + 12;  // +12 offset for border
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, subtitleX, boxY + 36, "%s", subtitle);
    }

    debug_menu_draw();

    g_renderHUDTicks += get_ticks() - hudStart;
    g_renderTotalTicks += get_ticks() - renderStart;

    {
        uint32_t frameEndTicks = get_ticks();
        int frameUs = (int)((frameEndTicks - renderStart) * 1000000ULL / TICKS_PER_SECOND);
        perfGraphData[perfGraphHead] = frameUs;
        perfGraphHead = (perfGraphHead + 1) % PERF_GRAPH_WIDTH;
    }

    HEAP_CHECK("pre_perf");

    if (perfGraphEnabled) {
        // T3D leaves FPU exception flags set; without clearing them the float->int
        // casts inside rdpq_text_printf raise "Floating point integer cast overflow"
        fpu_flush_denormals();

        rdpq_sync_pipe();
        rdpq_set_mode_standard();

        struct mallinfo mi = mallinfo();
        int ramUsedKB = mi.uordblks / 1024;
        int ramTotalKB = 4 * 1024;  // 4MB base RAM (8MB with expansion pak)
        int ramFreeKB = ramTotalKB - ramUsedKB;
        if (ramFreeKB < 0) ramFreeKB = 0;

        // integer math only, float printf goes through _Balloc which dies on a
        // corrupted heap
        int cpuUsePctInt = (g_lastFrameUs * 100) / 33333;  // 33333us = 100%
        if (cpuUsePctInt > 999) cpuUsePctInt = 999;
        int cpuFreePctInt = 100 - cpuUsePctInt;
        if (cpuFreePctInt < 0) cpuFreePctInt = 0;

        HEAP_CHECK("pre_printf");

        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 205, 200, "RAM:%4dK/%4dK", ramUsedKB, ramTotalKB);
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 205, 210, "Free:%4dK", ramFreeKB);
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 205, 220, "CPU:%3d%% F:%3d%%", cpuUsePctInt, cpuFreePctInt);

        {
            int graphX = 10;
            int graphY = 180;

            rdpq_sync_pipe();
            rdpq_set_mode_standard();
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_set_prim_color(RGBA32(0, 0, 0, 180));
            rdpq_fill_rectangle(graphX - 2, graphY - PERF_GRAPH_HEIGHT - 12,
                               graphX + PERF_GRAPH_WIDTH + 2, graphY + 2);

            // target line at 33.3ms
            rdpq_sync_pipe();
            rdpq_set_prim_color(RGBA32(0, 255, 0, 128));
            int targetY = graphY - (PERF_GRAPH_TARGET_US * PERF_GRAPH_HEIGHT / 66666);
            rdpq_fill_rectangle(graphX, targetY, graphX + PERF_GRAPH_WIDTH, targetY + 1);

            // batch by color to cut down on RDP commands
            rdpq_sync_pipe();

            rdpq_set_prim_color(RGBA32(0, 200, 0, 255));
            for (int i = 0; i < PERF_GRAPH_WIDTH; i++) {
                int idx = (perfGraphHead + i) % PERF_GRAPH_WIDTH;
                int frameUs = perfGraphData[idx];
                if (frameUs < PERF_GRAPH_TARGET_US) {
                    int barHeight = (frameUs * PERF_GRAPH_HEIGHT) / 66666;
                    if (barHeight > PERF_GRAPH_HEIGHT) barHeight = PERF_GRAPH_HEIGHT;
                    if (barHeight < 1) barHeight = 1;
                    rdpq_fill_rectangle(graphX + i, graphY - barHeight, graphX + i + 1, graphY);
                }
            }

            rdpq_sync_pipe();
            rdpq_set_prim_color(RGBA32(255, 200, 0, 255));
            for (int i = 0; i < PERF_GRAPH_WIDTH; i++) {
                int idx = (perfGraphHead + i) % PERF_GRAPH_WIDTH;
                int frameUs = perfGraphData[idx];
                if (frameUs >= PERF_GRAPH_TARGET_US && frameUs < 50000) {
                    int barHeight = (frameUs * PERF_GRAPH_HEIGHT) / 66666;
                    if (barHeight > PERF_GRAPH_HEIGHT) barHeight = PERF_GRAPH_HEIGHT;
                    if (barHeight < 1) barHeight = 1;
                    rdpq_fill_rectangle(graphX + i, graphY - barHeight, graphX + i + 1, graphY);
                }
            }

            rdpq_sync_pipe();
            rdpq_set_prim_color(RGBA32(255, 0, 0, 255));
            for (int i = 0; i < PERF_GRAPH_WIDTH; i++) {
                int idx = (perfGraphHead + i) % PERF_GRAPH_WIDTH;
                int frameUs = perfGraphData[idx];
                if (frameUs >= 50000) {
                    int barHeight = (frameUs * PERF_GRAPH_HEIGHT) / 66666;
                    if (barHeight > PERF_GRAPH_HEIGHT) barHeight = PERF_GRAPH_HEIGHT;
                    if (barHeight < 1) barHeight = 1;
                    rdpq_fill_rectangle(graphX + i, graphY - barHeight, graphX + i + 1, graphY);
                }
            }

            rdpq_sync_pipe();
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, graphX, graphY - PERF_GRAPH_HEIGHT - 8, "Frame ms");
        }

        // memory graph, bottom right
        {
            int memGraphX = SCREEN_WIDTH - 75;
            int memGraphY = 180;
            int memBarWidth = 60;
            int memBarHeight = 8;

            int heapUsedKB = mi.uordblks / 1024;
            int heapTotalKB = mi.arena / 1024;
            if (heapTotalKB < 1) heapTotalKB = 1;

            // rough stack usage from SP. stack sits at the end of the heap, not at the top
            // of RAM (0x80400000 / 0x80800000 with the expansion pak), so this is approximate
            uint32_t current_sp;
            __asm__ volatile ("move %0, $sp" : "=r"(current_sp));
            uint32_t stack_top = is_memory_expanded() ? 0x80800000 : 0x80400000;
            int stackUsed = 0;
            int stackTotal = 64 * 1024;
            if (current_sp >= 0x80000000 && current_sp < stack_top) {
                stackUsed = (int)(stack_top - current_sp);
                if (stackUsed < 0) stackUsed = 0;
                if (stackUsed > stackTotal) stackUsed = stackTotal;
            }

            int totalUsedKB = heapUsedKB + (stackUsed / 1024);
            int totalAvailKB = is_memory_expanded() ? (8 * 1024) : (4 * 1024);

            rdpq_sync_pipe();
            rdpq_set_mode_standard();
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_set_prim_color(RGBA32(0, 0, 0, 180));
            rdpq_fill_rectangle(memGraphX - 4, memGraphY - 50, memGraphX + memBarWidth + 4, memGraphY + 4);

            #define DRAW_MEM_BAR(label, used, total, yOffset, r, g, b) do { \
                int barY = memGraphY - yOffset; \
                int fillWidth = (used * memBarWidth) / (total > 0 ? total : 1); \
                if (fillWidth > memBarWidth) fillWidth = memBarWidth; \
                rdpq_sync_pipe(); \
                rdpq_set_mode_standard(); \
                rdpq_mode_combiner(RDPQ_COMBINER_FLAT); \
                rdpq_set_prim_color(RGBA32(40, 40, 40, 255)); \
                rdpq_fill_rectangle(memGraphX, barY, memGraphX + memBarWidth, barY + memBarHeight); \
                if (fillWidth > 0) { \
                    rdpq_set_prim_color(RGBA32(r, g, b, 255)); \
                    rdpq_fill_rectangle(memGraphX, barY, memGraphX + fillWidth, barY + memBarHeight); \
                } \
                rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, memGraphX, barY - 2, label); \
            } while(0)

            int heapPct = (heapUsedKB * 100) / heapTotalKB;
            uint8_t heapR = heapPct > 80 ? 255 : (heapPct > 60 ? 255 : 0);
            uint8_t heapG = heapPct > 80 ? 0 : (heapPct > 60 ? 200 : 200);
            DRAW_MEM_BAR("Heap", heapUsedKB, heapTotalKB, 40, heapR, heapG, 0);

            int stackPct = (stackUsed * 100) / stackTotal;
            uint8_t stackR = stackPct > 80 ? 255 : (stackPct > 60 ? 255 : 0);
            uint8_t stackG = stackPct > 80 ? 0 : (stackPct > 60 ? 200 : 200);
            DRAW_MEM_BAR("Stack", stackUsed / 1024, stackTotal / 1024, 25, stackR, stackG, stackG);

            int totalPct = (totalUsedKB * 100) / totalAvailKB;
            uint8_t totalR = totalPct > 80 ? 255 : (totalPct > 60 ? 255 : 100);
            uint8_t totalG = totalPct > 80 ? 0 : (totalPct > 60 ? 200 : 100);
            uint8_t totalB = totalPct > 80 ? 0 : (totalPct > 60 ? 0 : 255);
            DRAW_MEM_BAR("Total", totalUsedKB, totalAvailKB, 10, totalR, totalG, totalB);

            #undef DRAW_MEM_BAR
        }
    }

    // cutscene 2 overlay, full screen
    if (cs2Playing && cs2CurrentSprite) {
        float cs2ScreenW = display_get_width();
        float cs2ScreenH = display_get_height();

        rdpq_sync_pipe();

        rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
        rdpq_fill_rectangle(0, 0, cs2ScreenW, cs2ScreenH);

        rdpq_sync_pipe();
        rdpq_sync_tile();

        // 1.5x, centered
        rdpq_set_mode_standard();
        rdpq_mode_alphacompare(1);
        float cs2Scale = 1.5f;
        float scaledSize = 128 * cs2Scale;
        float spriteX = (cs2ScreenW - scaledSize) / 2.0f;
        float spriteY = (cs2ScreenH - scaledSize) / 2.0f;
        rdpq_sprite_blit(cs2CurrentSprite, spriteX, spriteY, &(rdpq_blitparms_t){
            .scale_x = cs2Scale,
            .scale_y = cs2Scale
        });
    }

    // cutscene 3 overlay, full screen
    if (cs3Playing && cs3CurrentSprite) {
        float cs3ScreenW = display_get_width();
        float cs3ScreenH = display_get_height();

        rdpq_sync_pipe();

        rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
        rdpq_fill_rectangle(0, 0, cs3ScreenW, cs3ScreenH);

        rdpq_sync_pipe();
        rdpq_sync_tile();

        // 1.5x, centered
        rdpq_set_mode_standard();
        rdpq_mode_alphacompare(1);
        float cs3Scale = 1.5f;
        float scaledSize = 128 * cs3Scale;
        float spriteX = (cs3ScreenW - scaledSize) / 2.0f;
        float spriteY = (cs3ScreenH - scaledSize) / 2.0f;
        rdpq_sprite_blit(cs3CurrentSprite, spriteX, spriteY, &(rdpq_blitparms_t){
            .scale_x = cs3Scale,
            .scale_y = cs3Scale
        });
    }

    // cutscene 4 overlay
    if (cs4Playing && cs4CurrentSprite) {
        float cs4ScreenW = display_get_width();
        float cs4ScreenH = display_get_height();

        rdpq_sync_pipe();
        rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
        rdpq_fill_rectangle(0, 0, cs4ScreenW, cs4ScreenH);

        rdpq_sync_pipe();
        rdpq_sync_tile();

        rdpq_set_mode_standard();
        rdpq_mode_alphacompare(1);
        float cs4Scale = 1.5f;
        float scaledSize = 128 * cs4Scale;
        float spriteX = (cs4ScreenW - scaledSize) / 2.0f;
        float spriteY = (cs4ScreenH - scaledSize) / 2.0f;
        rdpq_sprite_blit(cs4CurrentSprite, spriteX, spriteY, &(rdpq_blitparms_t){
            .scale_x = cs4Scale,
            .scale_y = cs4Scale
        });
    }

    // demo iris goes on top of everything
    if (g_demoMode && g_demoIrisDraw) {
        g_demoIrisDraw();
    }

    // full sync before the swap, otherwise display_get() next frame can deadlock
    // waiting on a buffer the RDP is still drawing into
    rdpq_sync_full(NULL, NULL);
    rdpq_detach_show();
}
