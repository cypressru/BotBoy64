#ifndef MAP_DATA_H
#define MAP_DATA_H

#include <libdragon.h>

// Debug logging, compiled out in release (USB serial output stalls)
#ifndef NDEBUG
    #define DECO_DEBUG(...) debugf(__VA_ARGS__)
#else
    #define DECO_DEBUG(...) ((void)0)
#endif
#include <t3d/t3d.h>
#include <t3d/t3dmodel.h>
#include <t3d/t3dskeleton.h>
#include <t3d/t3danim.h>
#include "collision.h"
#include "collision_registry.h"
#include "mapLoader.h"
#include "constants.h"
#include "platform.h"
#include "scenes/demo_scene.h"
#include "save.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

// Sound effects (defined in game.c)
extern wav64_t sfxBoltCollect;
extern wav64_t sfxTurretFire;
extern wav64_t sfxTurretZap;

// Particle spawning (defined in game.c)
extern void game_spawn_splash_particles(float x, float y, float z, int count, uint8_t r, uint8_t g, uint8_t b);
extern void game_spawn_spark_particles(float x, float y, float z, int count);
extern void game_spawn_trail_particles(float x, float y, float z, int count);
extern void game_spawn_death_decal(float x, float y, float z, float scale, bool isLava);

// Defined in game.c; used by checkpoint lighting triggers
extern void game_trigger_lighting_change(uint8_t ambientR, uint8_t ambientG, uint8_t ambientB,
                                          uint8_t directionalR, uint8_t directionalG, uint8_t directionalB);
extern void game_trigger_lighting_change_ex(uint8_t ambientR, uint8_t ambientG, uint8_t ambientB,
                                             uint8_t entityDirectR, uint8_t entityDirectG, uint8_t entityDirectB,
                                             float entityDirX, float entityDirY, float entityDirZ);

// Slime performance profiling counters (defined in game.c)
extern uint32_t g_slimeGroundTicks;
extern uint32_t g_slimeDecoGroundTicks;
extern uint32_t g_slimeWallTicks;
extern uint32_t g_slimeMathTicks;
extern uint32_t g_slimeSpringTicks;
extern int g_slimeUpdateCount;

#define MAX_CHUNK_SEGMENTS 8
#define MAX_DECORATIONS 80
#define MAX_CHUNKS 16
#define DECO_TYPE_COUNT 73
#define MAX_DECO_ANIMS 4
#define MAX_ACTIVATION_IDS 32

// Checkpoint state, defined in game.c
extern bool g_checkpointActive;
extern float g_checkpointX;
extern float g_checkpointY;
extern float g_checkpointZ;

// Activation system: buttons set g_activationState[id], doors etc. read it.
// Same id on a button and a door links them; multiple buttons OR together.

// Defined in game.c
extern bool g_activationState[MAX_ACTIVATION_IDS];

static inline void activation_set(int id, bool state) {
    if (id >= 0 && id < MAX_ACTIVATION_IDS) {
        g_activationState[id] = state;
    }
}

static inline bool activation_get(int id) {
    if (id >= 0 && id < MAX_ACTIVATION_IDS) {
        return g_activationState[id];
    }
    return false;
}

static inline void activation_reset_all(void) {
    for (int i = 0; i < MAX_ACTIVATION_IDS; i++) {
        g_activationState[i] = false;
    }
}

// FPU helpers

// Flush denormals to zero and clear FPU exception state.
// Denormals raise NOTIMPL exceptions on the VR4300.
static inline void fpu_flush_denormals(void) {
    uint32_t fcr31;
    __asm__ volatile("cfc1 %0, $31" : "=r"(fcr31));
    fcr31 |= (1 << 24);     // FS bit: flush denormals to zero
    fcr31 &= ~(0x1F << 7);  // Clear exception enable bits
    fcr31 &= ~(0x3F << 2);  // Clear cause bits
    fcr31 &= ~(1 << 17);    // Clear unimplemented operation cause
    fcr31 &= ~(0x1F << 12); // Clear sticky FLAG bits
    __asm__ volatile("ctc1 %0, $31" : : "r"(fcr31));
}

// True if t3d_skeleton_create() has run and t3d_skeleton_destroy() hasn't
static inline bool skeleton_is_valid(const T3DSkeleton* skel) {
    return skel != NULL &&
           skel->bones != NULL &&
           skel->boneMatricesFP != NULL &&
           skel->skeletonRef != NULL;
}

// Decoration types

typedef enum {
    DECO_BARREL,
    DECO_RAT,
    DECO_BOLT,
    DECO_IBEAM,
    DECO_ROCK,
    DECO_DOORCOLLIDER,
    DECO_PLAYERSPAWN,
    DECO_DAMAGECOLLISION,
    DECO_ELEVATOR,
    DECO_SIGN,
    DECO_TRANSITIONCOLLISION,
    DECO_PATROLPOINT,
    DECO_SLIME,
    DECO_SLIME_LAVA,  // Lava-colored slime variant with orange/red pools
    DECO_OILPUDDLE,
    DECO_COG,
    DECO_SPIKE,
    DECO_ROUNDBUTTON,
    DECO_CONVEYERLARGE,
    DECO_LASERWALL,
    DECO_LASERWALLOFF,
    DECO_FAN,
    DECO_DIALOGUETRIGGER,
    DECO_TOXICPIPE,
    DECO_TOXICRUNNING,
    DECO_CACTUS,
    DECO_INTERACTTRIGGER,
    DECO_JUKEBOX,
    DECO_MONITORTABLE,
    DECO_DISCOBALL,
    DECO_BULLDOZER,
    DECO_LEVEL3_STREAM,
    DECO_LEVEL3_WATERLEVEL,
    DECO_TORSO_PICKUP,
    DECO_HANGING_L,
    DECO_HANGING_S,
    DECO_LASER,  // Alias for LaserWall (used in level files)
    DECO_PAIN_TUBE,  // Invisible damage volume (1 damage on contact)
    DECO_CHARGEPAD,  // Buff-granting platform (2x jump/glide/speed based on body part)
    DECO_TURRET,     // Rotating turret that fires projectiles at player
    DECO_DROID_SEC,  // Security droid enemy (shoots projectiles, 3HP, activates on death)
    DECO_DROID_BULLET,  // Projectile fired by security droid
    DECO_FAN2,  // Second fan type (single model with spinning animation)
    DECO_LAVAFLOOR,  // Lava floor with scrolling texture
    DECO_LAVAFALLS,  // Lava waterfall with scrolling texture
    DECO_GRINDER,    // Rotating grinder (spins like cog, damages player)
    DECO_CUTSCENE_FALLOFF,  // Triggers cutscene where robot falls off cliff losing body parts
    DECO_SINK_PLAT,  // Platform that sinks when player stands on it
    DECO_SPINNER,
    DECO_MOVE_PLAT,  // Platform that moves between start and target positions
    DECO_HOTPIPE,    // Hot pipe - solid collision, damages player unless invincible
    DECO_CHECKPOINT, // Checkpoint - sets new spawn point when touched
    DECO_MOVE_COAL,  // Moving coal platform (same as MOVE_PLAT but different model)
    DECO_LIGHT,      // Point light source with configurable color
    DECO_LIGHT_NOMAP, // Point light that only affects player/decorations, not map geometry
    DECO_LIGHT_TRIGGER, // Trigger zone that changes lighting without setting checkpoint
    DECO_MOVING_ROCK,   // Rock that moves between up to 4 waypoints (for conveyor sequences)
    DECO_FOGCOLOR,      // Trigger zone that changes fog color when player is inside
    DECO_LIGHT_TRIGGER_PERMANENT, // Trigger that permanently changes lighting until another is touched
    DECO_FLOATING_ROCK,   // Floating rock platform that sinks when stood on
    DECO_FLOATING_ROCK2,  // Alternate floating rock platform that sinks when stood on
    DECO_SPIN_ROCK,       // Spinning rock platform that sinks when stood on
    DECO_SPIN_ROCK2,      // Alternate spinning rock platform that sinks when stood on
    DECO_TURRET_PULSE,    // Turret that fires slow homing projectiles that damage on hit
    DECO_LAVA_RIVER,      // Static lava river decoration
    DECO_SCREWG,          // Golden screw - rare collectible tracked separately from regular bolts
    DECO_DAMAGECUBE_LIGHT, // Damage cube that does 1 damage instead of instant death
    DECO_MOVING_LASER,     // Always-on laser wall that does 1 damage (uses custom collision)
    DECO_HIVE_MOVING,      // Platform that moves to target when stood on, returns when player gets off
    DECO_STAGE7,           // Visual-only stage decoration for level 7 (no collision)
    DECO_CS_2,             // Cutscene 2 trigger - plays slideshow cutscene
    DECO_LEVEL_TRANSITION, // Immediate level transition (fade to black, no celebration)
    DECO_CS_3,             // Cutscene 3 trigger - plays ending slideshow, returns to menu
    DECO_NONE,
} DecoType;

struct DecoInstance;
struct MapRuntime;

// Behavior function types
typedef void (*DecoInitFn)(struct DecoInstance* inst, struct MapRuntime* map);
typedef void (*DecoUpdateFn)(struct DecoInstance* inst, struct MapRuntime* map, float deltaTime);
typedef void (*DecoOnPlayerCollideFn)(struct DecoInstance* inst, struct MapRuntime* map, float playerX, float playerY, float playerZ);

// Per-type instance state
typedef union {
    // Rat enemy state
    struct {
        float moveDir;
        float moveTimer;    // Time until direction change
        float attackCooldown;
        bool isAggro;
        float speed;
        float velY;         // Vertical velocity for gravity
        bool isGrounded;
        int currentAnim;    // Animation index (shared skeleton)
        float animTimeOffset; // Random offset to desync animations
        T3DVec3* patrolPoints;
        int patrolPointCount;
        int currentPatrolIndex;
        float pauseTimer;   // Countdown timer for pausing at waypoints
        // Pounce state
        bool isPouncing;
        float pounceTimer;      // Time remaining in pounce
        float pounceVelX;       // Horizontal velocity during pounce
        float pounceVelZ;       // Horizontal velocity during pounce
        float pounceCooldown;   // Cooldown until can pounce again
        // Spawn position (for respawn on fall)
        float spawnX;
        float spawnY;
        float spawnZ;
        float spawnRotY;
    } rat;

    // Bolt state
    struct {
        bool collected;
        bool wasPreCollected;  // True if bolt was already collected (from save) - show grayed out
        float spinAngle;
        int saveIndex;       // Index in save file's bolt bitmask
        int levelId;         // Level this bolt belongs to
    } bolt;

    // Golden screw state (rare collectible)
    struct {
        bool collected;
        float spinAngle;
        int saveIndex;       // Index in save file's golden screw bitmask
        int levelId;         // Level this golden screw belongs to
    } screwG;

    // Barrel state
    struct {
        int health;
        bool destroyed;
    } barrel;

    // Collider state
    struct {
        bool triggered;
    } collider;
    
    struct {
        float elevatorY;
        float targetY;
        float speed;
        float lastDelta;  // Last frame's Y movement for carrying player
        bool moving;
    } elevator;

    // Sink platform state (sinks when player stands on it)
    struct {
        float originalY;
        float currentY;      // Current Y offset from original
        float sinkDepth;     // How far to sink (set from scaleY)
        float sinkSpeed;
        float riseSpeed;
        float lastDelta;     // Last frame's Y movement for carrying player
        bool playerOnPlat;
    } sinkPlat;

    // Moving platform state (moves between start and target positions)
    struct {
        float startX, startY, startZ;
        float targetX, targetY, targetZ;
        float progress;                  // 0.0 = at start, 1.0 = at target
        float speed;                     // Movement speed (units/sec)
        int direction;                   // 1 = moving to target, -1 = moving to start
        float lastDeltaX, lastDeltaY, lastDeltaZ;  // Last frame movement for carrying player
        bool playerOnPlat;
        bool activated;
        float returnDelayTimer;          // Timer before platform returns (for DECO_HIVE_MOVING)
        int lastCheckFrame;              // Last frame player-on-platform was checked (for staggering)
    } movePlat;

    // Transition collision state
    struct {
        int targetLevel;     // Which level to load (0-based index into LEVEL enum)
        int targetSpawn;     // Which PlayerSpawn to use in that level (0 = first, 1 = second, etc.)
        bool triggered;      // Has been triggered this frame
    } transition;

    // Sign state (tilts when player stands on sign part)
    struct {
        float tilt;
        float tiltVel;
        float baseRotY;      // Original Y rotation (pole twist base)
        bool playerOnSign;   // Is player standing on the sign board?
    } sign;

    // Slime enemy state - spring-mass physics for jiggle
    struct {
        float velX;              // Horizontal velocity X (for arc movement)
        float velY;              // Vertical velocity for jumping
        float velZ;              // Horizontal velocity Z (for arc movement)
        bool isGrounded;
        float jumpTimer;
        float moveDir;           // Current movement direction (radians)
        float windupTimer;       // Anticipation windup before jump (0 = not winding up)

        // Spring jiggle state (point mass above slime base)
        float jiggleX;           // Jiggle point X offset from base
        float jiggleZ;           // Jiggle point Z offset from base
        float jiggleVelX;
        float jiggleVelZ;

        // Stretch state (vertical squash/stretch)
        float stretchY;          // Current Y scale factor (1.0 = normal)
        float stretchVelY;

        bool isAggro;
        float attackCooldown;    // Seconds until slime can damage player again

        // Health and splitting
        int health;              // Hits remaining (1 for small, 2 for medium, 3 for large)
        bool pendingSplit;       // Should spawn child slimes this frame?
        float mergeTimer;        // Cooldown before slime can merge (prevents instant re-merge)
        float shakeTimer;        // Shake effect timer (decays to 0)
        bool isDying;
        float deathTimer;        // Timer for death animation (shrink to nothing)
        float invincibleTimer;   // Invincibility after spawning (prevents instant death)

        // Oil trail decals (circular buffer of 5)
        float decalX[5];
        float decalY[5];
        float decalZ[5];
        float decalAlpha[5];     // Decal alpha (fades over time)
        float decalScale;        // Decal scale (based on slime scale)
        int decalHead;           // Next decal slot to write
        int decalCount;          // Number of active decals (0-5)
        // Spawn position (for respawn on fall)
        float spawnX;
        float spawnY;
        float spawnZ;
        float spawnRotY;
    } slime;

    // Oil puddle - slippery hazard
    struct {
        float radius;            // Puddle radius (from scaleX)
    } oilpuddle;

    // Cog - rotating platform player can ride
    struct {
        float rotSpeed;          // Rotation speed (radians per second)
        float prevRotZ;
        float playerDeltaX;      // Movement to apply to player this frame
        float playerDeltaY;
        float playerDeltaZ;
        float lastGroundY;       // Last frame's ground height at player pos
        bool playerOnCog;
        float wallPushX;         // Wall collision push X
        float wallPushZ;         // Wall collision push Z
        bool hitWall;
    } cog;

    // Round button state
    struct {
        bool pressed;
        float pressDepth;        // How far the button top is pushed down (0-1)
        float pressVel;
    } button;

    // Conveyor belt state
    struct {
        float textureOffset;     // Current texture scroll offset (0-1, wraps)
        float speed;             // Belt speed (units per second)
        bool playerOnBelt;
        float pushX, pushZ;      // Direction to push player (based on belt rotation)
    } conveyor;

    // Fan state
    struct {
        float spinAngle;
        bool playerInStream;
    } fan;

    // Fan2 state (single-model fan with same wind behavior)
    struct {
        float spinAngle;
        bool playerInStream;
    } fan2;

    // Dialogue trigger state
    struct {
        int scriptId;            // Which script to run (index into script array)
        float triggerRadius;     // How close player must be to trigger
        bool triggered;          // Has been triggered (prevents re-trigger while active)
        bool onceOnly;
        bool hasTriggered;       // For once-only triggers, tracks if already triggered
    } dialogueTrigger;

    // Interact trigger state (optional dialogue with A button prompt)
    struct {
        int scriptId;
        float triggerRadius;
        float lookAtAngle;       // Direction player should face when interacting (radians)
        bool playerInRange;
        bool interacting;
        float savedPlayerAngle;  // Player's angle before interaction (to restore after)
        bool onceOnly;
        bool hasTriggered;       // For once-only triggers, tracks if already triggered
    } interactTrigger;

    // Toxic pipe state (pipe + liquid with scrolling texture)
    struct {
        float textureOffset;     // Current texture scroll offset (0-1, wraps)
    } toxicPipe;

    // Toxic running state (scrolling texture)
    struct {
        float textureOffset;     // Current texture scroll offset (0-1, wraps)
    } toxicRunning;

    // Lava floor state (scrolling texture)
    struct {
        float textureOffset;     // Current texture scroll offset (0-1, wraps)
    } lavaFloor;

    // Lava falls state (scrolling texture)
    struct {
        float textureOffset;     // Current texture scroll offset (0-1, wraps)
    } lavaFalls;

    // Grinder - rotating like cog (visual only, no player riding)
    struct {
        float rotSpeed;          // Rotation speed (radians per second)
    } grinder;

    // Spinner - spinning decoration
    struct {
        float rotSpeed;          // Rotation speed (radians per second)
    } spinner;

    // Spin rock - sinking platform that also rotates
    struct {
        float originalY;
        float currentY;      // How far down from original (0 = at rest)
        float sinkDepth;     // Maximum sink depth (scaled by scaleY)
        float sinkSpeed;
        float riseSpeed;
        float lastDelta;     // Last frame's Y movement for carrying player
        bool playerOnPlat;
        float rotSpeed;      // Rotation speed (radians per second)
    } spinRock;

    // Jukebox state (animated with scrolling FX texture)
    struct {
        float textureOffset;     // Current texture scroll offset for FX (0-1, wraps)
        bool isPlaying;
        float blendIn;           // Blend factor from idle to animation (0-1)
    } jukebox;

    // Monitor table state (table + monitor with scrolling screen texture)
    struct {
        float textureOffset;     // Current texture scroll offset (0-1, wraps)
    } monitorTable;

    // Disco ball state (descends and rotates when jukebox plays)
    struct {
        float startY;            // Starting Y position (up high)
        float targetY;           // Target Y position (lowered)
        float currentY;          // Current Y offset from original position
        float rotation;
        bool isActive;
        bool isSpinning;         // Has it finished descending and started spinning?
    } discoBall;

    // Bulldozer enemy state (chases player and pushes them)
    struct {
        float velX;
        float velZ;
        float velY;              // Vertical velocity for gravity
        bool isGrounded;
        float moveDir;           // Current movement direction (radians)
        float pushCooldown;      // Cooldown after pushing player
        float damageCooldown;    // Cooldown between damage ticks
        float spawnX;            // Spawn position X (for patrol and respawn)
        float spawnY;            // Spawn position Y (for respawn)
        float spawnZ;            // Spawn position Z (for patrol and respawn)
        float spawnRotY;         // Spawn rotation (for respawn)
        float speed;
        T3DVec3* patrolPoints;
        int patrolPointCount;
        int currentPatrolIndex;
        float pauseTimer;        // Countdown timer for pausing at waypoints
        bool chasingPlayer;      // Currently chasing player (overrides patrol)
        float cliffPauseTimer;   // Pause at cliff edge before reversing
        float reverseTimer;      // Time to reverse away from cliff
    } bulldozer;

    // Torso pickup state (collectible body part)
    struct {
        bool collected;
        float spinAngle;         // Current Y rotation for spinning
        float bobOffset;         // Current bob offset for bouncing
        float bobPhase;          // Phase offset for bob animation
        int demoIndex;           // Which demo to play after collection (tutorial)
    } torsoPickup;

    // Hanging platform state (spinning back and forth)
    struct {
        float spinPhase;         // Current phase in spin cycle (0 to 2*PI)
        float spinSpeed;         // Speed of oscillation (radians per second)
        float spinAmplitude;     // Max spin angle (radians, ~15 degrees = 0.26)
        float baseRotY;          // Original Y rotation to oscillate around
        float prevRotY;          // Previous frame's Y rotation (for delta calc)
        float playerDeltaX;
        float playerDeltaZ;
        bool playerOnPlatform;
    } hanging;

    // Laser wall state
    struct {
        bool isOn;               // Is laser currently active? (true = on, deals damage)
    } laser;

    // Chargepad state (buff-granting platform)
    struct {
        float sparkTimer;        // Timer for spark particle spawning (unused, kept for save compat)
        float cooldownTimer;     // Cooldown after buff is granted (prevents instant re-trigger)
        bool isActive;
        bool glowing;            // Should render with blue glow (active and player has no buff)
    } chargepad;

    // Turret state (sniper-style cannon that locks on and fires)
    struct {
        float cannonRotY;        // Current Y rotation of cannon (tracks player horizontally)
        float cannonRotX;        // Current X rotation of cannon (pitch - tracks player vertically)
        float trackingSpeed;
        bool isActive;
        int health;
        bool isDead;
        int cachedIndex;         // Cached index in decorations array (optimization)
        bool animInitialized;    // Whether initial animation frame has been applied (fixes spawn pose)
        // Sniper lock-on state
        float lockOnTimer;       // Time spent aiming at player (counts up to TURRET_LOCKON_TIME)
        bool lockOnComplete;
        bool zapPlayed;
        bool isFiring;           // Whether turret is in firing sequence (frozen aim)
        float fireTimer;         // Timer for firing sequence (warning -> projectile -> hitscan)
        float shotDelay;         // Countdown after rail fires before hitscan (TURRET_HITSCAN_DELAY)
        bool railFired;          // Whether rail has been fired (waiting for hitscan)
        bool hitPlayer;          // Hitscan result - did we hit the player?
        // Locked aim direction (stored when zap plays, used when firing)
        float lockedAimX;
        float lockedAimY;
        float lockedAimZ;
        float lockedCannonRotX;
        float lockedCannonRotY;
        // Projectile pool (visual only - damage is hitscan)
        float projPosX[4];
        float projPosY[4];
        float projPosZ[4];
        float projVelX[4];
        float projVelY[4];       // Projectile Y velocities (slight gravity)
        float projVelZ[4];
        float projRotX[4];       // Projectile X rotation (pitch at fire time)
        float projRotY[4];       // Projectile Y rotation (yaw at fire time)
        float projLife[4];       // Remaining lifetime (0 = inactive)
        int activeProjectiles;
    } turret;

    // Pulse turret state (slow homing projectiles that damage on hit)
    struct {
        float cannonRotY;
        float cannonRotX;        // Current X rotation of cannon (pitch)
        float trackingSpeed;
        bool isActive;
        int health;
        bool isDead;
        bool animInitialized;    // Whether initial animation frame has been applied (fixes spawn pose)
        float fireCooldown;
        // Projectile pool (actual damage projectiles)
        float projPosX[4];
        float projPosY[4];
        float projPosZ[4];
        float projVelX[4];
        float projVelY[4];
        float projVelZ[4];
        float projLife[4];       // Remaining lifetime (0 = inactive)
        // Lagged target positions (for chasing behavior - aims where player WAS)
        float projTargetX[4];    // Lagged target X (slowly catches up to player)
        float projTargetY[4];
        float projTargetZ[4];
        int activeProjectiles;
    } pulseTurret;

    // Security droid state
    struct {
        int health;              // Current HP (starts at 3)
        bool isAggro;            // Has detected player (combat mode)
        bool isDead;             // Death animation playing
        float shootCooldown;
        float shootAnimTimer;    // Timer for shoot animation (1.25s sec_shoot)
        bool hasFiredProjectile; // Has projectile been spawned this attack cycle?
        float deathTimer;
        int currentAnim;
        float velY;
        bool isGrounded;
        // Spawn position (for respawn on fall)
        float spawnX;
        float spawnY;
        float spawnZ;
        float spawnRotY;
        // Patrol state
        float moveDir;           // Current movement direction (radians)
        float walkSpeed;         // Movement speed (units/sec)
        float idlePauseTimer;    // Countdown for idle pause between patrol legs
        bool isIdling;
        // Cliff detection
        bool cliffAhead;
        float cliffShootCooldown;  // Halved cooldown when cliff-blocked
        // Projectile pool
        float projPosX[4];
        float projPosY[4];
        float projPosZ[4];
        float projVelX[4];
        float projVelY[4];
        float projVelZ[4];
        float projLife[4];       // Remaining lifetime (0 = inactive)
        int activeProjectiles;
    } droid;

    // Droid bullet state
    struct {
        float velX;
        float velY;
        float velZ;
        float lifetime;          // Time before bullet despawns
        int ownerIndex;          // Index of droid that fired this bullet
    } bullet;

    // Cutscene falloff trigger state
    struct {
        float triggerRadius;
        bool triggered;
        bool playing;
        float animTime;
    } cutsceneFalloff;

    // Generic state
    struct {
        int intData[4];
        float floatData[4];
    } generic;

    // Light state (point light with color)
    struct {
        uint8_t colorR, colorG, colorB;
        float radius;
    } light;

    // Checkpoint state (lighting changes when activated)
    struct {
        uint8_t ambientR, ambientG, ambientB;       // Target ambient color (0=no change)
        uint8_t directionalR, directionalG, directionalB;  // Target directional color (0=no change)
    } checkpoint;

    // Light trigger state (changes entity lighting while player is inside)
    // "directional" here means the entity light (player/decos); map lighting is baked.
    struct {
        uint8_t ambientR, ambientG, ambientB;       // Target ambient color (0=no change)
        uint8_t directionalR, directionalG, directionalB;  // Target entity light color (0=no change)
        float lightDirX, lightDirY, lightDirZ;      // Target entity light direction (999=no change)
        bool playerInside;
        // Stored previous lighting to revert to when player exits
        uint8_t prevAmbientR, prevAmbientG, prevAmbientB;
        uint8_t prevDirectionalR, prevDirectionalG, prevDirectionalB;
        float prevLightDirX, prevLightDirY, prevLightDirZ;
        bool hasSavedLighting;
    } lightTrigger;

    // Fog color trigger state (changes fog color while player is inside)
    struct {
        uint8_t fogR, fogG, fogB;
        float fogNear, fogFar;               // Target fog distance range (0,0 = keep level fog range)
        bool playerInside;
        // Stored previous fog to revert to when player exits
        uint8_t prevFogR, prevFogG, prevFogB;
        float prevFogNear, prevFogFar;
        bool hasSavedFog;
        float blendProgress;                 // Current blend (0=prev fog, 1=target fog)
    } fogColor;

    // Permanent light trigger state (changes lighting permanently until another is touched)
    struct {
        uint8_t ambientR, ambientG, ambientB;       // Target ambient color
        uint8_t directionalR, directionalG, directionalB;  // Target entity light color
        float lightDirX, lightDirY, lightDirZ;      // Target entity light direction (999=no change)
        bool hasTriggered;                           // Has this trigger been activated this entry?
    } lightTriggerPermanent;

    // Moving rock state (moves between up to 4 waypoints in a loop)
    struct {
        float waypoints[4][3];       // Up to 4 waypoints (x, y, z for each)
        int waypointCount;           // Number of valid waypoints (2-4)
        int currentTarget;
        float progress;              // 0.0 = at current waypoint, 1.0 = at target
        float speed;                 // Movement speed (units/sec)
        float lastDeltaX, lastDeltaY, lastDeltaZ;  // Last frame movement for carrying player
        bool playerOnPlat;
        bool activated;
        int lastCheckFrame;          // Last frame player-on-platform was checked (for staggering)
    } movingRock;
} DecoState;

// Distance-based AI update rate

typedef enum {
    AI_UPDATE_EVERY_FRAME,   // Close enemies, attacking, or just hit
    AI_UPDATE_HALF,          // Medium distance (every 2 frames)
    AI_UPDATE_QUARTER,       // Far distance (every 4 frames)
    AI_UPDATE_EIGHTH,        // Very far (every 8 frames)
    AI_UPDATE_PAUSED         // Off-screen or extremely far - skip updates
} AIUpdateFrequency;

// Distance thresholds for AI update frequency
#define AI_DIST_CLOSE     450.0f   // Within this: every frame
#define AI_DIST_MEDIUM    900.0f   // Within this: every 2 frames
#define AI_DIST_FAR       1575.0f  // Within this: every 4 frames
#define AI_DIST_VERY_FAR  2250.0f  // Within this: every 8 frames
                                    // Beyond: paused

// Squared distance thresholds (avoid sqrtf for comparisons)
#define AI_DIST_CLOSE_SQ     (AI_DIST_CLOSE * AI_DIST_CLOSE)
#define AI_DIST_MEDIUM_SQ    (AI_DIST_MEDIUM * AI_DIST_MEDIUM)
#define AI_DIST_FAR_SQ       (AI_DIST_FAR * AI_DIST_FAR)
#define AI_DIST_VERY_FAR_SQ  (AI_DIST_VERY_FAR * AI_DIST_VERY_FAR)

// Decoration instance

typedef struct DecoInstance {
    DecoType type;
    float posX, posY, posZ;
    float rotX, rotY, rotZ;
    float scaleX, scaleY, scaleZ;
    bool active;
    bool initialized;
    DecoState state;
    int id;
    int activationId;       // Links to activation system (0 = none)

    AIUpdateFrequency aiUpdateFreq;
    bool forceUpdate;                // Force update next frame (damage, alert, etc.)

    // Per-instance animation (for enemies that need independent animations)
    bool hasOwnSkeleton;
    T3DSkeleton skeleton;
    T3DAnim anims[MAX_DECO_ANIMS];
    int animCount;
} DecoInstance;

// Per-type info

typedef struct {
    const char* modelPath;
    const char* collisionPath;  // Optional: custom collision file path (NULL = derive from modelPath)
    const char* name;
    DecoInitFn initFn;
    DecoUpdateFn updateFn;
    DecoOnPlayerCollideFn onPlayerCollideFn;
    bool vertexColorsOnly;  // True if model uses ONLY vertex colors (no textures)
    float collisionScale;   // Multiplier for collision radius (0 = use default 1.0)
} DecoTypeDef;

// Decoration type runtime data (shared skeleton/anim for all instances)
typedef struct {
    T3DModel* model;
    CollisionMesh* collision;
    bool loaded;
    bool hasSkeleton;
    T3DSkeleton skeleton;
    T3DSkeleton skeletonIdle;   // For blending (stores idle pose)
    T3DAnim anims[MAX_DECO_ANIMS];
    int animCount;
    int currentAnim;
    // Cached AABB for collision mesh (avoids rebuilding every frame)
    float aabbMinX, aabbMinY, aabbMinZ;
    float aabbMaxX, aabbMaxY, aabbMaxZ;
    bool aabbCached;
} DecoTypeRuntime;

// Behavior function declarations

static void rat_init(DecoInstance* inst, struct MapRuntime* map);
static void rat_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void rat_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Player spawn point - snaps to ground on init so player never hovers
static void playerspawn_init(DecoInstance* inst, struct MapRuntime* map);

static void bolt_init(DecoInstance* inst, struct MapRuntime* map);
static void bolt_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void bolt_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Golden screw behavior (rare collectible)
static void screwg_init(DecoInstance* inst, struct MapRuntime* map);
static void screwg_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void screwg_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

static void damagecollision_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);
static void damagecube_light_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);
static void movinglaser_init(DecoInstance* inst, struct MapRuntime* map);
static void movinglaser_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void movinglaser_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Pain tube behavior (invisible damage volume, 1 damage)
static void paintube_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Chargepad behavior (grants buffs based on body part)
static void chargepad_init(DecoInstance* inst, struct MapRuntime* map);
static void chargepad_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void chargepad_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Turret behavior (rotating cannon that fires projectiles at player)
static void turret_init(DecoInstance* inst, struct MapRuntime* map);
static void turret_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void turret_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);
static inline bool turret_check_projectile_collision(DecoInstance* inst, float px, float py, float pz, float playerRadius, float playerHeight);

// Pulse turret behavior (slow homing projectiles that damage on hit)
static void turret_pulse_init(DecoInstance* inst, struct MapRuntime* map);
static void turret_pulse_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void turret_pulse_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);
static inline bool turret_pulse_check_projectile_collision(DecoInstance* inst, float px, float py, float pz, float playerRadius, float playerHeight);

// Security droid behavior (shooting enemy with 3HP, activates on death)
static void droid_sec_init(DecoInstance* inst, struct MapRuntime* map);
static void droid_sec_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void droid_sec_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Droid bullet behavior (projectile fired by security droid)
static void droid_bullet_init(DecoInstance* inst, struct MapRuntime* map);
static void droid_bullet_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void droid_bullet_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

static void elevator_init(DecoInstance* inst, struct MapRuntime* map);
static void elevator_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

static void transition_init(DecoInstance* inst, struct MapRuntime* map);
static void transition_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Immediate level transition behavior (fade to black, no celebration)
static void level_transition_init(DecoInstance* inst, struct MapRuntime* map);
static void level_transition_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Sign behavior (tilts when player stands on sign board)
static void sign_init(DecoInstance* inst, struct MapRuntime* map);
static void sign_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Hanging platform behavior (pendulum swing)
static void hanging_init(DecoInstance* inst, struct MapRuntime* map);
static void hanging_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Slime behavior (jumping enemy with spring physics jiggle)
static void slime_init(DecoInstance* inst, struct MapRuntime* map);
static void slime_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void slime_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Oil puddle behavior (slippery hazard)
static void oilpuddle_init(DecoInstance* inst, struct MapRuntime* map);
static void oilpuddle_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Cog behavior (rotating platform player can ride)
static void cog_init(DecoInstance* inst, struct MapRuntime* map);
static void cog_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Round button behavior (pressable button that activates linked objects)
static void roundbutton_init(DecoInstance* inst, struct MapRuntime* map);
static void roundbutton_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Conveyor belt behavior (pushes player when activated)
static void conveyor_init(DecoInstance* inst, struct MapRuntime* map);
static void conveyor_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Laser wall behavior (damages player, can be deactivated)
static void laserwall_init(DecoInstance* inst, struct MapRuntime* map);
static void laserwall_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void laserwall_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Fan behavior (blows player up when activated)
static void fan_init(DecoInstance* inst, struct MapRuntime* map);
static void fan_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Fan2 behavior (single model fan with wind)
static void fan2_init(DecoInstance* inst, struct MapRuntime* map);
static void fan2_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

static void dialoguetrigger_init(DecoInstance* inst, struct MapRuntime* map);
static void dialoguetrigger_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Interact trigger behavior (optional dialogue with A button prompt)
static void interacttrigger_init(DecoInstance* inst, struct MapRuntime* map);
static void interacttrigger_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Toxic pipe behavior (pipe + liquid with scrolling texture)
static void toxicpipe_init(DecoInstance* inst, struct MapRuntime* map);
static void toxicpipe_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Toxic running behavior (scrolling texture)
static void toxicrunning_init(DecoInstance* inst, struct MapRuntime* map);
static void toxicrunning_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Lava floor behavior (scrolling texture)
static void lavafloor_init(DecoInstance* inst, struct MapRuntime* map);
static void lavafloor_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Lava falls behavior (scrolling texture)
static void lavafalls_init(DecoInstance* inst, struct MapRuntime* map);
static void lavafalls_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Level 3 stream behavior (scrolling poison water)
static void lvl3stream_init(DecoInstance* inst, struct MapRuntime* map);
static void lvl3stream_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void lvl3stream_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Grinder behavior (rotating like cog)
static void grinder_init(DecoInstance* inst, struct MapRuntime* map);
static void grinder_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void grinder_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Cutscene falloff behavior (triggers cutscene where robot falls off cliff)
static void cutscene_falloff_init(DecoInstance* inst, struct MapRuntime* map);
static void cutscene_falloff_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Sink platform behavior (sinks when player stands on it)
static void sinkplat_init(DecoInstance* inst, struct MapRuntime* map);
static void sinkplat_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Spinner behavior (spinning decoration)
static void spinner_init(DecoInstance* inst, struct MapRuntime* map);
static void spinner_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Spin rock behavior (sinking platform that also rotates)
static void spinrock_init(DecoInstance* inst, struct MapRuntime* map);
static void spinrock_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Moving platform behavior (moves between start and target positions)
static void moveplat_init(DecoInstance* inst, struct MapRuntime* map);
static void moveplat_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Hive moving platform behavior (moves to target when player on, returns when off)
static void hivemoving_init(DecoInstance* inst, struct MapRuntime* map);
static void hivemoving_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Cutscene 2 trigger (slideshow cutscene)
static void cs2_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Cutscene 3 trigger (ending slideshow, returns to menu)
static void cs3_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Moving rock behavior (moves between up to 4 waypoints)
static void movingrock_init(DecoInstance* inst, struct MapRuntime* map);
static void movingrock_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Hot pipe behavior (solid collision, damages player unless invincible)
static void hotpipe_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void hotpipe_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Checkpoint behavior (sets new spawn point when touched)
static void checkpoint_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Light change trigger behavior (changes lighting while player is inside)
static void lighttrigger_init(DecoInstance* inst, struct MapRuntime* map);
static void lighttrigger_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Fog color trigger behavior (changes fog color while player is inside)
static void fogcolor_init(DecoInstance* inst, struct MapRuntime* map);
static void fogcolor_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Permanent light trigger behavior (changes lighting permanently until another is touched)
static void lighttrigger_permanent_init(DecoInstance* inst, struct MapRuntime* map);
static void lighttrigger_permanent_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Light behavior (point light with configurable color)
static void light_init(DecoInstance* inst, struct MapRuntime* map);

// Jukebox behavior (animated with scrolling FX texture)
static void jukebox_init(DecoInstance* inst, struct MapRuntime* map);
static void jukebox_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Monitor table behavior (table + monitor with scrolling screen texture)
static void monitortable_init(DecoInstance* inst, struct MapRuntime* map);
static void monitortable_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Disco ball behavior (descends and rotates when jukebox plays)
static void discoball_init(DecoInstance* inst, struct MapRuntime* map);
static void discoball_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);

// Bulldozer behavior (chases player and pushes them)
static void bulldozer_init(DecoInstance* inst, struct MapRuntime* map);
static void bulldozer_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void bulldozer_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Torso pickup behavior (collectible body part with spinning/bouncing)
static void torsopickup_init(DecoInstance* inst, struct MapRuntime* map);
static void torsopickup_update(DecoInstance* inst, struct MapRuntime* map, float deltaTime);
static void torsopickup_on_player_collide(DecoInstance* inst, struct MapRuntime* map, float px, float py, float pz);

// Decoration type definitions

static const DecoTypeDef DECO_TYPES[DECO_TYPE_COUNT] = {
    // DECO_BARREL
    {
        .modelPath = "rom:/barrel.t3dm",
        .name = "Barrel",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_RAT
    {
        .modelPath = "rom:/rat.t3dm",
        .collisionPath = "rom:/rat.col",
        .name = "Rat",
        .initFn = rat_init,
        .updateFn = rat_update,
        .onPlayerCollideFn = rat_on_player_collide,
    },
    // DECO_BOLT
    {
        .modelPath = "rom:/Screw.t3dm",
        .name = "Bolt",
        .initFn = bolt_init,
        .updateFn = bolt_update,
        .onPlayerCollideFn = bolt_on_player_collide,
        .collisionScale = BOLT_COLLISION_SCALE,
    },
    // DECO_IBEAM
    {
        .modelPath = "rom:/Ibeam.t3dm",
        .name = "IBeam",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_ROCK
    {
        .modelPath = "rom:/Rock.t3dm",
        .name = "Rock",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_DOORCOLLIDER
    {
        .modelPath = NULL,
        .name = "Door Collider",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_PLAYERSPAWN
    {
        .modelPath = "rom:/BlueCube.t3dm",
        .name = "Player Spawn",
        .initFn = playerspawn_init,  // Snaps to ground so player never hovers
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_DAMAGECOLLISION
    {
        .modelPath = "rom:/DECO_DAMAGECOLLISION.t3dm",
        .name = "Damage Collision",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = damagecollision_on_player_collide,
    },
    // DECO_ELEVATOR
    {
        .modelPath = "rom:/Elevator.t3dm",
        .name = "Elevator",
        .initFn = elevator_init,
        .updateFn = elevator_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_SIGN
    {
        .modelPath = "rom:/Sign.t3dm",
        .name = "Sign",
        .initFn = sign_init,
        .updateFn = sign_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_TRANSITIONCOLLISION
    {
        .modelPath = "rom:/TransitionCollision.t3dm",
        .name = "Transition Collision",
        .initFn = transition_init,
        .updateFn = NULL,
        .onPlayerCollideFn = transition_on_player_collide,
    },
    // DECO_PATROLPOINT
    {
        .modelPath = "rom:/PatrolPoint.t3dm",
        .name = "Patrol Point",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_SLIME
    {
        .modelPath = "rom:/slime.t3dm",
        .name = "Slime",
        .initFn = slime_init,
        .updateFn = slime_update,
        .onPlayerCollideFn = slime_on_player_collide,
        .vertexColorsOnly = true,  // Use pure vertex colors (no material tint)
    },
    // DECO_SLIME_LAVA - lava-colored slime variant with scrolling lava texture
    {
        .modelPath = "rom:/Slime_Lava.t3dm",
        .name = "Lava Slime",
        .initFn = slime_init,
        .updateFn = slime_update,
        .onPlayerCollideFn = slime_on_player_collide,
        // vertexColorsOnly left false so the lava texture shows and scrolls
    },
    // DECO_OILPUDDLE - rendered as decal, no model
    {
        .modelPath = NULL,
        .name = "Oil Puddle",
        .initFn = oilpuddle_init,
        .updateFn = oilpuddle_update,
        .onPlayerCollideFn = NULL,  // Collision checked in update
    },
    // DECO_COG - rotating gear platform player can ride
    {
        .modelPath = "rom:/cog.t3dm",
        .collisionPath = "rom:/cog.col",
        .name = "Cog",
        .initFn = cog_init,
        .updateFn = cog_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_SPIKE - damaging spike hazard
    {
        .modelPath = "rom:/spike.t3dm",
        .name = "Spike",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_ROUNDBUTTON - pressable button (renders both top and bottom models)
    {
        .modelPath = "rom:/RoundButtonBottom.t3dm",
        .collisionPath = "rom:/RoundButtonBottom.col",
        .name = "RoundButton",
        .initFn = roundbutton_init,
        .updateFn = roundbutton_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_CONVEYERLARGE - conveyor belt (pushes player when activated)
    // Frame model is the base, belt is loaded separately for texture scrolling
    {
        .modelPath = "rom:/ConveyerLargeFrame.t3dm",
        .name = "ConveyerLarge",
        .initFn = conveyor_init,
        .updateFn = conveyor_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_LASERWALL - laser wall (on by default, can be deactivated)
    {
        .modelPath = "rom:/LaserWall.t3dm",
        .collisionPath = "rom:/LaserWall.col",
        .name = "LaserWall",
        .initFn = laserwall_init,
        .updateFn = laserwall_update,
        .onPlayerCollideFn = laserwall_collide,
    },
    // DECO_LASERWALLOFF - laser wall off state (no collision, just visual)
    {
        .modelPath = "rom:/LaserWallOff.t3dm",
        .name = "LaserWallOff",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_FAN - fan that blows player up (two parts: bottom static, top rotates)
    {
        .modelPath = "rom:/FanBottom.t3dm",
        .name = "Fan",
        .initFn = fan_init,
        .updateFn = fan_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_DIALOGUETRIGGER - invisible trigger zone for dialogue/menu scripts
    {
        .modelPath = NULL,  // Invisible - no model
        .name = "DialogueTrigger",
        .initFn = dialoguetrigger_init,
        .updateFn = dialoguetrigger_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_TOXICPIPE - toxic pipe with liquid (liquid has scrolling texture)
    // Pipe is base model, liquid is loaded separately for texture scrolling
    {
        .modelPath = "rom:/Toxic_Level2_Pipe.t3dm",
        .name = "ToxicPipe",
        .initFn = toxicpipe_init,
        .updateFn = toxicpipe_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_TOXICRUNNING - toxic goo running (scrolling texture)
    {
        .modelPath = "rom:/Toxic_Level2_Running.t3dm",
        .name = "ToxicRunning",
        .initFn = toxicrunning_init,
        .updateFn = toxicrunning_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_CACTUS - static cactus decoration
    {
        .modelPath = "rom:/Cactus.t3dm",
        .name = "Cactus",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_INTERACTTRIGGER - optional dialogue trigger (requires A button press)
    {
        .modelPath = NULL,
        .name = "InteractTrigger",
        .initFn = interacttrigger_init,
        .updateFn = interacttrigger_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_JUKEBOX - animated jukebox with scrolling FX texture
    {
        .modelPath = "rom:/JukeBox.t3dm",
        .name = "JukeBox",
        .initFn = jukebox_init,
        .updateFn = jukebox_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_MONITORTABLE - table with monitor that has scrolling screen texture
    // Table is base model, monitor screen is loaded separately for texture scrolling
    {
        .modelPath = "rom:/Table.t3dm",
        .name = "MonitorTable",
        .initFn = monitortable_init,
        .updateFn = monitortable_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_DISCOBALL - disco ball that descends and rotates when jukebox plays
    {
        .modelPath = "rom:/discoball.t3dm",
        .name = "DiscoBall",
        .initFn = discoball_init,
        .updateFn = discoball_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_BULLDOZER - enemy that chases and pushes player
    {
        .modelPath = "rom:/Bulldozer.t3dm",
        .name = "Bulldozer",
        .initFn = bulldozer_init,
        .updateFn = bulldozer_update,
        .onPlayerCollideFn = bulldozer_on_player_collide,
    },
    // DECO_LEVEL3_STREAM - poison stream/waterfall for level 3 (always visible, damages player)
    {
        .modelPath = "rom:/DECO_LVL3_STREAM.t3dm",
        .name = "Level3 Stream",
        .initFn = lvl3stream_init,
        .updateFn = lvl3stream_update,
        .onPlayerCollideFn = lvl3stream_on_player_collide,
    },
    // DECO_LEVEL3_WATERLEVEL - water level plane for level 3 (rendered at origin, no culling)
    {
        .modelPath = "rom:/level3_water_level.t3dm",
        .name = "Level3 Water Level",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_TORSO_PICKUP - collectible torso body part (spinning/bobbing like bolt)
    // Uses shared torsoModel from game.c (already loaded for player)
    // modelPath is NULL - model is set manually in torsopickup_init
    {
        .modelPath = NULL,
        .name = "Torso Pickup",
        .initFn = torsopickup_init,
        .updateFn = torsopickup_update,
        .onPlayerCollideFn = torsopickup_on_player_collide,
        .collisionScale = 2.0f,  // Larger collision radius for easier pickup
    },
    // DECO_HANGING_L - Large hanging platform (stationary)
    {
        .modelPath = "rom:/Cliff_Hanging_Platform_L.t3dm",
        .collisionPath = "rom:/Cliff_Hanging_Platform_L.col",
        .name = "Hanging Platform L",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_HANGING_S - Small hanging platform (spins back and forth)
    {
        .modelPath = "rom:/Cliff_Hanging_Platform_S.t3dm",
        .collisionPath = "rom:/Cliff_Hanging_Platform_S.col",
        .name = "Hanging Platform S",
        .initFn = hanging_init,
        .updateFn = hanging_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_LASER - Laser (alias for LaserWall, used in level files)
    {
        .modelPath = "rom:/LaserWall.t3dm",
        .name = "Laser",
        .initFn = laserwall_init,
        .updateFn = laserwall_update,
        .onPlayerCollideFn = laserwall_collide,
    },
    // DECO_PAIN_TUBE - Invisible damage volume (1 damage on contact)
    {
        .modelPath = "rom:/DECO_PAIN_TUBE.t3dm",
        .name = "Pain Tube",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = paintube_on_player_collide,
    },
    // DECO_CHARGEPAD - Buff-granting platform (2x jump/glide/speed based on body part)
    {
        .modelPath = "rom:/Chargepad.t3dm",
        .collisionPath = "rom:/Chargepad.col",
        .name = "Chargepad",
        .initFn = chargepad_init,
        .updateFn = chargepad_update,
        .onPlayerCollideFn = chargepad_on_player_collide,
    },
    // DECO_TURRET - Rotating turret that fires projectiles at player
    // Cannon is the primary model (has animation), base is loaded separately
    {
        .modelPath = "rom:/RTurret_Cannon.t3dm",
        .name = "Turret",
        .initFn = turret_init,
        .updateFn = turret_update,
        .onPlayerCollideFn = turret_on_player_collide,
    },
    // DECO_DROID_SEC - Security droid enemy (shoots projectiles, 3HP, activates on death)
    {
        .modelPath = "rom:/droid_sec.t3dm",
        .name = "Security Droid",
        .initFn = droid_sec_init,
        .updateFn = droid_sec_update,
        .onPlayerCollideFn = droid_sec_on_player_collide,
    },
    // DECO_DROID_BULLET - Projectile fired by security droid
    {
        .modelPath = "rom:/projectile_pulse.t3dm",
        .name = "Droid Bullet",
        .initFn = droid_bullet_init,
        .updateFn = droid_bullet_update,
        .onPlayerCollideFn = droid_bullet_on_player_collide,
    },
    // DECO_FAN2 - Second fan type (single model with spinning animation and wind)
    {
        .modelPath = "rom:/DECO_FAN2.t3dm",
        .collisionPath = "rom:/DECO_FAN2.col",
        .name = "Fan2",
        .initFn = fan2_init,
        .updateFn = fan2_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_LAVAFLOOR - Lava floor with scrolling texture
    {
        .modelPath = "rom:/DECO_LAVAFLOOR.t3dm",
        .name = "LavaFloor",
        .initFn = lavafloor_init,
        .updateFn = lavafloor_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_LAVAFALLS - Lava waterfall with scrolling texture
    {
        .modelPath = "rom:/DECO_LAVAFALLS.t3dm",
        .name = "LavaFalls",
        .initFn = lavafalls_init,
        .updateFn = lavafalls_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_GRINDER - Rotating grinder (spins like cog, damages player)
    {
        .modelPath = "rom:/DECO_GRINDER.t3dm",
        .name = "Grinder",
        .initFn = grinder_init,
        .updateFn = grinder_update,
        .onPlayerCollideFn = grinder_on_player_collide,
    },
    // DECO_CUTSCENE_FALLOFF - Cutscene trigger (uses barrel as debug visual)
    {
#ifdef DEBUG
        .modelPath = "rom:/DECO_BARREL.t3dm",  // Debug: visible barrel to show trigger area
#else
        .modelPath = NULL,  // Release: invisible trigger
#endif
        .name = "CutsceneFalloff",
        .initFn = cutscene_falloff_init,
        .updateFn = cutscene_falloff_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_SINK_PLAT - Platform that sinks when player stands on it
    {
        .modelPath = "rom:/DECO_SINK_PLAT.t3dm",
        .name = "SinkPlat",
        .initFn = sinkplat_init,
        .updateFn = sinkplat_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_SPINNER
    {
        .modelPath = "rom:/DECO_BEYBLADE.t3dm",
        .name = "Spinner",
        .initFn = spinner_init,
        .updateFn = spinner_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_MOVE_PLAT - Moving platform (moves between start and target)
    {
        .modelPath = "rom:/DECO_MOVE_PLAT.t3dm",
        .name = "MovePlat",
        .initFn = moveplat_init,
        .updateFn = moveplat_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_HOTPIPE - Hot pipe (solid collision, damages player unless invincible)
    {
        .modelPath = "rom:/DECO_HOTPIPE.t3dm",
        .name = "HotPipe",
        .initFn = NULL,
        .updateFn = hotpipe_update,
        .onPlayerCollideFn = hotpipe_on_player_collide,
    },
    // DECO_CHECKPOINT - Sets new spawn point when player touches it
    {
        .modelPath = "rom:/BlueCube.t3dm",
        .name = "Checkpoint",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = checkpoint_on_player_collide,
        .collisionScale = 2.0f,  // Larger trigger radius
    },
    // DECO_MOVE_COAL - Moving coal platform (same behavior as MOVE_PLAT)
    {
        .modelPath = "rom:/DECO_MOVE_COAL.t3dm",
        .collisionPath = "rom:/DECO_MOVE_COAL.col",
        .name = "MoveCoal",
        .initFn = moveplat_init,
        .updateFn = moveplat_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_LIGHT - Point light source with configurable color
    {
        .modelPath = NULL,  // No visual model - light only
        .name = "Light",
        .initFn = light_init,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_LIGHT_NOMAP - Point light that only affects player/decorations (not map geometry)
    {
        .modelPath = NULL,  // No visual model - light only
        .name = "LightNoMap",
        .initFn = light_init,  // Reuses same init as DECO_LIGHT
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_LIGHT_TRIGGER - Trigger zone that changes lighting while player is inside
    {
        .modelPath = NULL,  // Invisible - no visual, collision loaded separately
        .name = "LightTrigger",
        .initFn = lighttrigger_init,
        .updateFn = lighttrigger_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_MOVING_ROCK - Rock that moves between up to 4 waypoints
    {
        .modelPath = "rom:/DECO_MOVING_ROCK.t3dm",
        .name = "MovingRock",
        .initFn = movingrock_init,
        .updateFn = movingrock_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_FOGCOLOR - Trigger zone that changes fog color while player is inside
    {
        .modelPath = NULL,  // Invisible - no visual, collision loaded separately
        .name = "FogColor",
        .initFn = fogcolor_init,
        .updateFn = fogcolor_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_LIGHT_TRIGGER_PERMANENT - Permanently changes lighting when touched
    {
        .modelPath = NULL,  // Invisible - no visual, collision loaded separately
        .name = "LightTriggerPerm",
        .initFn = lighttrigger_permanent_init,
        .updateFn = lighttrigger_permanent_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_FLOATING_ROCK - Floating rock platform that sinks when stood on
    {
        .modelPath = "rom:/DECO_FLOATING_ROCK.t3dm",
        .name = "FloatingRock",
        .initFn = sinkplat_init,
        .updateFn = sinkplat_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_FLOATING_ROCK2 - Alternate floating rock platform that sinks when stood on
    {
        .modelPath = "rom:/DECO_FLOATING_ROCK_2.t3dm",
        .name = "FloatingRock2",
        .initFn = sinkplat_init,
        .updateFn = sinkplat_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_SPIN_ROCK - Spinning rock platform that sinks when stood on
    {
        .modelPath = "rom:/DECO_SPIN_ROCK.t3dm",
        .name = "SpinRock",
        .initFn = spinrock_init,
        .updateFn = spinrock_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_SPIN_ROCK2 - Alternate spinning rock platform that sinks when stood on
    {
        .modelPath = "rom:/DECO_SPIN_ROCK_2.t3dm",
        .name = "SpinRock2",
        .initFn = spinrock_init,
        .updateFn = spinrock_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_TURRET_PULSE - Turret that fires slow homing projectiles that damage on hit
    // Uses pulse-specific base and cannon models (cannon is primary for animation)
    {
        .modelPath = "rom:/RTurret_P_Cannon.t3dm",
        .name = "PulseTurret",
        .initFn = turret_pulse_init,
        .updateFn = turret_pulse_update,
        .onPlayerCollideFn = turret_pulse_on_player_collide,
    },
    // DECO_LAVA_RIVER - Static lava river decoration (visual only, no collision)
    {
        .modelPath = "rom:/DECO_LAVA_RIVER.t3dm",
        .name = "Lava River",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_SCREWG - Golden screw (rare collectible, tracked separately from regular bolts)
    {
        .modelPath = "rom:/DECO_SCREWG.t3dm",
        .name = "GoldenScrew",
        .initFn = screwg_init,
        .updateFn = screwg_update,
        .onPlayerCollideFn = screwg_on_player_collide,
        .collisionScale = BOLT_COLLISION_SCALE,
    },
    // DECO_DAMAGECUBE_LIGHT - Damage cube that does 1 damage (not instant death)
    {
        .modelPath = "rom:/DamageCollision.t3dm",  // Uses same model as regular damage cube
        .name = "DamageCubeLight",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = damagecube_light_on_player_collide,
    },
    // DECO_MOVING_LASER - Moving laser that oscillates between start and target, does 1 damage
    {
        .modelPath = "rom:/DECO_MOVING_LASER.t3dm",
        .name = "MovingLaser",
        .initFn = movinglaser_init,
        .updateFn = movinglaser_update,
        .onPlayerCollideFn = movinglaser_on_player_collide,
    },
    // DECO_HIVE_MOVING - Platform that moves to target when player stands on it, returns when off
    {
        .modelPath = "rom:/DECO_HIVE_MOVING.t3dm",
        .name = "HiveMoving",
        .initFn = hivemoving_init,
        .updateFn = hivemoving_update,
        .onPlayerCollideFn = NULL,
    },
    // DECO_STAGE7 - Visual-only stage decoration for level 7 (no collision)
    {
        .modelPath = "rom:/DECO_STAGE7.t3dm",
        .name = "Stage7",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = NULL,
    },
    // DECO_CS_2 - Cutscene 2 trigger (triggers slideshow cutscene)
    {
        .modelPath = "rom:/Col_Cube.t3dm",  // Invisible trigger volume
        .name = "Cutscene2",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = cs2_on_player_collide,
    },
    // DECO_LEVEL_TRANSITION - Immediate level transition (fade to black, no celebration)
    {
        .modelPath = "rom:/Col_Cube.t3dm",  // Invisible trigger volume
        .name = "LevelTransition",
        .initFn = level_transition_init,
        .updateFn = NULL,
        .onPlayerCollideFn = level_transition_on_player_collide,
    },
    // DECO_CS_3 - Cutscene 3 trigger (ending slideshow, returns to menu)
    {
        .modelPath = "rom:/Col_Cube.t3dm",  // Invisible trigger volume
        .name = "Cutscene3",
        .initFn = NULL,
        .updateFn = NULL,
        .onPlayerCollideFn = cs3_on_player_collide,
    },
    // DECO_NONE is a sentinel, not in this table
};

// Map runtime state

typedef struct MapRuntime {
    DecoInstance decorations[MAX_DECORATIONS];
    int decoCount;
    int nextDecoId;

    // Decoration type data (lazy loaded, shared per type)
    DecoTypeRuntime decoTypes[DECO_TYPE_COUNT];

    // Special models for multi-part decorations
    T3DModel* buttonTopModel;          // RoundButton top (separate from bottom)
    CollisionMesh* buttonTopCollision;
    bool buttonTopLoaded;

    T3DModel* fanTopModel;             // Fan top (rotating blades)
    bool fanTopLoaded;

    T3DModel* laserOffModel;           // Laser wall off state (frame only, no lasers)
    bool laserOffLoaded;

    T3DModel* conveyorBeltModel;       // Conveyor belt (scrolling texture)
    CollisionMesh* conveyorBeltCollision; // Collision for belt (for player detection)
    bool conveyorBeltLoaded;

    T3DModel* toxicPipeRunningModel;    // Toxic pipe running goo (scrolling texture, rotated 180 deg)
    bool toxicPipeRunningLoaded;

    T3DModel* jukeboxFxModel;          // Jukebox FX overlay (scrolling texture)
    bool jukeboxFxLoaded;

    T3DModel* monitorScreenModel;      // Monitor screen (scrolling texture)
    bool monitorScreenLoaded;

    // Level 3 special decorations (drawn at origin, no culling, UV scrolling)
    T3DModel* level3StreamModel;        // Water stream for level 3
    bool level3StreamLoaded;
    float level3StreamOffset;           // UV scroll offset

    T3DModel* level3WaterLevelModel;    // Water level plane for level 3
    bool level3WaterLevelLoaded;
    float level3WaterLevelOffset;       // UV scroll offset

    // Turret multi-model components (cannon is primary model with animation)
    T3DModel* turretBaseModel;          // Stationary base under cannon
    bool turretBaseLoaded;
    T3DModel* turretRailModel;          // Projectile model (drawn per active projectile)
    bool turretRailLoaded;

    // Pulse turret multi-model components
    T3DModel* pulseTurretBaseModel;        // Stationary base (cannon is primary)
    bool pulseTurretBaseLoaded;
    T3DModel* pulseTurretProjectileModel;  // Slow homing projectile model
    CollisionMesh* pulseTurretProjectileCollision;
    // Cached AABB for projectile collision (local space, before scale)
    float pulseProjAABBMinX, pulseProjAABBMinY, pulseProjAABBMinZ;
    float pulseProjAABBMaxX, pulseProjAABBMaxY, pulseProjAABBMaxZ;
    bool pulseTurretProjectileLoaded;

    T3DMat4FP* decoMatrices;
    int fbCount;
    float visibilityRange;

    // Player reference for AI and platforms (set each frame before update)
    float playerX, playerY, playerZ;
    float playerVelY;  // For platform detection (don't attach if jumping)

    // Oil puddle flag (set by oilpuddle_update, read by game.c to set playerState)
    bool playerOnOil;

    // Reference to map loader for collision (set by game.c)
    MapLoader* mapLoader;

    // Collision parameters for enemies
    float gravity;
    float enemyRadius;
    float enemyHeight;
    
    // Frame counter for staggered updates
    uint32_t frameCounter;
    
    // Ground height cache (reduces redundant raycasts)
    float cachedGroundY;
    float cachedGroundX;
    float cachedGroundZ;
    uint32_t cachedGroundFrame;

    // Player being checked in map_check_deco_collisions(); -1 = single-player (global player_take_damage)
    int currentPlayerIndex;
} MapRuntime;

// Multiplayer helpers

static inline void map_set_player_pos(MapRuntime* map, float x, float y, float z) {
    map->playerX = x;
    map->playerY = y;
    map->playerZ = z;
}

// Multiplayer: AI treats the player closest to (refX, refZ) as "the player"
static inline void map_set_closest_player_pos(MapRuntime* map,
                                               const float* playerXs,
                                               const float* playerYs,
                                               const float* playerZs,
                                               int playerCount,
                                               float refX, float refZ) {
    if (playerCount <= 0) return;

    float closestDist = 1e9f;
    int closestIdx = 0;

    for (int i = 0; i < playerCount; i++) {
        float dx = playerXs[i] - refX;
        float dz = playerZs[i] - refZ;
        float dist = dx * dx + dz * dz;
        if (dist < closestDist) {
            closestDist = dist;
            closestIdx = i;
        }
    }

    map->playerX = playerXs[closestIdx];
    map->playerY = playerYs[closestIdx];
    map->playerZ = playerZs[closestIdx];
}

// Decoration model loading (lazy)

static inline DecoTypeRuntime* map_get_deco_type(MapRuntime* map, DecoType type) {
    if (map == NULL) return NULL;
    if (type >= DECO_TYPE_COUNT || type == DECO_NONE) return NULL;

    DecoTypeRuntime* deco = &map->decoTypes[type];
    const DecoTypeDef* def = &DECO_TYPES[type];

    if (!deco->loaded && def->modelPath != NULL) {
        // Rapid back-to-back model loads overflowed the RSP queue and crashed in demo mode
        rspq_wait();
        deco->model = t3d_model_load(def->modelPath);
        deco->loaded = true;
        
        const T3DChunkSkeleton* skelChunk = deco->model ? t3d_model_get_skeleton(deco->model) : NULL;
        deco->hasSkeleton = (skelChunk != NULL);
        
        deco->animCount = 0;
        deco->currentAnim = 0;
        deco->collision = NULL;

        if (deco->model) {
            DECO_DEBUG("Lazy loaded decoration: %s\n", def->name);

            // Collision is looked up by model name; some types don't need any
            char collisionName[64] = "";
            bool skipCollision = (type == DECO_DISCOBALL || type == DECO_PLAYERSPAWN ||
                                  type == DECO_RAT || type == DECO_BULLDOZER ||
                                  type == DECO_TORSO_PICKUP || type == DECO_TOXICRUNNING ||
                                  type == DECO_DROID_BULLET || type == DECO_STAGE7);
            if (!skipCollision) {
                if (def->collisionPath != NULL) {
                    extract_model_name(def->collisionPath, collisionName, sizeof(collisionName));
                    DECO_DEBUG("  -> Using custom collision path: %s\n", def->collisionPath);
                } else {
                    extract_model_name(def->modelPath, collisionName, sizeof(collisionName));
                }
                deco->collision = collision_find(collisionName);

                // Conveyor uses the frame collision
                if (type == DECO_CONVEYERLARGE) {
                    deco->collision = collision_find("ConveyerLargeFrame");
                    DECO_DEBUG("  -> Using ConveyerLargeFrame collision\n");
                }

                // FAN2 has its own collision, not DECO_FAN's
                if (type == DECO_FAN2) {
                    deco->collision = collision_find("DECO_FAN2");
                    DECO_DEBUG("  -> Using DECO_FAN2 custom collision\n");
                }

                // Triggers all use Col_Cube
                if (type == DECO_DAMAGECOLLISION || type == DECO_DAMAGECUBE_LIGHT ||
                    type == DECO_TRANSITIONCOLLISION || type == DECO_CHECKPOINT ||
                    type == DECO_LEVEL_TRANSITION) {
                    deco->collision = collision_find("Col_Cube");
                    DECO_DEBUG("  -> Using Col_Cube collision for trigger\n");
                }

            } else {
                deco->collision = NULL;
            }

            if (deco->collision) {
                DECO_DEBUG("  -> Found collision: %s (%d triangles)\n",
                    collisionName, deco->collision->count);

                // Cache the local-space AABB once per type; transformed per instance
                deco->aabbMinX = 9999.0f;  deco->aabbMinY = 9999.0f;  deco->aabbMinZ = 9999.0f;
                deco->aabbMaxX = -9999.0f; deco->aabbMaxY = -9999.0f; deco->aabbMaxZ = -9999.0f;

                for (int i = 0; i < deco->collision->count; i++) {
                    CollisionTriangle* t = &deco->collision->triangles[i];
                    // Collision data is rotated 90 deg about Y: (x,y,z) -> (-z,y,x)
                    float x0 = -t->z0, y0 = t->y0, z0 = t->x0;
                    float x1 = -t->z1, y1 = t->y1, z1 = t->x1;
                    float x2 = -t->z2, y2 = t->y2, z2 = t->x2;

                    if (x0 < deco->aabbMinX) deco->aabbMinX = x0;
                    if (x1 < deco->aabbMinX) deco->aabbMinX = x1;
                    if (x2 < deco->aabbMinX) deco->aabbMinX = x2;
                    if (y0 < deco->aabbMinY) deco->aabbMinY = y0;
                    if (y1 < deco->aabbMinY) deco->aabbMinY = y1;
                    if (y2 < deco->aabbMinY) deco->aabbMinY = y2;
                    if (z0 < deco->aabbMinZ) deco->aabbMinZ = z0;
                    if (z1 < deco->aabbMinZ) deco->aabbMinZ = z1;
                    if (z2 < deco->aabbMinZ) deco->aabbMinZ = z2;

                    if (x0 > deco->aabbMaxX) deco->aabbMaxX = x0;
                    if (x1 > deco->aabbMaxX) deco->aabbMaxX = x1;
                    if (x2 > deco->aabbMaxX) deco->aabbMaxX = x2;
                    if (y0 > deco->aabbMaxY) deco->aabbMaxY = y0;
                    if (y1 > deco->aabbMaxY) deco->aabbMaxY = y1;
                    if (y2 > deco->aabbMaxY) deco->aabbMaxY = y2;
                    if (z0 > deco->aabbMaxZ) deco->aabbMaxZ = z0;
                    if (z1 > deco->aabbMaxZ) deco->aabbMaxZ = z1;
                    if (z2 > deco->aabbMaxZ) deco->aabbMaxZ = z2;
                }
                deco->aabbCached = true;
                DECO_DEBUG("  -> Cached AABB: X[%.1f,%.1f] Y[%.1f,%.1f] Z[%.1f,%.1f]\n",
                    deco->aabbMinX, deco->aabbMaxX,
                    deco->aabbMinY, deco->aabbMaxY,
                    deco->aabbMinZ, deco->aabbMaxZ);
            }

            // No skeletons/anims in demo/replay: anims stream from ROM and leak file handles across level transitions
            extern bool g_demoMode;
            extern bool g_replayMode;
            bool skipAnimSetup = g_demoMode || g_replayMode;

            const T3DChunkSkeleton* skelChunk = t3d_model_get_skeleton(deco->model);
            if (skelChunk != NULL && !skipAnimSetup) {
                deco->skeleton = t3d_skeleton_create(deco->model);
                deco->hasSkeleton = true;
                DECO_DEBUG("  -> Has skeleton with %d bones\n", skelChunk->boneCount);

                // Jukebox gets a second skeleton holding the idle pose, for blending
                if (type == DECO_JUKEBOX) {
                    deco->skeletonIdle = t3d_skeleton_create(deco->model);
                    t3d_skeleton_update(&deco->skeletonIdle);
                    DECO_DEBUG("  -> Created idle skeleton for blending\n");
                }

                uint32_t animCount = t3d_model_get_animation_count(deco->model);
                if (animCount > 0) {
                    T3DChunkAnim* animChunks[animCount];
                    uint32_t toLoad = animCount < MAX_DECO_ANIMS ? animCount : MAX_DECO_ANIMS;
                    t3d_model_get_animations(deco->model, animChunks);

                    for (uint32_t i = 0; i < toLoad; i++) {
                        T3DAnim anim = t3d_anim_create(deco->model, animChunks[i]->name);
                        t3d_anim_attach(&anim, &deco->skeleton);
                        t3d_anim_set_looping(&anim, true);
                        t3d_anim_set_playing(&anim, true);
                        deco->anims[deco->animCount++] = anim;
                        DECO_DEBUG("  -> Loaded animation '%s'\n", animChunks[i]->name);
                    }
                    // Default to walk animation (index 1) if available
                    if (deco->animCount > 1) {
                        deco->currentAnim = 1;
                    }
                }

            }

            // Special case: ROUNDBUTTON needs to load the top model too
            if (type == DECO_ROUNDBUTTON && !map->buttonTopLoaded) {
                debugf("Loading RoundButtonTop model and collision...\n");
                map->buttonTopModel = t3d_model_load("rom:/RoundButtonTop.t3dm");
                map->buttonTopCollision = collision_find("RoundButtonTop");
                map->buttonTopLoaded = true;
                debugf("RoundButtonTop loaded: model=%p collision=%p\n",
                    (void*)map->buttonTopModel, (void*)map->buttonTopCollision);
            }

            // Special case: FAN needs to load the top model too
            if (type == DECO_FAN && !map->fanTopLoaded) {
                DECO_DEBUG("  -> Loading FanTop model...\n");
                map->fanTopModel = t3d_model_load("rom:/FanTop.t3dm");
                DECO_DEBUG("  -> FanTop model ptr: %p\n", (void*)map->fanTopModel);
                map->fanTopLoaded = true;
                DECO_DEBUG("  -> Also loaded FanTop model\n");
            }

            // Special case: LASER needs to load the off state model too
            if ((type == DECO_LASERWALL || type == DECO_LASER) && !map->laserOffLoaded) {
                DECO_DEBUG("  -> Loading LaserWallOff model...\n");
                map->laserOffModel = t3d_model_load("rom:/LaserWallOff.t3dm");
                DECO_DEBUG("  -> LaserWallOff model ptr: %p\n", (void*)map->laserOffModel);
                map->laserOffLoaded = true;
                DECO_DEBUG("  -> Also loaded LaserWallOff model\n");
            }

            // Special case: CONVEYOR needs to load the belt model too
            if (type == DECO_CONVEYERLARGE && !map->conveyorBeltLoaded) {
                DECO_DEBUG("  -> Loading ConveyerLargeBelt model...\n");
                map->conveyorBeltModel = t3d_model_load("rom:/ConveyerLargeBelt.t3dm");
                DECO_DEBUG("  -> ConveyerLargeBelt model ptr: %p\n", (void*)map->conveyorBeltModel);
                // Use ConveyerLargeBelt collision for ground (matches visual)
                map->conveyorBeltCollision = collision_find("ConveyerLargeBelt");
                map->conveyorBeltLoaded = true;
                DECO_DEBUG("  -> Also loaded ConveyerLargeBelt model and collision\n");
            }

            // Special case: TOXICPIPE needs to load the liquid model too
            if (type == DECO_TOXICPIPE && !map->toxicPipeRunningLoaded) {
                DECO_DEBUG("  -> Loading Toxic_Level2_Running model...\n");
                map->toxicPipeRunningModel = t3d_model_load("rom:/Toxic_Level2_Running.t3dm");
                DECO_DEBUG("  -> Toxic_Level2_Running model ptr: %p\n", (void*)map->toxicPipeRunningModel);
                map->toxicPipeRunningLoaded = true;
                DECO_DEBUG("  -> Also loaded Toxic_Level2_Running model\n");
            }

            // Special case: JUKEBOX needs to load the FX overlay model too
            if (type == DECO_JUKEBOX && !map->jukeboxFxLoaded) {
                DECO_DEBUG("  -> Loading JukeBox_fx model...\n");
                map->jukeboxFxModel = t3d_model_load("rom:/JukeBox_fx.t3dm");
                DECO_DEBUG("  -> JukeBox_fx model ptr: %p\n", (void*)map->jukeboxFxModel);
                map->jukeboxFxLoaded = true;
                DECO_DEBUG("  -> Also loaded JukeBox_fx model\n");
            }

            // Special case: MONITORTABLE needs to load the screen model too
            if (type == DECO_MONITORTABLE && !map->monitorScreenLoaded) {
                DECO_DEBUG("  -> Loading MonitorScreen model...\n");
                map->monitorScreenModel = t3d_model_load("rom:/MonitorScreen.t3dm");
                DECO_DEBUG("  -> MonitorScreen model ptr: %p\n", (void*)map->monitorScreenModel);
                map->monitorScreenLoaded = true;
                DECO_DEBUG("  -> Also loaded MonitorScreen model\n");
            }

            // Special case: TURRET needs to load base and projectile models too
            if (type == DECO_TURRET && !map->turretBaseLoaded) {
                debugf("TURRET: Loading base model...\n");
                map->turretBaseModel = t3d_model_load("rom:/RTurret_Base.t3dm");
                debugf("TURRET: Base ptr=%p\n", (void*)map->turretBaseModel);
                map->turretBaseLoaded = true;
            }
            if (type == DECO_TURRET && !map->turretRailLoaded) {
                debugf("TURRET: Loading rail model...\n");
                map->turretRailModel = t3d_model_load("rom:/RTurret_Rail.t3dm");
                debugf("TURRET: Rail ptr=%p\n", (void*)map->turretRailModel);
                map->turretRailLoaded = true;
            }

            // Special case: PULSE TURRET needs base model and projectile model (cannon is primary)
            if (type == DECO_TURRET_PULSE && !map->pulseTurretBaseLoaded) {
                debugf("PULSE TURRET: Loading base model...\n");
                map->pulseTurretBaseModel = t3d_model_load("rom:/RTurret_P_Base.t3dm");
                debugf("PULSE TURRET: Base ptr=%p\n", (void*)map->pulseTurretBaseModel);
                map->pulseTurretBaseLoaded = true;
            }
            // Load projectile model for both pulse turrets AND security droids
            if ((type == DECO_TURRET_PULSE || type == DECO_DROID_SEC) && !map->pulseTurretProjectileLoaded) {
                debugf("PROJECTILE: Loading projectile model for %s...\n", 
                    type == DECO_TURRET_PULSE ? "PULSE TURRET" : "DROID");
                map->pulseTurretProjectileModel = t3d_model_load("rom:/projectile_pulse.t3dm");
                debugf("PROJECTILE: Model ptr=%p\n", (void*)map->pulseTurretProjectileModel);
                // Load collision mesh for proper hit detection
                map->pulseTurretProjectileCollision = collision_find("projectile_pulse");
                debugf("PULSE TURRET: Projectile collision ptr=%p\n", (void*)map->pulseTurretProjectileCollision);

                // Pre-calculate AABB from collision mesh (local space)
                map->pulseProjAABBMinX = 9999.0f;  map->pulseProjAABBMinY = 9999.0f;  map->pulseProjAABBMinZ = 9999.0f;
                map->pulseProjAABBMaxX = -9999.0f; map->pulseProjAABBMaxY = -9999.0f; map->pulseProjAABBMaxZ = -9999.0f;
                if (map->pulseTurretProjectileCollision) {
                    for (int ci = 0; ci < map->pulseTurretProjectileCollision->count; ci++) {
                        CollisionTriangle* t = &map->pulseTurretProjectileCollision->triangles[ci];
                        // Transform from collision space (swapped X/Z with 90 deg rotation)
                        float x0 = -t->z0, y0 = t->y0, z0 = t->x0;
                        float x1 = -t->z1, y1 = t->y1, z1 = t->x1;
                        float x2 = -t->z2, y2 = t->y2, z2 = t->x2;

                        if (x0 < map->pulseProjAABBMinX) map->pulseProjAABBMinX = x0;
                        if (x1 < map->pulseProjAABBMinX) map->pulseProjAABBMinX = x1;
                        if (x2 < map->pulseProjAABBMinX) map->pulseProjAABBMinX = x2;
                        if (y0 < map->pulseProjAABBMinY) map->pulseProjAABBMinY = y0;
                        if (y1 < map->pulseProjAABBMinY) map->pulseProjAABBMinY = y1;
                        if (y2 < map->pulseProjAABBMinY) map->pulseProjAABBMinY = y2;
                        if (z0 < map->pulseProjAABBMinZ) map->pulseProjAABBMinZ = z0;
                        if (z1 < map->pulseProjAABBMinZ) map->pulseProjAABBMinZ = z1;
                        if (z2 < map->pulseProjAABBMinZ) map->pulseProjAABBMinZ = z2;

                        if (x0 > map->pulseProjAABBMaxX) map->pulseProjAABBMaxX = x0;
                        if (x1 > map->pulseProjAABBMaxX) map->pulseProjAABBMaxX = x1;
                        if (x2 > map->pulseProjAABBMaxX) map->pulseProjAABBMaxX = x2;
                        if (y0 > map->pulseProjAABBMaxY) map->pulseProjAABBMaxY = y0;
                        if (y1 > map->pulseProjAABBMaxY) map->pulseProjAABBMaxY = y1;
                        if (y2 > map->pulseProjAABBMaxY) map->pulseProjAABBMaxY = y2;
                        if (z0 > map->pulseProjAABBMaxZ) map->pulseProjAABBMaxZ = z0;
                        if (z1 > map->pulseProjAABBMaxZ) map->pulseProjAABBMaxZ = z1;
                        if (z2 > map->pulseProjAABBMaxZ) map->pulseProjAABBMaxZ = z2;
                    }
                    debugf("PULSE TURRET: Projectile AABB: X[%.1f,%.1f] Y[%.1f,%.1f] Z[%.1f,%.1f]\n",
                        map->pulseProjAABBMinX, map->pulseProjAABBMaxX,
                        map->pulseProjAABBMinY, map->pulseProjAABBMaxY,
                        map->pulseProjAABBMinZ, map->pulseProjAABBMaxZ);
                }
                map->pulseTurretProjectileLoaded = true;
            }
        } else {
            // Model failed to load - log warning but continue
            DECO_DEBUG("WARNING: Failed to load decoration model: %s\n", def->modelPath);
        }
    }

    // Model-less triggers still need Col_Cube collision for detection
    if ((type == DECO_LIGHT_TRIGGER || type == DECO_INTERACTTRIGGER || type == DECO_FOGCOLOR ||
         type == DECO_LIGHT_TRIGGER_PERMANENT) && !deco->loaded) {
        deco->loaded = true;
        deco->collision = collision_find("Col_Cube");
        if (deco->collision) {
            DECO_DEBUG("Loaded %s collision: Col_Cube (%d triangles)\n",
                type == DECO_LIGHT_TRIGGER ? "DECO_LIGHT_TRIGGER" :
                type == DECO_FOGCOLOR ? "DECO_FOGCOLOR" :
                type == DECO_LIGHT_TRIGGER_PERMANENT ? "DECO_LIGHT_TRIGGER_PERMANENT" : "DECO_INTERACTTRIGGER",
                deco->collision->count);
            // Cache AABB
            deco->aabbMinX = 9999.0f;  deco->aabbMinY = 9999.0f;  deco->aabbMinZ = 9999.0f;
            deco->aabbMaxX = -9999.0f; deco->aabbMaxY = -9999.0f; deco->aabbMaxZ = -9999.0f;
            for (int i = 0; i < deco->collision->count; i++) {
                CollisionTriangle* t = &deco->collision->triangles[i];
                float x0 = -t->z0, y0 = t->y0, z0 = t->x0;
                float x1 = -t->z1, y1 = t->y1, z1 = t->x1;
                float x2 = -t->z2, y2 = t->y2, z2 = t->x2;
                if (x0 < deco->aabbMinX) deco->aabbMinX = x0;
                if (x1 < deco->aabbMinX) deco->aabbMinX = x1;
                if (x2 < deco->aabbMinX) deco->aabbMinX = x2;
                if (y0 < deco->aabbMinY) deco->aabbMinY = y0;
                if (y1 < deco->aabbMinY) deco->aabbMinY = y1;
                if (y2 < deco->aabbMinY) deco->aabbMinY = y2;
                if (z0 < deco->aabbMinZ) deco->aabbMinZ = z0;
                if (z1 < deco->aabbMinZ) deco->aabbMinZ = z1;
                if (z2 < deco->aabbMinZ) deco->aabbMinZ = z2;
                if (x0 > deco->aabbMaxX) deco->aabbMaxX = x0;
                if (x1 > deco->aabbMaxX) deco->aabbMaxX = x1;
                if (x2 > deco->aabbMaxX) deco->aabbMaxX = x2;
                if (y0 > deco->aabbMaxY) deco->aabbMaxY = y0;
                if (y1 > deco->aabbMaxY) deco->aabbMaxY = y1;
                if (y2 > deco->aabbMaxY) deco->aabbMaxY = y2;
                if (z0 > deco->aabbMaxZ) deco->aabbMaxZ = z0;
                if (z1 > deco->aabbMaxZ) deco->aabbMaxZ = z1;
                if (z2 > deco->aabbMaxZ) deco->aabbMaxZ = z2;
            }
            deco->aabbCached = true;
        }
    }

    return deco;
}

static inline T3DModel* map_get_deco_model(MapRuntime* map, DecoType type) {
    DecoTypeRuntime* deco = map_get_deco_type(map, type);
    return deco ? deco->model : NULL;
}

// Initialization

static inline void map_runtime_init(MapRuntime* map, int fbCount, float visibilityRange) {
    map->decoCount = 0;
    map->nextDecoId = 0;
    map->fbCount = fbCount;
    map->visibilityRange = visibilityRange;
    map->decoMatrices = NULL;
    map->playerX = 0;
    map->playerY = 0;
    map->playerZ = 0;
    map->mapLoader = NULL;
    map->gravity = GRAVITY;
    map->enemyRadius = ENEMY_RADIUS;
    map->enemyHeight = ENEMY_HEIGHT;
    map->currentPlayerIndex = -1;  // -1 = single-player mode (use game.c handlers)
    
    map->frameCounter = 0;
    map->cachedGroundY = 0.0f;
    map->cachedGroundX = 0.0f;
    map->cachedGroundZ = 0.0f;
    map->cachedGroundFrame = 0;

    map->buttonTopModel = NULL;
    map->buttonTopCollision = NULL;
    map->buttonTopLoaded = false;

    map->fanTopModel = NULL;
    map->fanTopLoaded = false;

    map->laserOffModel = NULL;
    map->laserOffLoaded = false;

    map->conveyorBeltModel = NULL;
    map->conveyorBeltCollision = NULL;
    map->conveyorBeltLoaded = false;

    map->toxicPipeRunningModel = NULL;
    map->toxicPipeRunningLoaded = false;

    map->jukeboxFxModel = NULL;
    map->jukeboxFxLoaded = false;

    map->monitorScreenModel = NULL;
    map->monitorScreenLoaded = false;

    map->turretBaseModel = NULL;
    map->turretBaseLoaded = false;
    map->turretRailModel = NULL;
    map->turretRailLoaded = false;

    map->pulseTurretBaseModel = NULL;
    map->pulseTurretBaseLoaded = false;
    map->pulseTurretProjectileModel = NULL;
    map->pulseTurretProjectileCollision = NULL;
    map->pulseTurretProjectileLoaded = false;

    for (int i = 0; i < DECO_TYPE_COUNT; i++) {
        map->decoTypes[i].model = NULL;
        map->decoTypes[i].collision = NULL;
        map->decoTypes[i].loaded = false;
        map->decoTypes[i].hasSkeleton = false;
        map->decoTypes[i].animCount = 0;
        map->decoTypes[i].aabbCached = false;
        // Zero skeletons so skeleton_is_valid() doesn't mistake garbage for valid pointers
        memset(&map->decoTypes[i].skeleton, 0, sizeof(T3DSkeleton));
        memset(&map->decoTypes[i].skeletonIdle, 0, sizeof(T3DSkeleton));
    }

    for (int i = 0; i < MAX_DECORATIONS; i++) {
        map->decorations[i].type = DECO_NONE;
        map->decorations[i].active = false;
        map->decorations[i].initialized = false;
        map->decorations[i].hasOwnSkeleton = false;
        map->decorations[i].animCount = 0;
        map->decorations[i].activationId = 0;
    }
}

// Cleanup

static inline void map_runtime_free(MapRuntime* map) {
    // Free per-instance skeletons/animations and patrol points
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (inst->hasOwnSkeleton) {
            for (int j = 0; j < inst->animCount; j++) {
                t3d_anim_destroy(&inst->anims[j]);
            }
            t3d_skeleton_destroy(&inst->skeleton);
            inst->hasOwnSkeleton = false;
            inst->animCount = 0;
        }
        if (inst->type == DECO_RAT && inst->state.rat.patrolPoints != NULL) {
            free(inst->state.rat.patrolPoints);
            inst->state.rat.patrolPoints = NULL;
        }
        if (inst->type == DECO_BULLDOZER && inst->state.bulldozer.patrolPoints != NULL) {
            free(inst->state.bulldozer.patrolPoints);
            inst->state.bulldozer.patrolPoints = NULL;
        }
    }

    // Free shared type data
    for (int i = 0; i < DECO_TYPE_COUNT; i++) {
        DecoTypeRuntime* deco = &map->decoTypes[i];
        if (deco->loaded) {
            for (int j = 0; j < deco->animCount; j++) {
                t3d_anim_destroy(&deco->anims[j]);
            }
            if (deco->hasSkeleton) {
                t3d_skeleton_destroy(&deco->skeleton);
                if (i == DECO_JUKEBOX) {
                    t3d_skeleton_destroy(&deco->skeletonIdle);
                }
            }
            // Torso pickup borrows game.c's torsoModel; don't free it
            if (deco->model && i != DECO_TORSO_PICKUP) {
                t3d_model_free(deco->model);
            }
            deco->model = NULL;
            deco->collision = NULL;
            deco->loaded = false;
            deco->hasSkeleton = false;
            deco->animCount = 0;
        }
    }

    if (map->decoMatrices) {
        free_uncached(map->decoMatrices);
        map->decoMatrices = NULL;
    }

    // Free extra overlay models
    if (map->buttonTopModel) {
        t3d_model_free(map->buttonTopModel);
        map->buttonTopModel = NULL;
    }
    if (map->fanTopModel) {
        t3d_model_free(map->fanTopModel);
        map->fanTopModel = NULL;
    }
    if (map->laserOffModel) {
        t3d_model_free(map->laserOffModel);
        map->laserOffModel = NULL;
    }
    if (map->conveyorBeltModel) {
        t3d_model_free(map->conveyorBeltModel);
        map->conveyorBeltModel = NULL;
    }
    if (map->jukeboxFxModel) {
        t3d_model_free(map->jukeboxFxModel);
        map->jukeboxFxModel = NULL;
        map->jukeboxFxLoaded = false;
    }
    if (map->toxicPipeRunningModel) {
        t3d_model_free(map->toxicPipeRunningModel);
        map->toxicPipeRunningModel = NULL;
        map->toxicPipeRunningLoaded = false;
    }
    if (map->monitorScreenModel) {
        t3d_model_free(map->monitorScreenModel);
        map->monitorScreenModel = NULL;
        map->monitorScreenLoaded = false;
    }

    // Turret models
    if (map->turretBaseModel) {
        t3d_model_free(map->turretBaseModel);
        map->turretBaseModel = NULL;
        map->turretBaseLoaded = false;
    }
    if (map->turretRailModel) {
        t3d_model_free(map->turretRailModel);
        map->turretRailModel = NULL;
        map->turretRailLoaded = false;
    }
    if (map->pulseTurretBaseModel) {
        t3d_model_free(map->pulseTurretBaseModel);
        map->pulseTurretBaseModel = NULL;
        map->pulseTurretBaseLoaded = false;
    }
    if (map->pulseTurretProjectileModel) {
        t3d_model_free(map->pulseTurretProjectileModel);
        map->pulseTurretProjectileModel = NULL;
        map->pulseTurretProjectileLoaded = false;
    }

    map->decoCount = 0;
}

// Update

static inline void map_update_decorations(MapRuntime* map, float deltaTime) {
    if (map == NULL) return;
    
    map->frameCounter++;
    
    // Check if any jukebox is playing and get blend factor
    bool anyJukeboxPlaying = false;
    float jukeboxBlendIn = 0.0f;
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (inst->active && inst->type == DECO_JUKEBOX && inst->state.jukebox.isPlaying) {
            anyJukeboxPlaying = true;
            jukeboxBlendIn = inst->state.jukebox.blendIn;
            break;
        }
    }

    // Update shared animations for all decoration types
    for (int i = 0; i < DECO_TYPE_COUNT; i++) {
        DecoTypeRuntime* deco = &map->decoTypes[i];
        if (deco->loaded && deco->hasSkeleton && deco->animCount > 0) {
            // Jukebox: blend between idle pose and animation
            if (i == DECO_JUKEBOX) {
                if (anyJukeboxPlaying) {
                    t3d_anim_update(&deco->anims[deco->currentAnim], deltaTime);
                }
                if (skeleton_is_valid(&deco->skeleton)) {
                    t3d_skeleton_update(&deco->skeleton);

                    // Blend from idle to animated based on blendIn factor (0 = idle, 1 = animated)
                    if (skeleton_is_valid(&deco->skeletonIdle)) {
                        t3d_skeleton_blend(&deco->skeleton, &deco->skeletonIdle, &deco->skeleton, jukeboxBlendIn);
                    }
                }
                continue;
            }
            t3d_anim_update(&deco->anims[deco->currentAnim], deltaTime);
            if (skeleton_is_valid(&deco->skeleton)) {
                t3d_skeleton_update(&deco->skeleton);
            }
        }
    }

    // Per-instance update, rate-limited by distance and staggered across frames
    static uint32_t aiFrameCounter = 0;
    aiFrameCounter++;

    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || inst->type == DECO_NONE) continue;

        // Guard against a corrupted type index
        if (inst->type >= DECO_TYPE_COUNT) {
            inst->active = false;
            continue;
        }

        const DecoTypeDef* def = &DECO_TYPES[inst->type];

        if (!inst->initialized) {
            if (def->initFn) {
                def->initFn(inst, map);
            }
            inst->initialized = true;
            inst->aiUpdateFreq = AI_UPDATE_EVERY_FRAME;
            inst->forceUpdate = true;  // Force first update to initialize skeleton matrices
        }

        if (!def->updateFn) continue;

        float dx = inst->posX - map->playerX;
        float dz = inst->posZ - map->playerZ;
        float distSq = dx * dx + dz * dz;

        if (distSq < AI_DIST_CLOSE_SQ) {
            inst->aiUpdateFreq = AI_UPDATE_EVERY_FRAME;
        } else if (distSq < AI_DIST_MEDIUM_SQ) {
            inst->aiUpdateFreq = AI_UPDATE_HALF;
        } else if (distSq < AI_DIST_FAR_SQ) {
            inst->aiUpdateFreq = AI_UPDATE_QUARTER;
        } else if (distSq < AI_DIST_VERY_FAR_SQ) {
            inst->aiUpdateFreq = AI_UPDATE_EIGHTH;
        } else {
            inst->aiUpdateFreq = AI_UPDATE_PAUSED;
        }

        // Always full rate: scrolling textures, moving rocks, and things that need per-frame player contact (hotpipe damage, conveyor, button)
        if (inst->type == DECO_LAVAFLOOR || inst->type == DECO_LAVAFALLS ||
            inst->type == DECO_TOXICRUNNING || inst->type == DECO_TOXICPIPE ||
            inst->type == DECO_MOVING_ROCK || inst->type == DECO_HOTPIPE ||
            inst->type == DECO_CONVEYERLARGE || inst->type == DECO_ROUNDBUTTON) {
            inst->aiUpdateFreq = AI_UPDATE_EVERY_FRAME;
        }

        // Stagger by index so throttled decos spread across frames
        bool shouldUpdate = inst->forceUpdate;
        if (!shouldUpdate) {
            switch (inst->aiUpdateFreq) {
                case AI_UPDATE_EVERY_FRAME:
                    shouldUpdate = true;
                    break;
                case AI_UPDATE_HALF:
                    shouldUpdate = ((aiFrameCounter + i) % 2 == 0);
                    break;
                case AI_UPDATE_QUARTER:
                    shouldUpdate = ((aiFrameCounter + i) % 4 == 0);
                    break;
                case AI_UPDATE_EIGHTH:
                    shouldUpdate = ((aiFrameCounter + i) % 8 == 0);
                    break;
                case AI_UPDATE_PAUSED:
                    shouldUpdate = false;
                    break;
            }
        }

        inst->forceUpdate = false;

        if (shouldUpdate) {
            def->updateFn(inst, map, deltaTime);
        }
    }
}

// Force an update next frame (damage, alerts, etc.)
static inline void deco_force_update(DecoInstance* inst) {
    if (inst) {
        inst->forceUpdate = true;
    }
}

// Force all decorations of a type to update next frame
static inline void map_force_update_type(MapRuntime* map, DecoType type) {
    for (int i = 0; i < map->decoCount; i++) {
        if (map->decorations[i].type == type && map->decorations[i].active) {
            map->decorations[i].forceUpdate = true;
        }
    }
}

// Point/cylinder vs the type's cached local AABB; player is transformed into the deco's local space.
// playerHeight > 0: overlap test on [py, py+playerHeight]; 0: strict foot-in-box (platforms).
// playerRadius > 0 expands the box in XZ (cylinder vs box).
static inline bool deco_check_inside_volume_cached_rotated(DecoTypeRuntime* decoType,
    float px, float py, float pz, float playerHeight, float playerRadius,
    float posX, float posY, float posZ,
    float scaleX, float scaleY, float scaleZ,
    float rotY) {

    if (!decoType->aabbCached) {
        // No cached AABB; shouldn't happen
        return false;
    }

    // Player into local space: translate, inverse rotate, inverse scale
    float cosR = fm_cosf(rotY);
    float sinR = fm_sinf(rotY);

    float relX = px - posX;
    float relZ = pz - posZ;

    // Rotate by -rotY
    float localX = relX * cosR + relZ * sinR;
    float localZ = -relX * sinR + relZ * cosR;

    float localScaledX = localX / scaleX;
    float localScaledZ = localZ / scaleZ;

    // Expand by player radius; average XZ scale since the player is round
    float avgScale = (scaleX + scaleZ) * 0.5f;
    float localRadius = playerRadius / avgScale;

    if (localScaledX < decoType->aabbMinX - localRadius || localScaledX > decoType->aabbMaxX + localRadius ||
        localScaledZ < decoType->aabbMinZ - localRadius || localScaledZ > decoType->aabbMaxZ + localRadius) {
        return false;
    }

    float localY = py - posY;
    float localScaledY = localY / scaleY;

    if (playerHeight > 0.0f) {
        float localScaledTop = (py + playerHeight - posY) / scaleY;
        return (localScaledY < decoType->aabbMaxY && localScaledTop > decoType->aabbMinY);
    } else {
        return (localScaledY >= decoType->aabbMinY && localScaledY <= decoType->aabbMaxY);
    }
}

// Non-rotated version for backwards compatibility
static inline bool deco_check_inside_volume_cached(DecoTypeRuntime* decoType,
    float px, float py, float pz, float playerHeight, float playerRadius,
    float posX, float posY, float posZ,
    float scaleX, float scaleY, float scaleZ) {
    return deco_check_inside_volume_cached_rotated(decoType, px, py, pz, playerHeight, playerRadius,
        posX, posY, posZ, scaleX, scaleY, scaleZ, 0.0f);
}

// Turret line of sight: is the ray blocked by solid decoration collision?
static inline bool map_raycast_blocked_by_decorations(MapRuntime* map,
    float fromX, float fromY, float fromZ,
    float toX, float toY, float toZ,
    int excludeDecoIndex) {  // -1 to check all, or index of turret to skip

    if (map == NULL) return false;

    for (int i = 0; i < map->decoCount; i++) {
        if (i == excludeDecoIndex) continue;
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || !inst->initialized || inst->type == DECO_NONE) continue;
        if (inst->type >= DECO_TYPE_COUNT) continue;

        // Triggers, pickups, enemies and effects don't block LOS
        DecoType t = inst->type;
        if (t == DECO_BOLT || t == DECO_PLAYERSPAWN || t == DECO_DAMAGECOLLISION ||
            t == DECO_TRANSITIONCOLLISION || t == DECO_PATROLPOINT || t == DECO_OILPUDDLE ||
            t == DECO_DIALOGUETRIGGER || t == DECO_INTERACTTRIGGER || t == DECO_DISCOBALL ||
            t == DECO_TORSO_PICKUP || t == DECO_PAIN_TUBE ||
            t == DECO_CHARGEPAD || t == DECO_DROID_BULLET || t == DECO_CUTSCENE_FALLOFF || t == DECO_CS_2 || t == DECO_CS_3 ||
            t == DECO_LIGHT || t == DECO_LIGHT_NOMAP || t == DECO_LIGHT_TRIGGER ||
            t == DECO_FOGCOLOR || t == DECO_LIGHT_TRIGGER_PERMANENT ||
            t == DECO_RAT || t == DECO_SLIME || t == DECO_SLIME_LAVA || t == DECO_BULLDOZER || t == DECO_DROID_SEC ||
            t == DECO_CHECKPOINT || t == DECO_TURRET || t == DECO_LASERWALLOFF) continue;

        DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
        if (!decoType || !decoType->collision) continue;

        CollisionMesh* mesh = decoType->collision;
        if (!mesh || mesh->count == 0) continue;

        if (collision_raycast_blocked_rotated(mesh,
            fromX, fromY, fromZ,
            toX, toY, toZ,
            inst->posX, inst->posY, inst->posZ,
            inst->scaleX, inst->scaleY, inst->scaleZ,
            inst->rotY)) {
            return true;
        }
    }

    return false;
}

// Range boost for pickups/triggers (not hazards)
#define DECO_COLLISION_RANGE_MULTIPLIER 1.3f

static inline void map_check_deco_collisions(MapRuntime* map, float px, float py, float pz, float radius) {
    if (map == NULL) return;
    float baseRadius = radius;
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || !inst->initialized || inst->type == DECO_NONE) continue;

        // Guard against a corrupted type index
        if (inst->type >= DECO_TYPE_COUNT) {
            inst->active = false;
            continue;
        }

        const DecoTypeDef* def = &DECO_TYPES[inst->type];
        if (!def->onPlayerCollideFn) continue;

        // Skip dead enemies/turrets - no collision after destroyed
        if (inst->type == DECO_TURRET && inst->state.turret.isDead) continue;
        if (inst->type == DECO_TURRET_PULSE && inst->state.pulseTurret.isDead) continue;
        if (inst->type == DECO_DROID_SEC && inst->state.droid.isDead) continue;
        if ((inst->type == DECO_SLIME || inst->type == DECO_SLIME_LAVA) && inst->state.slime.isDying) continue;

        // Triggers lazy load
        DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
        if (!decoType) continue;

        // Only pickups/triggers get the range multiplier, never hazards
        bool isHazard = (inst->type == DECO_LASERWALL || inst->type == DECO_LASER ||
                         inst->type == DECO_DAMAGECOLLISION || inst->type == DECO_DAMAGECUBE_LIGHT ||
                         inst->type == DECO_PAIN_TUBE || inst->type == DECO_GRINDER || inst->type == DECO_HOTPIPE ||
                         inst->type == DECO_MOVING_LASER || inst->type == DECO_LEVEL3_STREAM);
        float effectiveRadius = isHazard ? baseRadius : (baseRadius * DECO_COLLISION_RANGE_MULTIPLIER);

        if (decoType->loaded && decoType->collision) {
            // Use volume check for triggers/pickups, wall check for physical obstacles
            bool collided = false;

            float decoX = inst->posX;
            float decoY = inst->posY;
            float decoZ = inst->posZ;

            if (inst->type == DECO_DAMAGECOLLISION || inst->type == DECO_DAMAGECUBE_LIGHT ||
                inst->type == DECO_BOLT || inst->type == DECO_TRANSITIONCOLLISION ||
                inst->type == DECO_LASERWALL || inst->type == DECO_LASER || inst->type == DECO_PAIN_TUBE ||
                inst->type == DECO_CHARGEPAD || inst->type == DECO_CHECKPOINT || inst->type == DECO_LIGHT_TRIGGER ||
                inst->type == DECO_FOGCOLOR || inst->type == DECO_LIGHT_TRIGGER_PERMANENT ||
                inst->type == DECO_MOVING_LASER || inst->type == DECO_LEVEL3_STREAM || inst->type == DECO_CS_2 || inst->type == DECO_CS_3 ||
                inst->type == DECO_LEVEL_TRANSITION || inst->type == DECO_GRINDER) {
                // Full-volume check for triggers/pickups; playerHeight 20 so the whole body counts.
                // Radius expansion catches thin obstacles like laser walls.
                // The cached AABB has the 90 deg collision rotation baked in, so undo it here.
                float collisionRotY = inst->rotY;
                if (inst->type == DECO_LASERWALL || inst->type == DECO_LASER || inst->type == DECO_MOVING_LASER) {
                    collisionRotY -= 1.5707963f;  // -90 degrees to align with visual
                }
                collided = deco_check_inside_volume_cached_rotated(decoType,
                    px, py, pz, 20.0f, effectiveRadius,
                    inst->posX, inst->posY, inst->posZ,
                    inst->scaleX, inst->scaleY, inst->scaleZ,
                    collisionRotY);
            } else {
                // Check walls only (for physical collisions)
                float pushX = 0.0f, pushZ = 0.0f;
                collided = collision_check_walls(decoType->collision,
                    px, py, pz, effectiveRadius, 20.0f,
                    decoX, decoY, decoZ,
                    inst->scaleX, inst->scaleY, inst->scaleZ,
                    &pushX, &pushZ);
            }

            if (collided) {
                def->onPlayerCollideFn(inst, map, px, py, pz);
            }
        } else {
            // No collision mesh: sphere check
            float dx = px - inst->posX;
            float dy = py - inst->posY;
            float dz = pz - inst->posZ;
            float distSq = dx*dx + dy*dy + dz*dz;
            float scale = def->collisionScale > 0.0f ? def->collisionScale : 1.0f;
            float collideRadius = (effectiveRadius + 20.0f * inst->scaleX) * scale;

            if (distSq < collideRadius * collideRadius) {
                def->onPlayerCollideFn(inst, map, px, py, pz);
            }
        }
    }
}

// Turret projectile hits on the player
// Returns true on hit; caller applies damage
static inline bool map_check_turret_projectiles(MapRuntime* map, float px, float py, float pz, float playerRadius, float playerHeight) {
    if (map == NULL) return false;

    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || !inst->initialized || inst->type != DECO_TURRET) continue;

        if (turret_check_projectile_collision(inst, px, py, pz, playerRadius, playerHeight)) {
            return true;
        }
    }
    return false;
}

// Check pulse turret projectile collisions with player using actual model AABB
// Returns true on hit; caller applies damage
static inline bool map_check_pulse_turret_projectiles(MapRuntime* map, float px, float py, float pz, float playerRadius, float playerHeight) {
    if (map == NULL) return false;

    float aabbMinX = map->pulseProjAABBMinX;
    float aabbMinY = map->pulseProjAABBMinY;
    float aabbMinZ = map->pulseProjAABBMinZ;
    float aabbMaxX = map->pulseProjAABBMaxX;
    float aabbMaxY = map->pulseProjAABBMaxY;
    float aabbMaxZ = map->pulseProjAABBMaxZ;

    // Sphere fallback if collision isn't loaded
    bool hasAABB = (aabbMinX < aabbMaxX && aabbMinY < aabbMaxY && aabbMinZ < aabbMaxZ);
    float fallbackRadius = 5.0f;

    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || !inst->initialized || inst->type != DECO_TURRET_PULSE) continue;

        for (int p = 0; p < 4; p++) {
            if (inst->state.pulseTurret.projLife[p] <= 0.0f) continue;

            // 0.5s grace after spawn so it can't hit a player standing next to the turret
            float lifeRemaining = inst->state.pulseTurret.projLife[p];
            if (lifeRemaining > 7.5f) continue;  // 8.0s life - 0.5s grace

            float projX = inst->state.pulseTurret.projPosX[p];
            float projY = inst->state.pulseTurret.projPosY[p];
            float projZ = inst->state.pulseTurret.projPosZ[p];

            bool hit = false;

            if (hasAABB) {
                // Match the rendered pulse/shrink scale
                float baseScale = 2.0f;
                float lifeElapsed = 8.0f - lifeRemaining;

                float pulseFreq = 6.0f;  // Pulses per second
                float pulseAmount = 0.25f;  // +/- 25% scale variation
                float pulse = 1.0f + sinf(lifeElapsed * pulseFreq * 6.28318f) * pulseAmount;

                // Shrink during last 2 seconds
                float shrinkStart = 2.0f;
                float shrinkMult = 1.0f;
                if (lifeRemaining < shrinkStart) {
                    shrinkMult = lifeRemaining / shrinkStart;
                    if (shrinkMult < 0.1f) shrinkMult = 0.1f;
                }
                float scale = baseScale * pulse * shrinkMult;

                float worldMinX = projX + aabbMinX * scale;
                float worldMaxX = projX + aabbMaxX * scale;
                float worldMinY = projY + aabbMinY * scale;
                float worldMaxY = projY + aabbMaxY * scale;
                float worldMinZ = projZ + aabbMinZ * scale;
                float worldMaxZ = projZ + aabbMaxZ * scale;

                worldMinX -= playerRadius;
                worldMaxX += playerRadius;
                worldMinZ -= playerRadius;
                worldMaxZ += playerRadius;

                float playerTop = py + playerHeight;
                hit = (px >= worldMinX && px <= worldMaxX &&
                       pz >= worldMinZ && pz <= worldMaxZ &&
                       py <= worldMaxY && playerTop >= worldMinY);
            } else {
                // Fallback: simple sphere collision
                float dx = projX - px;
                float dy = projY - (py + playerHeight * 0.5f);
                float dz = projZ - pz;
                float distSq = dx*dx + dy*dy + dz*dz;
                float combinedRadius = playerRadius + fallbackRadius;
                hit = (distSq < combinedRadius * combinedRadius);
            }

            if (hit) {
                debugf("PULSE HIT! Proj[%.1f,%.1f,%.1f] Player[%.1f,%.1f,%.1f] dist=%.1f life=%.1f\n",
                    projX, projY, projZ, px, py, pz,
                    sqrtf((projX-px)*(projX-px) + (projY-py)*(projY-py) + (projZ-pz)*(projZ-pz)),
                    inst->state.pulseTurret.projLife[p]);
                game_spawn_spark_particles(projX, projY, projZ, 10);
                inst->state.pulseTurret.projLife[p] = 0.0f;
                inst->state.pulseTurret.activeProjectiles--;
                return true;
            }
        }
    }
    return false;
}

// Check if player is on an elevator and return vertical movement
static inline float map_check_elevator_movement(MapRuntime* map, float px, float py, float pz) {
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || inst->type != DECO_ELEVATOR) continue;

        DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
        if (decoType && decoType->loaded && decoType->collision) {
            bool onElevator = deco_check_inside_volume_cached_rotated(decoType,
                px, py, pz, 5.0f, 0.0f,  // Small tolerance for foot placement, no radius expansion
                inst->posX, inst->posY, inst->posZ,
                inst->scaleX, inst->scaleY, inst->scaleZ,
                inst->rotY);

            if (onElevator) {
                return inst->state.elevator.lastDelta;
            }
        }
    }
    return 0.0f;
}

// Check if player is on a cog and get movement delta (including vertical)
// DEPRECATED: Use platform_get_displacement() instead
static inline bool map_check_cog_movement(MapRuntime* map, float* outDeltaX, float* outDeltaY, float* outDeltaZ) {
    *outDeltaX = 0.0f;
    *outDeltaY = 0.0f;
    *outDeltaZ = 0.0f;

    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || inst->type != DECO_COG) continue;

        if (inst->state.cog.playerOnCog) {
            *outDeltaX = inst->state.cog.playerDeltaX;
            *outDeltaY = inst->state.cog.playerDeltaY;
            *outDeltaZ = inst->state.cog.playerDeltaZ;
            return true;
        }
    }
    return false;
}

// Platform displacement: call once per frame, before movement and collision.
static inline PlatformResult platform_get_displacement(MapRuntime* map, float px, float py, float pz) {
    (void)px; (void)py; (void)pz;  // Used by cog_update, not here directly
    PlatformResult result;
    platform_result_init(&result);

    // Priority order: Cog > Elevator (cog needs more control)

    // Cogs: wall push from all of them, displacement from the one we're standing on
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || inst->type != DECO_COG) continue;

        if (inst->state.cog.hitWall) {
            result.wallPushX += inst->state.cog.wallPushX;
            result.wallPushZ += inst->state.cog.wallPushZ;
            result.hitWall = true;
        }

        if (inst->state.cog.playerOnCog) {
            result.deltaX = inst->state.cog.playerDeltaX;
            result.deltaY = inst->state.cog.playerDeltaY;
            result.deltaZ = inst->state.cog.playerDeltaZ;
            result.onPlatform = true;
            result.overrideGroundPhysics = true;  // Cog handles its own ground
            result.type = PLATFORM_COG;
            result.platform = inst;
            // Don't return early - continue checking other cogs for wall collision
        }
    }

    if (result.onPlatform && result.type == PLATFORM_COG) {
        return result;
    }

    // Elevators
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || inst->type != DECO_ELEVATOR) continue;

        DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
        if (decoType && decoType->loaded && decoType->collision) {
            bool onElevator = deco_check_inside_volume_cached_rotated(decoType,
                px, py, pz, 5.0f, 0.0f,  // Small tolerance for foot placement, no radius expansion
                inst->posX, inst->posY, inst->posZ,
                inst->scaleX, inst->scaleY, inst->scaleZ,
                inst->rotY);

            if (onElevator && inst->state.elevator.lastDelta != 0.0f) {
                result.deltaY = inst->state.elevator.lastDelta;
                result.onPlatform = true;
                result.overrideGroundPhysics = false;  // Elevator only moves Y
                result.type = PLATFORM_ELEVATOR;
                result.platform = inst;
                return result;
            }
        }
    }

    // Sink platforms (incl. floating rocks)
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || (inst->type != DECO_SINK_PLAT &&
            inst->type != DECO_FLOATING_ROCK && inst->type != DECO_FLOATING_ROCK2)) continue;

        DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
        if (decoType && decoType->loaded && decoType->collision) {
            bool onPlat = deco_check_inside_volume_cached_rotated(decoType,
                px, py, pz, 5.0f, 0.0f,  // Small tolerance for foot placement, no radius expansion
                inst->posX, inst->posY, inst->posZ,
                inst->scaleX, inst->scaleY, inst->scaleZ,
                inst->rotY);

            if (onPlat && inst->state.sinkPlat.lastDelta != 0.0f) {
                result.deltaY = inst->state.sinkPlat.lastDelta;
                result.onPlatform = true;
                result.overrideGroundPhysics = false;  // Sink plat only moves Y
                result.type = PLATFORM_ELEVATOR;  // Reuse elevator type for vertical-only platforms
                result.platform = inst;
                return result;
            }
        }
    }

    // Spin rocks
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || (inst->type != DECO_SPIN_ROCK && inst->type != DECO_SPIN_ROCK2)) continue;

        DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
        if (decoType && decoType->loaded && decoType->collision) {
            bool onPlat = deco_check_inside_volume_cached_rotated(decoType,
                px, py, pz, 5.0f, 0.0f,  // Small tolerance for foot placement, no radius expansion
                inst->posX, inst->posY, inst->posZ,
                inst->scaleX, inst->scaleY, inst->scaleZ,
                inst->rotY);

            if (onPlat && inst->state.spinRock.lastDelta != 0.0f) {
                result.deltaY = inst->state.spinRock.lastDelta;
                result.onPlatform = true;
                result.overrideGroundPhysics = false;  // Spin rock only moves Y
                result.type = PLATFORM_ELEVATOR;  // Reuse elevator type for vertical-only platforms
                result.platform = inst;
                return result;
            }
        }
    }

    // Moving platforms
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || (inst->type != DECO_MOVE_PLAT && inst->type != DECO_MOVE_COAL && inst->type != DECO_HIVE_MOVING)) continue;

        if (inst->state.movePlat.playerOnPlat) {
            result.deltaX = inst->state.movePlat.lastDeltaX;
            result.deltaY = inst->state.movePlat.lastDeltaY;
            result.deltaZ = inst->state.movePlat.lastDeltaZ;
            result.onPlatform = true;
            result.overrideGroundPhysics = false;
            result.type = PLATFORM_COG;  // Use COG type for XYZ movement
            result.platform = inst;
            return result;
        }
    }

    // Hanging platforms: carrying the player was disabled (rotation math was buggy); they still spin visually.

    // Moving rocks
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || inst->type != DECO_MOVING_ROCK) continue;

        if (inst->state.movingRock.playerOnPlat) {
            result.deltaX = inst->state.movingRock.lastDeltaX;
            result.deltaY = inst->state.movingRock.lastDeltaY;
            result.deltaZ = inst->state.movingRock.lastDeltaZ;
            result.onPlatform = true;
            result.overrideGroundPhysics = false;
            result.type = PLATFORM_COG;  // Use COG type for XYZ movement
            result.platform = inst;
            return result;
        }
    }

    return result;
}

// Decoration wall push-out
// excludeIndex: set to decoration index to skip (for enemies), or -1 for player
static inline bool map_check_deco_walls_ex(MapRuntime* map,
    float px, float py, float pz, float radius, float playerHeight,
    float* outPushX, float* outPushZ, int excludeIndex) {

    // Clear FPU exception state; earlier trig/sqrt can leave it dirty and trip NOTIMPL
    uint32_t fcr31;
    __asm__ volatile("cfc1 %0, $31" : "=r"(fcr31));
    fcr31 |= (1 << 24);  // Set FS bit (Flush denormalized results to zero)
    fcr31 &= ~(0x1F << 7);  // Clear all exception enable bits
    fcr31 &= ~(0x3F << 2);  // Clear all cause bits
    fcr31 &= ~(1 << 17);    // Clear cause bit for unimplemented operation
    __asm__ volatile("ctc1 %0, $31" : : "r"(fcr31));

    *outPushX = 0.0f;
    *outPushZ = 0.0f;
    bool collided = false;
    const float cullDist = COLLISION_CULL_DISTANCE;

    for (int i = 0; i < map->decoCount; i++) {
        if (i == excludeIndex) continue;
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || !inst->initialized || inst->type == DECO_NONE) continue;

        // Skip trigger-only volumes
        if (inst->type == DECO_DAMAGECOLLISION || inst->type == DECO_DAMAGECUBE_LIGHT ||
            inst->type == DECO_BOLT || inst->type == DECO_TRANSITIONCOLLISION ||
            inst->type == DECO_PAIN_TUBE || inst->type == DECO_LAVAFLOOR || inst->type == DECO_LAVAFALLS ||
            inst->type == DECO_CHECKPOINT || inst->type == DECO_LIGHT_TRIGGER || inst->type == DECO_FOGCOLOR ||
            inst->type == DECO_LIGHT_TRIGGER_PERMANENT || inst->type == DECO_LEVEL3_STREAM || inst->type == DECO_CS_2 || inst->type == DECO_CS_3 ||
            inst->type == DECO_LEVEL_TRANSITION) continue;

        // Lasers are hazards: player passes through and takes damage
        if (inst->type == DECO_LASERWALL || inst->type == DECO_LASER || inst->type == DECO_MOVING_LASER) continue;

        // Cog handles its own collision
        if (inst->type == DECO_COG) continue;

        // Conveyor frame walls caused teleport bugs; the belt's ground is handled in map_get_deco_ground_height
        if (inst->type == DECO_CONVEYERLARGE) continue;

        // Destroyed turrets have no collision
        if (inst->type == DECO_TURRET && inst->state.turret.isDead) continue;
        if (inst->type == DECO_TURRET_PULSE && inst->state.pulseTurret.isDead) continue;
        if (inst->type == DECO_DROID_SEC && inst->state.droid.isDead) continue;
        if ((inst->type == DECO_SLIME || inst->type == DECO_SLIME_LAVA) && inst->state.slime.isDying) continue;

        // Distance cull
        float dx = px - inst->posX;
        float dz = pz - inst->posZ;
        float distSq = dx*dx + dz*dz;
        // Conveyor belts use scaled cull distance based on their dimensions
        if (inst->type == DECO_CONVEYERLARGE) {
            float maxScale = inst->scaleX > inst->scaleZ ? inst->scaleX : inst->scaleZ;
            float scaledCull = cullDist * maxScale * 2.0f;
            if (distSq > scaledCull*scaledCull) continue;
        } else if (inst->type != DECO_HOTPIPE && distSq > cullDist*cullDist) continue;

        DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
        if (!decoType || !collision_mesh_is_valid(decoType->collision)) continue;

        // HOTPIPE collision needs a Z offset to line up with the model
        float collisionOffZ = (inst->type == DECO_HOTPIPE) ? -64.0f : 0.0f;
        float pushX = 0.0f, pushZ = 0.0f;
        bool hit = collision_check_walls_rotated(decoType->collision,
            px, py, pz, radius, playerHeight,
            inst->posX, inst->posY, inst->posZ + collisionOffZ,
            inst->scaleX, inst->scaleY, inst->scaleZ,
            inst->rotY,
            &pushX, &pushZ);

        if (hit) {
            *outPushX += pushX;
            *outPushZ += pushZ;
            collided = true;
        }
    }

    return collided;
}

// Convenience wrapper for player (no exclusion)
static inline bool map_check_deco_walls(MapRuntime* map,
    float px, float py, float pz, float radius, float playerHeight,
    float* outPushX, float* outPushZ) {
    return map_check_deco_walls_ex(map, px, py, pz, radius, playerHeight, outPushX, outPushZ, -1);
}

// Get ground height from decoration collision meshes (for standing on top)
// excludeIndex: set to decoration index to skip (for enemies), or -1 for player
static inline float map_get_deco_ground_height_ex(MapRuntime* map,
    float px, float py, float pz, int excludeIndex) {

    float bestY = INVALID_GROUND_Y;
    const float cullDist = COLLISION_CULL_DISTANCE;

    for (int i = 0; i < map->decoCount; i++) {
        if (i == excludeIndex) continue;
        DecoInstance* inst = &map->decorations[i];
        if (!inst->active || !inst->initialized || inst->type == DECO_NONE) continue;

        // Skip trigger-only volumes
        if (inst->type == DECO_DAMAGECOLLISION || inst->type == DECO_DAMAGECUBE_LIGHT ||
            inst->type == DECO_BOLT || inst->type == DECO_TRANSITIONCOLLISION ||
            inst->type == DECO_PAIN_TUBE || inst->type == DECO_LAVAFLOOR || inst->type == DECO_LAVAFALLS ||
            inst->type == DECO_CHECKPOINT || inst->type == DECO_LIGHT_TRIGGER || inst->type == DECO_FOGCOLOR ||
            inst->type == DECO_LIGHT_TRIGGER_PERMANENT || inst->type == DECO_LEVEL3_STREAM || inst->type == DECO_CS_2 || inst->type == DECO_CS_3 ||
            inst->type == DECO_LEVEL_TRANSITION) continue;

        // Lasers aren't ground
        if (inst->type == DECO_LASERWALL || inst->type == DECO_LASER || inst->type == DECO_MOVING_LASER) continue;

        // Cog handles its own collision
        if (inst->type == DECO_COG) continue;

        // Destroyed turrets have no collision
        if (inst->type == DECO_TURRET && inst->state.turret.isDead) continue;
        if (inst->type == DECO_TURRET_PULSE && inst->state.pulseTurret.isDead) continue;
        if (inst->type == DECO_DROID_SEC && inst->state.droid.isDead) continue;
        if ((inst->type == DECO_SLIME || inst->type == DECO_SLIME_LAVA) && inst->state.slime.isDying) continue;

        // Distance cull
        float dx = px - inst->posX;
        float dz = pz - inst->posZ;
        float distSq = dx*dx + dz*dz;
        // Conveyor belts use scaled cull distance based on their dimensions
        if (inst->type == DECO_CONVEYERLARGE) {
            float maxScale = inst->scaleX > inst->scaleZ ? inst->scaleX : inst->scaleZ;
            float scaledCull = cullDist * maxScale * 2.0f;
            if (distSq > scaledCull*scaledCull) continue;
        } else if (inst->type != DECO_HOTPIPE && distSq > cullDist*cullDist) continue;

        DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
        if (!decoType || !collision_mesh_is_valid(decoType->collision)) continue;

        // HOTPIPE collision needs a Z offset to line up with the model
        float collisionOffZ = (inst->type == DECO_HOTPIPE) ? -64.0f : 0.0f;

        // Conveyor: belt collision only. The frame's bottom face (Y=-0.1) let players clip under the belt from the side.
        float groundY;
        if (inst->type == DECO_CONVEYERLARGE) {
            if (map->conveyorBeltLoaded && map->conveyorBeltCollision) {
                groundY = collision_get_ground_height_rotated(map->conveyorBeltCollision,
                    px, py, pz,
                    inst->posX, inst->posY, inst->posZ,
                    inst->scaleX, inst->scaleY, inst->scaleZ,
                    inst->rotY);
            } else {
                groundY = INVALID_GROUND_Y;
            }
        } else {
            groundY = collision_get_ground_height_rotated(decoType->collision,
                px, py, pz,
                inst->posX, inst->posY, inst->posZ + collisionOffZ,
                inst->scaleX, inst->scaleY, inst->scaleZ,
                inst->rotY);
        }

        // For ROUNDBUTTON: check button top collision (which moves down when pressed)
        if (inst->type == DECO_ROUNDBUTTON && inst->initialized &&
            map->buttonTopLoaded && map->buttonTopCollision) {
            // Button top is offset downward by pressDepth
            float topY = inst->posY - inst->state.button.pressDepth;
            float topGroundY = collision_get_ground_height_rotated(map->buttonTopCollision,
                px, py, pz,
                inst->posX, topY, inst->posZ,
                inst->scaleX, inst->scaleY, inst->scaleZ,
                inst->rotY);
            // Use the higher of bottom or top collision
            if (topGroundY > groundY) {
                groundY = topGroundY;
            }
        }

        // For SIGN: apply tilt offset to ground height based on X position
        if (inst->type == DECO_SIGN && groundY > INVALID_GROUND_Y) {
            float signDx = px - inst->posX;
            // Height offset: sin(tilt) * X distance from center
            float tiltOffset = sinf(inst->state.sign.tilt) * signDx;
            groundY += tiltOffset;
        }

        if (groundY > bestY) {
            bestY = groundY;
        }
    }

    return bestY;
}

// Convenience wrapper for player (no exclusion)
static inline float map_get_deco_ground_height(MapRuntime* map,
    float px, float py, float pz) {
    return map_get_deco_ground_height_ex(map, px, py, pz, -1);
}

// Decoration management

// Clear all decorations (for level restart)
static inline void map_clear_decorations(MapRuntime* map) {
    if (map == NULL) return;
    // Clean up per-instance skeletons, animations, and patrol points before clearing
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* inst = &map->decorations[i];

        if (inst->hasOwnSkeleton) {
            for (int j = 0; j < inst->animCount; j++) {
                t3d_anim_destroy(&inst->anims[j]);
            }
            t3d_skeleton_destroy(&inst->skeleton);
            inst->hasOwnSkeleton = false;
            inst->animCount = 0;
        }

        if (inst->type == DECO_RAT && inst->state.rat.patrolPoints != NULL) {
            free(inst->state.rat.patrolPoints);
            inst->state.rat.patrolPoints = NULL;
        }

        if (inst->type == DECO_BULLDOZER && inst->state.bulldozer.patrolPoints != NULL) {
            free(inst->state.bulldozer.patrolPoints);
            inst->state.bulldozer.patrolPoints = NULL;
        }

        // Models are shared; just deactivate
        inst->active = false;
        inst->initialized = false;
    }
    map->decoCount = 0;
    map->nextDecoId = 0;
}

static inline int map_add_decoration(MapRuntime* map, DecoType type,
    float x, float y, float z, float rotY,
    float scaleX, float scaleY, float scaleZ) {
    if (map->decoCount >= MAX_DECORATIONS) return -1;
    if (type >= DECO_TYPE_COUNT || type == DECO_NONE) return -1;

    // Load monitor screen model if placing MONITORTABLE and not already loaded
    if (type == DECO_MONITORTABLE && !map->monitorScreenLoaded) {
        map->monitorScreenModel = t3d_model_load("rom:/MonitorScreen.t3dm");
        DECO_DEBUG("MonitorTable placed at (%.1f, %.1f, %.1f), screen model: %p\n", x, y, z, (void*)map->monitorScreenModel);
        map->monitorScreenLoaded = true;
    }

    DecoInstance* inst = &map->decorations[map->decoCount];
    inst->type = type;
    inst->posX = x;
    inst->posY = y;
    inst->posZ = z;
    inst->rotX = 0.0f;
    inst->rotY = rotY;
    inst->rotZ = 0.0f;
    inst->scaleX = scaleX;
    inst->scaleY = scaleY;
    inst->scaleZ = scaleZ;
    inst->active = true;
    inst->initialized = false;
    inst->id = map->nextDecoId++;
    inst->activationId = 0;  // Must be set by caller if needed

    memset(&inst->state, 0, sizeof(DecoState));
    inst->hasOwnSkeleton = false;
    inst->animCount = 0;
    memset(&inst->skeleton, 0, sizeof(T3DSkeleton));

    return map->decoCount++;
}

static inline int map_add_decoration_patrol(MapRuntime* map, DecoType type,
    float x, float y, float z, float rotY,
    float scaleX, float scaleY, float scaleZ, const T3DVec3* patrolPoints, int patrolCount) {
    if (map->decoCount >= MAX_DECORATIONS) return -1;
    if (type >= DECO_TYPE_COUNT || type == DECO_NONE) return -1;

    DecoInstance* inst = &map->decorations[map->decoCount];
    inst->type = type;
    inst->posX = x;
    inst->posY = y;
    inst->posZ = z;
    inst->rotX = 0.0f;
    inst->rotY = rotY;
    inst->rotZ = 0.0f;
    inst->scaleX = scaleX;
    inst->scaleY = scaleY;
    inst->scaleZ = scaleZ;
    inst->active = true;
    inst->initialized = false;
    inst->id = map->nextDecoId++;
    inst->activationId = 0;

    memset(&inst->state, 0, sizeof(DecoState));
    inst->hasOwnSkeleton = false;
    inst->animCount = 0;
    memset(&inst->skeleton, 0, sizeof(T3DSkeleton));

    // Copy patrol points (source may be static const)
    if (type == DECO_RAT && patrolPoints != NULL && patrolCount > 0) {
        inst->state.rat.patrolPoints = malloc(sizeof(T3DVec3) * patrolCount);
        memcpy(inst->state.rat.patrolPoints, patrolPoints, sizeof(T3DVec3) * patrolCount);
        inst->state.rat.patrolPointCount = patrolCount;
        inst->state.rat.currentPatrolIndex = 0;
        debugf("Patrol route attached to rat: %d points\n", patrolCount);
    }

    if (type == DECO_BULLDOZER && patrolPoints != NULL && patrolCount > 0) {
        inst->state.bulldozer.patrolPoints = malloc(sizeof(T3DVec3) * patrolCount);
        memcpy(inst->state.bulldozer.patrolPoints, patrolPoints, sizeof(T3DVec3) * patrolCount);
        inst->state.bulldozer.patrolPointCount = patrolCount;
        inst->state.bulldozer.currentPatrolIndex = 0;
        debugf("Patrol route attached to bulldozer: %d points\n", patrolCount);
    }

    return map->decoCount++;
}

static inline void map_remove_decoration(MapRuntime* map, int index) {
    if (index < 0 || index >= map->decoCount) return;
    DecoInstance* inst = &map->decorations[index];
    if (inst->type == DECO_RAT && inst->state.rat.patrolPoints != NULL) {
        free(inst->state.rat.patrolPoints);
        inst->state.rat.patrolPoints = NULL;
    }
    if (inst->type == DECO_BULLDOZER && inst->state.bulldozer.patrolPoints != NULL) {
        free(inst->state.bulldozer.patrolPoints);
        inst->state.bulldozer.patrolPoints = NULL;
    }
    map->decorations[index].active = false;
    map->decorations[index].type = DECO_NONE;
}

// Print all decorations as copyable code
static inline void map_print_all_decorations(MapRuntime* map) {
    // Must match DecoType enum order
    const char* typeNames[] = {
        "DECO_BARREL",
        "DECO_RAT",
        "DECO_BOLT",
        "DECO_IBEAM",
        "DECO_ROCK",
        "DECO_DOORCOLLIDER",
        "DECO_PLAYERSPAWN",
        "DECO_DAMAGECOLLISION",
        "DECO_ELEVATOR",
        "DECO_SIGN",
        "DECO_TRANSITIONCOLLISION",
        "DECO_PATROLPOINT",
        "DECO_SLIME",
        "DECO_SLIME_LAVA",
        "DECO_OILPUDDLE",
        "DECO_COG",
        "DECO_SPIKE",
        "DECO_ROUNDBUTTON",
        "DECO_CONVEYERLARGE",
        "DECO_LASERWALL",
        "DECO_LASERWALLOFF",
        "DECO_FAN",
        "DECO_DIALOGUETRIGGER",
        "DECO_TOXICPIPE",
        "DECO_TOXICRUNNING",
        "DECO_CACTUS",
        "DECO_INTERACTTRIGGER",
        "DECO_JUKEBOX",
        "DECO_MONITORTABLE",
        "DECO_DISCOBALL",
        "DECO_BULLDOZER",
        "DECO_LEVEL3_STREAM",
        "DECO_LEVEL3_WATERLEVEL",
        "DECO_TORSO_PICKUP",
        "DECO_HANGING_L",
        "DECO_HANGING_S",
        "DECO_LASER",
        "DECO_PAIN_TUBE",
        "DECO_CHARGEPAD",
        "DECO_TURRET",
        "DECO_DROID_SEC",
        "DECO_DROID_BULLET",
        "DECO_FAN2",
        "DECO_LAVAFLOOR",
        "DECO_LAVAFALLS",
        "DECO_GRINDER",
        "DECO_CUTSCENE_FALLOFF",
        "DECO_SINK_PLAT",
        "DECO_SPINNER",
        "DECO_MOVE_PLAT",
        "DECO_HOTPIPE",
        "DECO_CHECKPOINT",
        "DECO_MOVE_COAL",
        "DECO_LIGHT",
        "DECO_LIGHT_NOMAP",
        "DECO_LIGHT_TRIGGER",
        "DECO_MOVING_ROCK",
        "DECO_FOGCOLOR",
        "DECO_LIGHT_TRIGGER_PERMANENT",
        "DECO_FLOATING_ROCK",
        "DECO_FLOATING_ROCK2",
        "DECO_SPIN_ROCK",
        "DECO_SPIN_ROCK2",
        "DECO_TURRET_PULSE",
        "DECO_LAVA_RIVER",
        "DECO_SCREWG",
        "DECO_DAMAGECUBE_LIGHT",
        "DECO_MOVING_LASER",
        "DECO_HIVE_MOVING",
        "DECO_STAGE7",
        "DECO_CS_2",
        "DECO_LEVEL_TRANSITION",
        "DECO_CS_3",
        "DECO_NONE",
    };

    // Count active decorations (excluding patrol points)
    int activeCount = 0;
    for (int i = 0; i < map->decoCount; i++) {
        if (map->decorations[i].active && map->decorations[i].type != DECO_NONE &&
            map->decorations[i].type != DECO_PATROLPOINT) {
            activeCount++;
        }
    }

    // Collect patrol points for rats
    int patrolRouteId = 0;

    debugf("\n// ========== COPY TO LEVEL FILE ==========\n");

    // First pass: Print patrol route arrays
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* d = &map->decorations[i];
        if (!d->active || d->type != DECO_RAT) continue;
        if (d->state.rat.patrolPointCount == 0 || d->state.rat.patrolPoints == NULL) continue;

        debugf("static const T3DVec3 rat_patrol_route_%d[] = {\n", patrolRouteId);
        for (int p = 0; p < d->state.rat.patrolPointCount; p++) {
            T3DVec3* pt = &d->state.rat.patrolPoints[p];
            DECO_DEBUG("    {{%.1ff, %.1ff, %.1ff}},\n", pt->v[0], pt->v[1], pt->v[2]);
        }
        debugf("};\n\n");

        // Stash the route id in animTimeOffset for the second pass (it's random anyway)
        d->state.rat.animTimeOffset = (float)patrolRouteId;
        patrolRouteId++;
    }

    // Second pass: Print decorations
    debugf(".decorations = {\n");
    patrolRouteId = 0;
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* d = &map->decorations[i];
        if (!d->active || d->type == DECO_NONE || d->type == DECO_PATROLPOINT) continue;
        const char* typeName = (d->type < DECO_TYPE_COUNT) ? typeNames[d->type] : "DECO_BARREL";

        if (d->type == DECO_RAT && d->state.rat.patrolPointCount > 0 && d->state.rat.patrolPoints != NULL) {
            int routeId = (int)d->state.rat.animTimeOffset;
            debugf("    { .type = %s, .x = %.1ff, .y = %.1ff, .z = %.1ff, .rotY = %.2ff,\n",
                typeName, d->posX, d->posY, d->posZ, d->rotY);
            debugf("      .scaleX = %.2ff, .scaleY = %.2ff, .scaleZ = %.2ff,\n",
                d->scaleX, d->scaleY, d->scaleZ);
            debugf("      .patrolPoints = rat_patrol_route_%d, .patrolPointCount = %d },\n",
                routeId, d->state.rat.patrolPointCount);
        } else {
            // Normal decoration (short syntax)
            debugf("    { %s, %.1ff, %.1ff, %.1ff, %.2ff, %.2ff, %.2ff, %.2ff },",
                typeName,
                d->posX, d->posY, d->posZ,
                d->rotY,
                d->scaleX, d->scaleY, d->scaleZ);

            if (d->type == DECO_TRANSITIONCOLLISION) {
                debugf("  // TO: Level %d, Spawn %d",
                    d->state.transition.targetLevel,
                    d->state.transition.targetSpawn);
            }
            debugf("\n");
        }
    }
    debugf("},\n");
    debugf(".decorationCount = %d,\n", activeCount);
    debugf("// ========== END COPY ==========\n\n");
}

// Behavior implementations

// Rat
static void rat_init(DecoInstance* inst, MapRuntime* map) {
    inst->state.rat.moveDir = ((float)(rand() % 628) / 100.0f) - 3.14f;
    inst->state.rat.moveTimer = 1.0f + (rand() % 30) / 10.0f;
    inst->state.rat.attackCooldown = 0.0f;
    inst->state.rat.isAggro = false;
    inst->state.rat.velY = 0.0f;
    inst->state.rat.isGrounded = false;
    inst->state.rat.currentAnim = RAT_IDLE_ANIM;
    inst->state.rat.pauseTimer = 0.5f;  // Brief pause on spawn to settle and detect ground
    inst->state.rat.isPouncing = false;
    inst->state.rat.pounceTimer = 0.0f;
    inst->state.rat.pounceVelX = 0.0f;
    inst->state.rat.pounceVelZ = 0.0f;
    inst->state.rat.pounceCooldown = 0.0f;
    // patrolPoints are set by map_add_decoration_patrol; leave them

    inst->state.rat.spawnX = inst->posX;
    inst->state.rat.spawnY = inst->posY;
    inst->state.rat.spawnZ = inst->posZ;
    inst->state.rat.spawnRotY = inst->rotY;

    // No per-instance skeleton in demo mode (file handle exhaustion)
    extern bool g_demoMode;
    extern bool g_replayMode;
    if (g_demoMode || g_replayMode) {
        inst->hasOwnSkeleton = false;
        inst->animCount = 0;
        // Zero it so skeleton_is_valid() doesn't trust garbage
        memset(&inst->skeleton, 0, sizeof(T3DSkeleton));
        return;
    }

    DecoTypeRuntime* ratType = map_get_deco_type(map, DECO_RAT);
    if (ratType && ratType->model && ratType->hasSkeleton) {
        inst->skeleton = t3d_skeleton_create(ratType->model);
        inst->hasOwnSkeleton = true;
        inst->animCount = 0;

        uint32_t animCount = t3d_model_get_animation_count(ratType->model);
        if (animCount > 0) {
            T3DChunkAnim* animChunks[animCount];
            uint32_t toLoad = animCount < MAX_DECO_ANIMS ? animCount : MAX_DECO_ANIMS;
            t3d_model_get_animations(ratType->model, animChunks);

            for (uint32_t i = 0; i < toLoad; i++) {
                T3DAnim anim = t3d_anim_create(ratType->model, animChunks[i]->name);
                t3d_anim_attach(&anim, &inst->skeleton);
                t3d_anim_set_looping(&anim, true);
                t3d_anim_set_playing(&anim, true);
                inst->anims[inst->animCount++] = anim;
            }
        }
    }
}

static void rat_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // Distance to player, used for all range checks
    float dx = map->playerX - inst->posX;
    float dz = map->playerZ - inst->posZ;
    float distToPlayer = sqrtf(dx*dx + dz*dz);

    if (inst->state.rat.pounceCooldown > 0) {
        inst->state.rat.pounceCooldown -= deltaTime;
    }

    if (distToPlayer < RAT_AGGRO_RANGE) {
        inst->state.rat.isAggro = true;
    } else if (distToPlayer > RAT_DEAGGRO_RANGE) {
        inst->state.rat.isAggro = false;
    }

    bool inAttackRange = (distToPlayer < RAT_ATTACK_RANGE);
    bool inPounceRange = (distToPlayer < RAT_POUNCE_RANGE && distToPlayer > RAT_POUNCE_MIN_RANGE);
    float moveX = 0.0f, moveZ = 0.0f;

    if (inst->state.rat.isPouncing) {
        inst->state.rat.pounceTimer -= deltaTime;

        if (inst->state.rat.pounceTimer <= 0) {
            inst->state.rat.isPouncing = false;
            inst->state.rat.pounceCooldown = RAT_POUNCE_COOLDOWN;
            inst->state.rat.pounceVelX = 0.0f;
            inst->state.rat.pounceVelZ = 0.0f;
        } else {
            inst->state.rat.currentAnim = RAT_POUNCE_ANIM;
            moveX = inst->state.rat.pounceVelX * deltaTime;
            moveZ = inst->state.rat.pounceVelZ * deltaTime;
        }
    } else if (inst->state.rat.isAggro) {
        if (inPounceRange && inst->state.rat.pounceCooldown <= 0 && inst->state.rat.isGrounded && distToPlayer > 1.0f) {
            inst->state.rat.isPouncing = true;
            inst->state.rat.pounceTimer = RAT_POUNCE_DURATION;

            float pounceSpeed = RAT_POUNCE_DISTANCE / RAT_POUNCE_DURATION;
            inst->state.rat.pounceVelX = (dx / distToPlayer) * pounceSpeed;
            inst->state.rat.pounceVelZ = (dz / distToPlayer) * pounceSpeed;

            inst->rotY = atan2f(-dx, dz);
            inst->state.rat.currentAnim = RAT_POUNCE_ANIM;

            // Move this frame too
            moveX = inst->state.rat.pounceVelX * deltaTime;
            moveZ = inst->state.rat.pounceVelZ * deltaTime;
        } else if (inAttackRange && inst->state.rat.attackCooldown <= 0) {
            // Attack in place
            inst->state.rat.currentAnim = RAT_ATTACK_ANIM;
            inst->rotY = atan2f(-dx, dz);
        } else if (!inAttackRange && distToPlayer > 1.0f) {
            inst->state.rat.currentAnim = RAT_WALK_ANIM;
            float speed = RAT_WALK_SPEED * deltaTime;
            moveX = (dx / distToPlayer) * speed;
            moveZ = (dz / distToPlayer) * speed;
            inst->rotY = atan2f(-dx, dz);
        } else if (inAttackRange) {
            // In range but on cooldown: wait
            inst->state.rat.currentAnim = RAT_IDLE_ANIM;
            inst->rotY = atan2f(-dx, dz);
        }
    } else {
        // Patrol / wander

        if (inst->state.rat.pauseTimer > 0.0f) {
            inst->state.rat.pauseTimer -= deltaTime;
            inst->state.rat.currentAnim = RAT_IDLE_ANIM;
            moveX = 0.0f;
            moveZ = 0.0f;
        } else if (inst->state.rat.patrolPoints != NULL && inst->state.rat.patrolPointCount > 1) {
            inst->state.rat.currentAnim = RAT_WALK_ANIM;

            T3DVec3* target = &inst->state.rat.patrolPoints[inst->state.rat.currentPatrolIndex];

            float dx = target->v[0] - inst->posX;
            float dz = target->v[2] - inst->posZ;
            float distToTarget = sqrtf(dx*dx + dz*dz);

            // Reached the point: pause, then head to the next
            if (distToTarget < 5.0f) {
                inst->state.rat.currentPatrolIndex = (inst->state.rat.currentPatrolIndex + 1) % inst->state.rat.patrolPointCount;
                inst->state.rat.pauseTimer = 1.0f;
                moveX = 0.0f;
                moveZ = 0.0f;
            } else {
                float speed = RAT_PATROL_SPEED * deltaTime;
                moveX = (dx / distToTarget) * speed;
                moveZ = (dz / distToTarget) * speed;
                inst->rotY = atan2f(-dx, dz);
            }
        } else {
            // No patrol points: random wander
            inst->state.rat.currentAnim = RAT_WALK_ANIM;

            inst->state.rat.moveTimer -= deltaTime;
            if (inst->state.rat.moveTimer <= 0.0f) {
                inst->state.rat.pauseTimer = 1.0f;
                inst->state.rat.moveDir = ((float)(rand() % 628) / 100.0f) - 3.14f;
                inst->state.rat.moveTimer = 1.0f + (rand() % 30) / 10.0f;
            }

            float speed = RAT_PATROL_SPEED * deltaTime;
            float dx = sinf(inst->state.rat.moveDir);
            float dz = -cosf(inst->state.rat.moveDir);  // Negative to match coordinate system
            moveX = dx * speed;
            moveZ = dz * speed;
            inst->rotY = atan2f(-dx, dz);
        }
    }

    // Cliff detection - prevent walking off ledges (but pounces commit regardless)
    if (!inst->state.rat.isPouncing && (moveX != 0.0f || moveZ != 0.0f) && map->mapLoader) {
        float nextX = inst->posX + moveX;
        float nextZ = inst->posZ + moveZ;
        float currentGroundY = maploader_get_ground_height(map->mapLoader, inst->posX, inst->posY, inst->posZ);
        float nextGroundY = maploader_get_ground_height(map->mapLoader, nextX, inst->posY, nextZ);

        if (currentGroundY > INVALID_GROUND_Y && nextGroundY > INVALID_GROUND_Y) {
            if (currentGroundY - nextGroundY > RAT_MAX_STEP_DOWN) {
                moveX = 0.0f;
                moveZ = 0.0f;
                if (!inst->state.rat.isAggro) {
                    inst->state.rat.currentAnim = RAT_IDLE_ANIM;
                }
            }
        }
    }

    inst->posX += moveX;
    inst->posZ += moveZ;

    inst->state.rat.velY -= map->gravity;
    inst->posY += inst->state.rat.velY;

    if (map->mapLoader) {
        // Own index, to exclude self from deco collision
        int myIndex = (int)(inst - map->decorations);
        if (myIndex < 0 || myIndex >= map->decoCount) {
            myIndex = -1;
        }

        float pushX = 0.0f, pushZ = 0.0f;
        if (maploader_check_walls(map->mapLoader, inst->posX, inst->posY, inst->posZ,
            map->enemyRadius, map->enemyHeight, &pushX, &pushZ)) {
            inst->posX += pushX;
            inst->posZ += pushZ;
        }

        // Decoration walls (barrels etc.)
        float decoPushX = 0.0f, decoPushZ = 0.0f;
        if (map_check_deco_walls_ex(map, inst->posX, inst->posY, inst->posZ,
            map->enemyRadius, map->enemyHeight, &decoPushX, &decoPushZ, myIndex)) {
            inst->posX += decoPushX;
            inst->posZ += decoPushZ;
        }

        inst->state.rat.isGrounded = false;
        float groundY = maploader_get_ground_height(map->mapLoader, inst->posX, inst->posY, inst->posZ);

        // Decoration ground, excluding self
        float decoGroundY = map_get_deco_ground_height_ex(map, inst->posX, inst->posY, inst->posZ, myIndex);
        if (decoGroundY > groundY) {
            groundY = decoGroundY;
        }

        if (groundY > INVALID_GROUND_Y && inst->state.rat.velY <= 0 && inst->posY <= groundY + 1.0f) {
            inst->posY = groundY;
            inst->state.rat.velY = 0.0f;
            inst->state.rat.isGrounded = true;
        }

        // Fell off the map: respawn
        if (inst->posY < -500.0f) {
            inst->posX = inst->state.rat.spawnX;
            inst->posY = inst->state.rat.spawnY;
            inst->posZ = inst->state.rat.spawnZ;
            inst->rotY = inst->state.rat.spawnRotY;
            inst->state.rat.velY = 0.0f;
            inst->state.rat.isGrounded = false;
            inst->state.rat.moveDir = inst->state.rat.spawnRotY;
            inst->state.rat.isAggro = false;
            inst->state.rat.isPouncing = false;
            inst->state.rat.pounceTimer = 0.0f;
            inst->state.rat.pauseTimer = 0.5f;
            inst->state.rat.currentPatrolIndex = 0;
            return;
        }
    }

    if (inst->hasOwnSkeleton && inst->animCount > inst->state.rat.currentAnim) {
        t3d_anim_update(&inst->anims[inst->state.rat.currentAnim], deltaTime);
        if (skeleton_is_valid(&inst->skeleton)) {
            t3d_skeleton_update(&inst->skeleton);
        }
    }

    if (inst->state.rat.attackCooldown > 0) {
        inst->state.rat.attackCooldown -= deltaTime;
    }
}

static void rat_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map; (void)px; (void)py; (void)pz;

    extern bool player_is_dead(void);
    if (player_is_dead()) {
        return;
    }

    // Damage only lands late in the attack anim
    if (inst->state.rat.currentAnim == RAT_ATTACK_ANIM && inst->hasOwnSkeleton && inst->animCount > RAT_ATTACK_ANIM) {
        T3DAnim* attackAnim = &inst->anims[RAT_ATTACK_ANIM];
        if (attackAnim->animRef != NULL) {
            float animProgress = attackAnim->time / attackAnim->animRef->duration;

            if (animProgress >= RAT_ATTACK_DAMAGE_THRESHOLD && inst->state.rat.attackCooldown <= 0) {
                DECO_DEBUG("Rat %d attacked player! (anim: %.2f)\n", inst->id, animProgress);
                inst->state.rat.attackCooldown = RAT_ATTACK_COOLDOWN;
                extern void player_take_damage(int damage);
                player_take_damage(1);
            }
        }
    }
    if (inst->state.rat.currentAnim == RAT_POUNCE_ANIM && inst->hasOwnSkeleton && inst->animCount > RAT_POUNCE_ANIM) {
        T3DAnim* attackAnim = &inst->anims[RAT_POUNCE_ANIM];
        if (attackAnim->animRef != NULL) {
            float animProgress = attackAnim->time / attackAnim->animRef->duration;

            if (animProgress >= RAT_ATTACK_DAMAGE_THRESHOLD && inst->state.rat.attackCooldown <= 0) {
                DECO_DEBUG("Rat %d attacked player! (anim: %.2f)\n", inst->id, animProgress);
                inst->state.rat.attackCooldown = RAT_POUNCE_COOLDOWN;
                extern void player_take_damage(int damage);
                player_take_damage(1);
            }
        }
    }
}

// Player spawn
// Snap to ground so the player doesn't hover at level start
static void playerspawn_init(DecoInstance* inst, MapRuntime* map) {
    if (!map || !map->mapLoader) return;

    float groundY = maploader_get_ground_height(map->mapLoader, inst->posX, inst->posY + 50.0f, inst->posZ);
    if (groundY > -9000.0f) {
        // Small offset for the feet
        inst->posY = groundY + 2.0f;
        debugf("PlayerSpawn snapped to ground: Y=%.1f\n", inst->posY);
    }
}

// Bolt
static void bolt_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.bolt.collected = false;
    inst->state.bolt.spinAngle = 0.0f;
    // saveIndex/levelId are set by level_load before this runs; leave them
}

static void bolt_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    if (!inst->state.bolt.collected) {
        inst->state.bolt.spinAngle += 3.0f * deltaTime;
        inst->rotY = inst->state.bolt.spinAngle;

        // Magnet toward the player when close
        float dx = map->playerX - inst->posX;
        float dy = map->playerY - inst->posY;
        float dz = map->playerZ - inst->posZ;
        float distSq = dx * dx + dy * dy + dz * dz;
        float magnetRange = 80.0f;  // Start pulling at this distance

        if (distSq < magnetRange * magnetRange && distSq > 1.0f) {
            float dist = sqrtf(distSq);
            float pullStrength = (1.0f - dist / magnetRange) * 150.0f * deltaTime;
            inst->posX += (dx / dist) * pullStrength;
            inst->posY += (dy / dist) * pullStrength;
            inst->posZ += (dz / dist) * pullStrength;
        }
    }
}

// SFX channels start at 2 (channels 0-1 reserved for stereo music)
#define SFX_CHANNEL_START 2
#define SFX_CHANNEL_COUNT 6  // Channels 2-7
static int sfxChannel = SFX_CHANNEL_START;

extern void game_on_bolt_collected(int levelId, int boltIndex);

static void bolt_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map; (void)px; (void)py; (void)pz;
    if (!inst->state.bolt.collected) {
        inst->state.bolt.collected = true;

        game_spawn_spark_particles(inst->posX, inst->posY, inst->posZ, 16);

        if (inst->state.bolt.saveIndex >= 0 && inst->state.bolt.levelId >= 0) {
            game_on_bolt_collected(inst->state.bolt.levelId, inst->state.bolt.saveIndex);
        }

        inst->active = false;
        wav64_play(&sfxBoltCollect, sfxChannel);
        sfxChannel = SFX_CHANNEL_START + ((sfxChannel - SFX_CHANNEL_START + 1) % SFX_CHANNEL_COUNT);
        debugf("Bolt %d (save idx %d, level %d) collected!\n",
            inst->id, inst->state.bolt.saveIndex, inst->state.bolt.levelId);
    }
}

// Golden screw
extern void game_on_screwg_collected(int levelId, int screwgIndex);

static void screwg_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.screwG.collected = false;
    inst->state.screwG.spinAngle = 0.0f;
    // saveIndex and levelId are set by level_load, preserve them
}

static void screwg_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    if (!inst->state.screwG.collected) {
        // Spins a bit faster than a bolt
        inst->state.screwG.spinAngle += 4.0f * deltaTime;
        inst->rotY = inst->state.screwG.spinAngle;

        // Stronger magnet than a bolt
        float dx = map->playerX - inst->posX;
        float dy = map->playerY - inst->posY;
        float dz = map->playerZ - inst->posZ;
        float distSq = dx * dx + dy * dy + dz * dz;
        float magnetRange = 100.0f;

        if (distSq < magnetRange * magnetRange && distSq > 1.0f) {
            float dist = sqrtf(distSq);
            float pullStrength = (1.0f - dist / magnetRange) * 180.0f * deltaTime;
            inst->posX += (dx / dist) * pullStrength;
            inst->posY += (dy / dist) * pullStrength;
            inst->posZ += (dz / dist) * pullStrength;
        }
    }
}

static void screwg_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map; (void)px; (void)py; (void)pz;
    if (!inst->state.screwG.collected) {
        inst->state.screwG.collected = true;

        game_spawn_spark_particles(inst->posX, inst->posY, inst->posZ, 24);

        if (inst->state.screwG.saveIndex >= 0 && inst->state.screwG.levelId >= 0) {
            game_on_screwg_collected(inst->state.screwG.levelId, inst->state.screwG.saveIndex);
        }

        inst->active = false;
        wav64_play(&sfxBoltCollect, sfxChannel);
        sfxChannel = SFX_CHANNEL_START + ((sfxChannel - SFX_CHANNEL_START + 1) % SFX_CHANNEL_COUNT);
        debugf("Golden Screw %d (save idx %d, level %d) collected!\n",
            inst->id, inst->state.screwG.saveIndex, inst->state.screwG.levelId);
    }
}

// Torso pickup
// For returning from the tutorial
extern int selectedLevelID;

// Player's torso model, loaded in game.c
extern T3DModel *torsoModel;

static void torsopickup_init(DecoInstance* inst, MapRuntime* map) {
    inst->state.torsoPickup.collected = false;
    inst->state.torsoPickup.spinAngle = 0.0f;
    inst->state.torsoPickup.bobOffset = 0.0f;
    inst->state.torsoPickup.bobPhase = (float)(inst->id % 100) * 0.1f;  // Randomize phase per instance
    inst->state.torsoPickup.demoIndex = 0;  // Default demo, can be set per-decoration
    inst->hasOwnSkeleton = false;
    inst->animCount = 0;

    // Borrow game.c's torsoModel (already loaded for the player)
    DecoTypeRuntime* decoType = map_get_deco_type(map, DECO_TORSO_PICKUP);
    if (decoType && torsoModel) {
        decoType->model = torsoModel;
        decoType->loaded = true;

        // No skeleton in demo mode (file handle exhaustion)
        extern bool g_demoMode;
        extern bool g_replayMode;
        if (g_demoMode || g_replayMode) {
            debugf("Torso pickup: skipping skeleton in demo mode\n");
        } else if (!decoType->hasSkeleton) {
            // Pose with torso_broken if present; t3d asserts on a missing anim
            T3DChunkAnim* animDef = t3d_model_get_animation(torsoModel, "torso_broken");
            if (animDef) {
                decoType->skeleton = t3d_skeleton_create(torsoModel);
                decoType->hasSkeleton = true;
                T3DAnim anim = t3d_anim_create(torsoModel, "torso_broken");
                if (anim.animRef && skeleton_is_valid(&decoType->skeleton)) {
                    t3d_anim_attach(&anim, &decoType->skeleton);
                    t3d_anim_set_time(&anim, 0.0f);
                    t3d_anim_update(&anim, 0.0f);
                    t3d_skeleton_update(&decoType->skeleton);
                    decoType->anims[0] = anim;
                    decoType->animCount = 1;
                    debugf("Torso pickup: using shared model with torso_broken pose\n");
                }
            } else {
                debugf("Torso pickup: torso_broken animation not found, using default pose\n");
            }
        }
    }
    debugf("Torso pickup initialized\n");
}

static void torsopickup_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    if (inst->state.torsoPickup.collected) return;

    inst->state.torsoPickup.spinAngle += 2.0f * deltaTime;
    inst->rotY = inst->state.torsoPickup.spinAngle;

    // Bob (slower than the spin)
    inst->state.torsoPickup.bobPhase += 2.5f * deltaTime;
    inst->state.torsoPickup.bobOffset = sinf(inst->state.torsoPickup.bobPhase) * 5.0f;

    // Weaker magnet than a bolt
    float dx = map->playerX - inst->posX;
    float dy = map->playerY - inst->posY;
    float dz = map->playerZ - inst->posZ;
    float distSq = dx * dx + dy * dy + dz * dz;
    float magnetRange = 60.0f;

    if (distSq < magnetRange * magnetRange && distSq > 1.0f) {
        float dist = sqrtf(distSq);
        float pullStrength = (1.0f - dist / magnetRange) * 100.0f * deltaTime;
        inst->posX += (dx / dist) * pullStrength;
        inst->posY += (dy / dist) * pullStrength;
        inst->posZ += (dz / dist) * pullStrength;
    }
}

// Tutorial only plays once per session
static bool g_torsoTutorialCompleted = false;

static void torsopickup_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map;
    if (inst->state.torsoPickup.collected) return;

    if (g_torsoTutorialCompleted) {
        inst->state.torsoPickup.collected = true;
        inst->active = false;
        debugf("Torso pickup: tutorial already completed, removing pickup\n");
        return;
    }

    inst->state.torsoPickup.collected = true;
    g_torsoTutorialCompleted = true;

    game_spawn_spark_particles(inst->posX, inst->posY, inst->posZ, 12);

    wav64_play(&sfxBoltCollect, sfxChannel);
    sfxChannel = SFX_CHANNEL_START + ((sfxChannel - SFX_CHANNEL_START + 1) % SFX_CHANNEL_COUNT);

    inst->active = false;

    debugf("Torso pickup collected! Starting tutorial demo\n");

    // Tutorial demo with dialogue, then the player comes back here with the torso
    demo_start_tutorial(TUTORIAL_TORSO, px, py, pz, selectedLevelID);
}

static void damagecollision_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    extern void player_take_damage(int damage);
    extern bool player_is_dead(void);

    if (!player_is_dead()) {
        player_take_damage(999);  // Instant death
    }
}

static void damagecube_light_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    extern void player_take_damage(int damage);
    extern bool player_is_dead(void);

    if (!player_is_dead()) {
        player_take_damage(1);  // Light damage
    }
}

// Moving laser
// Ping-pongs between start and target; 1 damage on contact

#define MOVING_LASER_DEFAULT_SPEED 60.0f  // Units per second

static void movinglaser_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.movePlat.startX = inst->posX;
    inst->state.movePlat.startY = inst->posY;
    inst->state.movePlat.startZ = inst->posZ;
    // All-zero target means unconfigured
    if (inst->state.movePlat.targetX == 0.0f &&
        inst->state.movePlat.targetY == 0.0f &&
        inst->state.movePlat.targetZ == 0.0f) {
        inst->state.movePlat.targetX = inst->posX;
        inst->state.movePlat.targetY = inst->posY;
        inst->state.movePlat.targetZ = inst->posZ;
    }
    inst->state.movePlat.progress = 0.0f;
    if (inst->state.movePlat.speed <= 0.0f) {
        inst->state.movePlat.speed = MOVING_LASER_DEFAULT_SPEED;
    }
    inst->state.movePlat.direction = 1;
    inst->state.movePlat.lastDeltaX = 0.0f;
    inst->state.movePlat.lastDeltaY = 0.0f;
    inst->state.movePlat.lastDeltaZ = 0.0f;
    inst->state.movePlat.playerOnPlat = false;
    inst->state.movePlat.activated = true;  // Always active
    debugf("MovingLaser init at (%.1f, %.1f, %.1f) -> target (%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ,
           inst->state.movePlat.targetX, inst->state.movePlat.targetY, inst->state.movePlat.targetZ);
}

static void movinglaser_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;

    float dx = inst->state.movePlat.targetX - inst->state.movePlat.startX;
    float dy = inst->state.movePlat.targetY - inst->state.movePlat.startY;
    float dz = inst->state.movePlat.targetZ - inst->state.movePlat.startZ;
    float totalDist = sqrtf(dx * dx + dy * dy + dz * dz);

    if (totalDist > 0.1f) {
        float progressDelta = (inst->state.movePlat.speed * deltaTime) / totalDist;
        inst->state.movePlat.progress += progressDelta * inst->state.movePlat.direction;

        if (inst->state.movePlat.progress >= 1.0f) {
            inst->state.movePlat.progress = 1.0f;
            inst->state.movePlat.direction = -1;
        } else if (inst->state.movePlat.progress <= 0.0f) {
            inst->state.movePlat.progress = 0.0f;
            inst->state.movePlat.direction = 1;
        }

        float t = inst->state.movePlat.progress;

        inst->posX = inst->state.movePlat.startX + dx * t;
        inst->posY = inst->state.movePlat.startY + dy * t;
        inst->posZ = inst->state.movePlat.startZ + dz * t;
    }
}

static void movinglaser_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    extern void player_take_damage(int damage);
    extern bool player_is_dead(void);

    if (!player_is_dead()) {
        player_take_damage(1);
    }
}

// Hot pipe
// Damages the player on contact unless invincible
static void hotpipe_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)deltaTime;
    extern void player_take_damage(int damage);
    extern bool player_is_dead(void);
    extern bool buff_get_invincible(void);

    if (buff_get_invincible() || player_is_dead()) return;

    DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
    if (!decoType || !decoType->loaded || !decoType->collision) return;

    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    // Wall check with a big radius as a proximity test: within ~15 units of the mesh = damage
    float pushX = 0.0f, pushZ = 0.0f;
    bool nearMesh = collision_check_walls(decoType->collision,
        px, py, pz,
        20.0f,  // Large radius for proximity detection
        30.0f,
        inst->posX, inst->posY, inst->posZ,
        inst->scaleX, inst->scaleY, inst->scaleZ,
        &pushX, &pushZ);

    if (nearMesh) {
        player_take_damage(1);
    }
}

static void hotpipe_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    // Damage handled in update via proximity check
}

// Checkpoint
// Becomes the respawn point; can also lerp the lighting
static void checkpoint_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map;

    if (!g_checkpointActive ||
        g_checkpointX != inst->posX ||
        g_checkpointY != inst->posY ||
        g_checkpointZ != inst->posZ) {

        g_checkpointActive = true;
        g_checkpointX = inst->posX;
        // BlueCube model spans Y [17.8, 145.8], center is at +81.8 from origin
        g_checkpointY = inst->posY + (81.8f * inst->scaleY);
        g_checkpointZ = inst->posZ;

        debugf("Checkpoint activated! Deco pos=(%.1f, %.1f, %.1f), spawn=(%.1f, %.1f, %.1f), player was at (%.1f, %.1f, %.1f)\n",
               inst->posX, inst->posY, inst->posZ,
               g_checkpointX, g_checkpointY, g_checkpointZ,
               px, py, pz);

        game_trigger_lighting_change(
            inst->state.checkpoint.ambientR,
            inst->state.checkpoint.ambientG,
            inst->state.checkpoint.ambientB,
            inst->state.checkpoint.directionalR,
            inst->state.checkpoint.directionalG,
            inst->state.checkpoint.directionalB);
    }
}

// Light trigger
// Blends entity lighting (player/decos, not the baked map) by distance from the center.
// Defined in game.c
void game_trigger_lighting_change_ex(uint8_t ambientR, uint8_t ambientG, uint8_t ambientB,
                                      uint8_t entityDirectR, uint8_t entityDirectG, uint8_t entityDirectB,
                                      float entityDirX, float entityDirY, float entityDirZ);
void game_get_current_lighting(uint8_t* ambientR, uint8_t* ambientG, uint8_t* ambientB,
                                uint8_t* entityDirectR, uint8_t* entityDirectG, uint8_t* entityDirectB,
                                float* entityDirX, float* entityDirY, float* entityDirZ);
void game_set_lighting_direct(uint8_t ambientR, uint8_t ambientG, uint8_t ambientB,
                               uint8_t entityDirectR, uint8_t entityDirectG, uint8_t entityDirectB,
                               float entityDirX, float entityDirY, float entityDirZ);

// Fog override, used by DECO_FOGCOLOR
void game_get_current_fog(uint8_t* fogR, uint8_t* fogG, uint8_t* fogB, float* fogNear, float* fogFar);
void game_set_fog_override(uint8_t fogR, uint8_t fogG, uint8_t fogB, float fogNear, float fogFar, float blend);
void game_clear_fog_override(void);

static void lighttrigger_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.lightTrigger.playerInside = false;
    inst->state.lightTrigger.hasSavedLighting = false;
    debugf("LightTrigger init at (%.1f, %.1f, %.1f) scale(%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ, inst->scaleX, inst->scaleY, inst->scaleZ);
}

static void lighttrigger_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)deltaTime;

    float dx = map->playerX - inst->posX;
    float dy = map->playerY - inst->posY;
    float dz = map->playerZ - inst->posZ;
    float distSq = dx*dx + dy*dy + dz*dz;
    float dist = sqrtf(distSq);

    // Col_Cube is 64 units, so radius is 32 * scale (XZ only)
    float effectiveRadius = 32.0f * fmaxf(inst->scaleX, inst->scaleZ);

    // 1.5x radius for a soft falloff
    float maxRange = effectiveRadius * 1.5f;
    bool inRange = dist < maxRange;

    // Save base lighting when first entering range
    if (inRange && !inst->state.lightTrigger.hasSavedLighting) {
        game_get_current_lighting(
            &inst->state.lightTrigger.prevAmbientR,
            &inst->state.lightTrigger.prevAmbientG,
            &inst->state.lightTrigger.prevAmbientB,
            &inst->state.lightTrigger.prevDirectionalR,
            &inst->state.lightTrigger.prevDirectionalG,
            &inst->state.lightTrigger.prevDirectionalB,
            &inst->state.lightTrigger.prevLightDirX,
            &inst->state.lightTrigger.prevLightDirY,
            &inst->state.lightTrigger.prevLightDirZ);
        inst->state.lightTrigger.hasSavedLighting = true;
    }

    if (inRange && inst->state.lightTrigger.hasSavedLighting) {
        // Smoothstep: full at center, 0 at maxRange
        float t = dist / maxRange;  // 0 at center, 1 at edge
        t = fminf(1.0f, fmaxf(0.0f, t));
        float blend = 1.0f - t;
        blend = blend * blend * (3.0f - 2.0f * blend);

        uint8_t ambR = (uint8_t)(inst->state.lightTrigger.prevAmbientR + blend * ((int)inst->state.lightTrigger.ambientR - (int)inst->state.lightTrigger.prevAmbientR));
        uint8_t ambG = (uint8_t)(inst->state.lightTrigger.prevAmbientG + blend * ((int)inst->state.lightTrigger.ambientG - (int)inst->state.lightTrigger.prevAmbientG));
        uint8_t ambB = (uint8_t)(inst->state.lightTrigger.prevAmbientB + blend * ((int)inst->state.lightTrigger.ambientB - (int)inst->state.lightTrigger.prevAmbientB));
        uint8_t dirR = (uint8_t)(inst->state.lightTrigger.prevDirectionalR + blend * ((int)inst->state.lightTrigger.directionalR - (int)inst->state.lightTrigger.prevDirectionalR));
        uint8_t dirG = (uint8_t)(inst->state.lightTrigger.prevDirectionalG + blend * ((int)inst->state.lightTrigger.directionalG - (int)inst->state.lightTrigger.prevDirectionalG));
        uint8_t dirB = (uint8_t)(inst->state.lightTrigger.prevDirectionalB + blend * ((int)inst->state.lightTrigger.directionalB - (int)inst->state.lightTrigger.prevDirectionalB));

        // Lerp direction too, if set
        float lDirX = 999.0f, lDirY = 999.0f, lDirZ = 999.0f;
        if (inst->state.lightTrigger.lightDirX < 900.0f) {
            lDirX = inst->state.lightTrigger.prevLightDirX + blend * (inst->state.lightTrigger.lightDirX - inst->state.lightTrigger.prevLightDirX);
            lDirY = inst->state.lightTrigger.prevLightDirY + blend * (inst->state.lightTrigger.lightDirY - inst->state.lightTrigger.prevLightDirY);
            lDirZ = inst->state.lightTrigger.prevLightDirZ + blend * (inst->state.lightTrigger.lightDirZ - inst->state.lightTrigger.prevLightDirZ);
        }

        game_set_lighting_direct(ambR, ambG, ambB, dirR, dirG, dirB, lDirX, lDirY, lDirZ);

        inst->state.lightTrigger.playerInside = true;
    } else if (!inRange && inst->state.lightTrigger.playerInside) {
        // Restore base lighting when leaving range
        game_set_lighting_direct(
            inst->state.lightTrigger.prevAmbientR,
            inst->state.lightTrigger.prevAmbientG,
            inst->state.lightTrigger.prevAmbientB,
            inst->state.lightTrigger.prevDirectionalR,
            inst->state.lightTrigger.prevDirectionalG,
            inst->state.lightTrigger.prevDirectionalB,
            inst->state.lightTrigger.prevLightDirX,
            inst->state.lightTrigger.prevLightDirY,
            inst->state.lightTrigger.prevLightDirZ);
        inst->state.lightTrigger.playerInside = false;
        inst->state.lightTrigger.hasSavedLighting = false;
    }
}

// Fog color trigger
// Overrides fog color/range while inside; time-based blend
#define FOGCOLOR_LERP_SPEED 2.0f  // Blend speed (1.0 = 1 second to full blend)

static void fogcolor_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.fogColor.playerInside = false;
    inst->state.fogColor.hasSavedFog = false;
    inst->state.fogColor.blendProgress = 0.0f;
    debugf("FogColor init at (%.1f, %.1f, %.1f) scale(%.1f, %.1f, %.1f) color(%d,%d,%d) range(%.1f-%.1f)\n",
           inst->posX, inst->posY, inst->posZ, inst->scaleX, inst->scaleY, inst->scaleZ,
           inst->state.fogColor.fogR, inst->state.fogColor.fogG, inst->state.fogColor.fogB,
           inst->state.fogColor.fogNear, inst->state.fogColor.fogFar);
}

static void fogcolor_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // Inside test against the 64-unit Col_Cube, scaled
    float halfW = 32.0f * inst->scaleX;
    float halfH = 32.0f * inst->scaleY;
    float halfD = 32.0f * inst->scaleZ;

    float dx = map->playerX - inst->posX;
    float dy = map->playerY - inst->posY;
    float dz = map->playerZ - inst->posZ;

    bool insideVolume = (dx > -halfW && dx < halfW &&
                         dy > -halfH && dy < halfH &&
                         dz > -halfD && dz < halfD);

    // Save base fog when first entering
    if (insideVolume && !inst->state.fogColor.hasSavedFog) {
        game_get_current_fog(
            &inst->state.fogColor.prevFogR,
            &inst->state.fogColor.prevFogG,
            &inst->state.fogColor.prevFogB,
            &inst->state.fogColor.prevFogNear,
            &inst->state.fogColor.prevFogFar);
        inst->state.fogColor.hasSavedFog = true;
    }

    if (insideVolume) {
        inst->state.fogColor.blendProgress += deltaTime * FOGCOLOR_LERP_SPEED;
        if (inst->state.fogColor.blendProgress > 1.0f) {
            inst->state.fogColor.blendProgress = 1.0f;
        }
        inst->state.fogColor.playerInside = true;
    } else if (inst->state.fogColor.playerInside) {
        // Left the zone: fog stays until another fog zone takes over
        inst->state.fogColor.playerInside = false;
        // Re-entering captures a fresh base fog
        inst->state.fogColor.hasSavedFog = false;
    }

    if (inst->state.fogColor.hasSavedFog) {
        float blend = inst->state.fogColor.blendProgress;

        uint8_t fogR = (uint8_t)(inst->state.fogColor.prevFogR + blend * ((int)inst->state.fogColor.fogR - (int)inst->state.fogColor.prevFogR));
        uint8_t fogG = (uint8_t)(inst->state.fogColor.prevFogG + blend * ((int)inst->state.fogColor.fogG - (int)inst->state.fogColor.prevFogG));
        uint8_t fogB = (uint8_t)(inst->state.fogColor.prevFogB + blend * ((int)inst->state.fogColor.fogB - (int)inst->state.fogColor.prevFogB));

        // Range only lerps if set (0,0 = keep level range)
        float fogNear = inst->state.fogColor.prevFogNear;
        float fogFar = inst->state.fogColor.prevFogFar;
        if (inst->state.fogColor.fogNear > 0 || inst->state.fogColor.fogFar > 0) {
            fogNear = inst->state.fogColor.prevFogNear + blend * (inst->state.fogColor.fogNear - inst->state.fogColor.prevFogNear);
            fogFar = inst->state.fogColor.prevFogFar + blend * (inst->state.fogColor.fogFar - inst->state.fogColor.prevFogFar);
        }

        game_set_fog_override(fogR, fogG, fogB, fogNear, fogFar, blend);
    }
}

// Permanent light trigger
// Permanent lighting change on entry, time-based lerp
static void lighttrigger_permanent_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.lightTriggerPermanent.hasTriggered = false;
    debugf("LightTriggerPermanent init at (%.1f, %.1f, %.1f) scale(%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ, inst->scaleX, inst->scaleY, inst->scaleZ);
}

static void lighttrigger_permanent_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)deltaTime;

    float dx = map->playerX - inst->posX;
    float dy = map->playerY - inst->posY;
    float dz = map->playerZ - inst->posZ;
    float distSq = dx*dx + dy*dy + dz*dz;
    float dist = sqrtf(distSq);

    // Col_Cube is 64 units, so radius is 32 * scale
    float effectiveRadius = 32.0f * fmaxf(inst->scaleX, inst->scaleZ);

    bool inside = dist < effectiveRadius;

    if (inside && !inst->state.lightTriggerPermanent.hasTriggered) {
        inst->state.lightTriggerPermanent.hasTriggered = true;

        // Extended version if a light direction is set
        if (inst->state.lightTriggerPermanent.lightDirX < 900.0f) {
            game_trigger_lighting_change_ex(
                inst->state.lightTriggerPermanent.ambientR,
                inst->state.lightTriggerPermanent.ambientG,
                inst->state.lightTriggerPermanent.ambientB,
                inst->state.lightTriggerPermanent.directionalR,
                inst->state.lightTriggerPermanent.directionalG,
                inst->state.lightTriggerPermanent.directionalB,
                inst->state.lightTriggerPermanent.lightDirX,
                inst->state.lightTriggerPermanent.lightDirY,
                inst->state.lightTriggerPermanent.lightDirZ);
        } else {
            game_trigger_lighting_change(
                inst->state.lightTriggerPermanent.ambientR,
                inst->state.lightTriggerPermanent.ambientG,
                inst->state.lightTriggerPermanent.ambientB,
                inst->state.lightTriggerPermanent.directionalR,
                inst->state.lightTriggerPermanent.directionalG,
                inst->state.lightTriggerPermanent.directionalB);
        }

        debugf("LightTriggerPermanent activated: ambient=(%d,%d,%d) entity=(%d,%d,%d)\n",
               inst->state.lightTriggerPermanent.ambientR,
               inst->state.lightTriggerPermanent.ambientG,
               inst->state.lightTriggerPermanent.ambientB,
               inst->state.lightTriggerPermanent.directionalR,
               inst->state.lightTriggerPermanent.directionalG,
               inst->state.lightTriggerPermanent.directionalB);
    } else if (!inside && inst->state.lightTriggerPermanent.hasTriggered) {
        // Re-arm on exit
        inst->state.lightTriggerPermanent.hasTriggered = false;
    }
}

// Light
// Color comes from DecoPlacement at level load
static void light_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    // Default white light with 2000 unit radius if not configured
    if (inst->state.light.colorR == 0 && inst->state.light.colorG == 0 && inst->state.light.colorB == 0) {
        inst->state.light.colorR = 255;
        inst->state.light.colorG = 255;
        inst->state.light.colorB = 255;
    }
    if (inst->state.light.radius <= 0.0f) {
        inst->state.light.radius = 2000.0f;
    }
    debugf("Light initialized at (%.1f, %.1f, %.1f) color=(%d,%d,%d) radius=%.0f\n",
           inst->posX, inst->posY, inst->posZ,
           inst->state.light.colorR, inst->state.light.colorG, inst->state.light.colorB,
           inst->state.light.radius);
}

// Pain tube
static void paintube_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    extern void player_take_damage(int damage);
    extern bool player_is_dead(void);

    if (!player_is_dead()) {
        player_take_damage(1);  // Light damage
    }
}

// Chargepad
// Grants a buff based on the current body part:
// - Torso (1): 2x jump height on next charge jump
// - Arms (2): 2x glide distance (reduced gravity during glide)
// - Legs/Fullbody (3): 10 seconds of invincibility + double run speed

#define CHARGEPAD_COOLDOWN 1.0f       // Seconds before can re-activate after granting buff
#define CHARGEPAD_SPARK_INTERVAL 0.1f // Seconds between spark particle spawns
#define CHARGEPAD_BUFF_DURATION 10.0f // Duration of speed/invincibility buff (legs mode)

// Defined in game.c
extern void buff_set_jump_active(bool active);
extern void buff_set_glide_active(bool active);
extern void buff_set_speed_timer(float timer);
extern bool buff_get_jump_active(void);
extern bool buff_get_glide_active(void);
extern float buff_get_speed_timer(void);

extern int get_current_body_part(void);

static inline bool player_has_chargepad_buff(void) {
    return buff_get_jump_active() || buff_get_glide_active() || buff_get_speed_timer() > 0.0f;
}

static void chargepad_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.chargepad.sparkTimer = 0.0f;
    inst->state.chargepad.cooldownTimer = 0.0f;
    inst->state.chargepad.isActive = true;
}

static void chargepad_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;

    if (inst->state.chargepad.cooldownTimer > 0.0f) {
        inst->state.chargepad.cooldownTimer -= deltaTime;
        if (inst->state.chargepad.cooldownTimer <= 0.0f) {
            inst->state.chargepad.cooldownTimer = 0.0f;
            inst->state.chargepad.isActive = true;
        }
    }

    // Glow when usable and the player has no buff
    bool playerHasBuff = player_has_chargepad_buff();
    inst->state.chargepad.glowing = inst->state.chargepad.isActive && !playerHasBuff;
}

static void chargepad_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map; (void)px; (void)py; (void)pz;
    extern bool player_is_dead(void);

    // Don't activate if on cooldown, dead, or already has buff
    if (!inst->state.chargepad.isActive || player_is_dead()) return;

    int bodyPart = get_current_body_part();

    switch (bodyPart) {
        case 1:  // PART_TORSO
            buff_set_jump_active(true);
            debugf("Chargepad: Jump buff activated!\n");
            break;
        case 2:  // PART_ARMS
            buff_set_glide_active(true);
            debugf("Chargepad: Glide buff activated!\n");
            break;
        case 0:  // PART_HEAD (fallthrough to legs behavior)
        case 3:  // PART_LEGS (fullbody)
        default:
            buff_set_speed_timer(CHARGEPAD_BUFF_DURATION);
            debugf("Chargepad: Speed/invincibility buff activated for %.1fs!\n", CHARGEPAD_BUFF_DURATION);
            break;
    }

    inst->state.chargepad.cooldownTimer = CHARGEPAD_COOLDOWN;
    inst->state.chargepad.isActive = false;

    game_spawn_splash_particles(
        inst->posX, inst->posY + 10.0f * inst->scaleY, inst->posZ,
        8,
        100, 200, 255  // Bright cyan
    );
}

// Turret
// Sniper-style: lock on, beep, then hitscan
#define TURRET_TRACKING_SPEED 2.3f       // Radians per second cannon rotates
#define TURRET_LOCKON_TIME 2.0f          // Seconds to lock on to player
#define TURRET_FIRE_WARNING_TIME 0.17f   // Seconds between zap sound and projectile spawn
#define TURRET_HITSCAN_DELAY 0.08f       // Seconds after projectile spawns before hitscan check
#define TURRET_COOLDOWN_TIME 1.0f        // Seconds between shots (lock-on resets)
#define TURRET_AIM_THRESHOLD 0.05f        // Radians - how close to aiming at player to fire
#define TURRET_PROJECTILE_SPEED 1400.0f   // Units per second (very fast - visual only)
#define TURRET_PROJECTILE_GRAVITY 0.0f   // No gravity for sniper projectile
#define TURRET_PROJECTILE_LIFETIME 1.5f  // Seconds before projectile expires (short - fast travel)
#define TURRET_DETECTION_RANGE 300.0f    // Range at which turret activates
#define TURRET_CANNON_HEIGHT 18.0f       // Height offset for cannon pivot point
#define TURRET_PROJECTILE_RADIUS 5.0f    // Collision radius for projectiles (visual only)
#define TURRET_MAX_PROJECTILES 4         // Max active projectiles per turret
#define TURRET_FIRE_ANIM_DURATION 0.833f // Duration of fire animation in seconds

// Collision optimization constants
#define COLLISION_UPDATE_RANGE_SQ (800.0f * 800.0f)  // Square of range for full collision checks
#define COLLISION_FAR_RANGE_SQ (1500.0f * 1500.0f)   // Square of range where objects are culled entirely
#define GROUND_CACHE_DISTANCE 10.0f                   // Distance within which to reuse cached ground height
#define PROJECTILE_CHECK_INTERVAL 3                   // Check every Nth frame for fast projectiles

static void turret_init(DecoInstance* inst, MapRuntime* map) {
    inst->state.turret.cannonRotY = inst->rotY;  // Start facing same direction as base
    inst->state.turret.cannonRotX = 0.0f;
    inst->state.turret.trackingSpeed = TURRET_TRACKING_SPEED;
    inst->state.turret.isActive = true;
    inst->state.turret.health = 1;               // 1 hit to destroy
    inst->state.turret.isDead = false;
    inst->state.turret.activeProjectiles = 0;
    inst->state.turret.animInitialized = false;

    inst->state.turret.lockOnTimer = 0.0f;
    inst->state.turret.lockOnComplete = false;
    inst->state.turret.zapPlayed = false;
    inst->state.turret.isFiring = false;
    inst->state.turret.fireTimer = 0.0f;
    inst->state.turret.shotDelay = 0.0f;
    inst->state.turret.railFired = false;
    inst->state.turret.hitPlayer = false;
    inst->state.turret.lockedAimX = 0.0f;
    inst->state.turret.lockedAimY = 0.0f;
    inst->state.turret.lockedAimZ = 1.0f;  // Default forward
    inst->state.turret.lockedCannonRotX = 0.0f;
    inst->state.turret.lockedCannonRotY = inst->rotY;

    // Projectile pool (visual only)
    for (int i = 0; i < TURRET_MAX_PROJECTILES; i++) {
        inst->state.turret.projLife[i] = 0.0f;
    }
    
    inst->state.turret.cachedIndex = -1;
    for (int i = 0; i < map->decoCount; i++) {
        if (&map->decorations[i] == inst) {
            inst->state.turret.cachedIndex = i;
            break;
        }
    }

    // Per-instance skeleton for the fire anim (cannon is the primary model)
    DecoTypeRuntime* turretType = map_get_deco_type(map, DECO_TURRET);
    if (turretType && turretType->model && turretType->hasSkeleton) {
        inst->skeleton = t3d_skeleton_create(turretType->model);
        inst->hasOwnSkeleton = true;
        inst->animCount = 0;

        uint32_t animCount = t3d_model_get_animation_count(turretType->model);
        if (animCount > 0) {
            for (uint32_t i = 0; i < animCount && inst->animCount < MAX_DECO_ANIMS; i++) {
                T3DAnim anim = t3d_anim_create(turretType->model, "turret_fire");
                if (anim.animRef) {
                    inst->anims[inst->animCount] = anim;
                    t3d_anim_attach(&inst->anims[inst->animCount], &inst->skeleton);
                    t3d_anim_set_looping(&inst->anims[inst->animCount], false);
                    t3d_anim_set_playing(&inst->anims[inst->animCount], false);
                    // 0.001s = first real frame; frame 0 is the bind pose
                    t3d_anim_set_time(&inst->anims[inst->animCount], 0.001f);
                    t3d_anim_update(&inst->anims[inst->animCount], 0.0f);
                    t3d_skeleton_update(&inst->skeleton);
                    inst->animCount++;
                    debugf("TURRET: Loaded turret_fire animation (cached index: %d)\n", inst->state.turret.cachedIndex);
                    break;
                }
            }
        }
    }
}

static void turret_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    if (inst->state.turret.isDead) return;

    // Pose the first frame before the distance cull, so far-away turrets don't spawn in bind pose
    if (!inst->state.turret.animInitialized && inst->hasOwnSkeleton && inst->animCount > 0) {
        T3DAnim* fireAnim = &inst->anims[0];
        t3d_anim_set_playing(fireAnim, true);
        t3d_anim_set_time(fireAnim, 0.001f);
        t3d_anim_update(fireAnim, 0.0f);
        t3d_skeleton_update(&inst->skeleton);
        t3d_anim_set_playing(fireAnim, false);
        inst->state.turret.animInitialized = true;
    }

    // SFX channel cycling (shared with other decorations)
    static int sfxChannel = SFX_CHANNEL_START;

    bool isActive = (inst->activationId == 0) || activation_get(inst->activationId);
    inst->state.turret.isActive = isActive;

    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    float dx = px - inst->posX;
    float dz = pz - inst->posZ;
    float distSq = dx * dx + dz * dz;
    
    if (distSq > COLLISION_FAR_RANGE_SQ) {
        return;
    }
    
    bool useLOD = (distSq > COLLISION_UPDATE_RANGE_SQ);
    
    float horizontalDist = sqrtf(distSq);

    if (inst->hasOwnSkeleton && inst->animCount > 0) {
        T3DAnim* fireAnim = &inst->anims[0];  // turret_fire is first animation
        if (fireAnim->isPlaying) {
            t3d_anim_update(fireAnim, deltaTime);
            t3d_skeleton_update(&inst->skeleton);
            if (fireAnim->time >= fireAnim->animRef->duration) {
                t3d_anim_set_playing(fireAnim, false);
                t3d_anim_set_time(fireAnim, 0.001f);  // First frame, not bind pose
                t3d_anim_update(fireAnim, 0.0f);
                t3d_skeleton_update(&inst->skeleton);
            }
        }
    }

    bool playerInRange = isActive && distSq < TURRET_DETECTION_RANGE * TURRET_DETECTION_RANGE;

    if (playerInRange) {
        float targetAngleY = atan2f(-dx, dz);
        float targetAngleX = 0.0f;

        // Aim is frozen while firing
        if (!inst->state.turret.isFiring) {
            float angleDiffY = targetAngleY - inst->state.turret.cannonRotY;

            while (angleDiffY > 3.14159265f) angleDiffY -= 6.28318530f;
            while (angleDiffY < -3.14159265f) angleDiffY += 6.28318530f;

            float maxRot = inst->state.turret.trackingSpeed * deltaTime;
            if (angleDiffY > maxRot) {
                inst->state.turret.cannonRotY += maxRot;
            } else if (angleDiffY < -maxRot) {
                inst->state.turret.cannonRotY -= maxRot;
            } else {
                inst->state.turret.cannonRotY = targetAngleY;
            }

            while (inst->state.turret.cannonRotY < 0) inst->state.turret.cannonRotY += 6.28318530f;
            while (inst->state.turret.cannonRotY >= 6.28318530f) inst->state.turret.cannonRotY -= 6.28318530f;
        }

        // Pitch toward center mass (+18 above feet). Negated to match the cannon model's local axis.
        float cannonY = inst->posY + TURRET_CANNON_HEIGHT * inst->scaleY;
        float targetY = py + 18.0f;
        float heightDiff = targetY - cannonY;
        targetAngleX = -atan2f(heightDiff, horizontalDist);

        // Clamp pitch; limits look swapped because of the negation
        float maxPitch = 0.785f;   // ~45 degrees (visually down, for targets below)
        float minPitch = -1.047f;  // ~60 degrees (visually up, for targets above)
        if (targetAngleX > maxPitch) targetAngleX = maxPitch;
        if (targetAngleX < minPitch) targetAngleX = minPitch;

        if (!inst->state.turret.isFiring) {
            float maxRot = inst->state.turret.trackingSpeed * deltaTime;
            float angleDiffX = targetAngleX - inst->state.turret.cannonRotX;
            if (angleDiffX > maxRot) {
                inst->state.turret.cannonRotX += maxRot;
            } else if (angleDiffX < -maxRot) {
                inst->state.turret.cannonRotX -= maxRot;
            } else {
                inst->state.turret.cannonRotX = targetAngleX;
            }
        }

        // Line of sight vs map geometry and decorations
        float cannonCenterY = inst->posY + TURRET_CANNON_HEIGHT * inst->scaleY;
        bool hasLineOfSight = true;

        // Raycasts are expensive: only during lock-on/firing, and not at LOD range
        bool needsLOSCheck = !useLOD && ((inst->state.turret.lockOnTimer >= 0 && !inst->state.turret.lockOnComplete) ||
                             (inst->state.turret.lockOnComplete && !inst->state.turret.zapPlayed));

        if (needsLOSCheck) {
            if (map->mapLoader) {
                hasLineOfSight = !maploader_raycast_blocked(map->mapLoader,
                    inst->posX, cannonCenterY, inst->posZ,
                    px, py + 18.0f, pz);
            }

            // Then decorations, if the map didn't already block
            if (hasLineOfSight && inst->state.turret.cachedIndex >= 0) {
                hasLineOfSight = !map_raycast_blocked_by_decorations(map,
                    inst->posX, cannonCenterY, inst->posZ,
                    px, py + 18.0f, pz, inst->state.turret.cachedIndex);
            }
        }

        // Sniper state machine:
        // 1. lock on for TURRET_LOCKON_TIME
        // 2. wait until aimed at the player, fire the rail
        // 3. after TURRET_HITSCAN_DELAY, hitscan
        // 4. cool down for TURRET_COOLDOWN_TIME, then lock on again

        float aimDiffY = fabsf(targetAngleY - inst->state.turret.cannonRotY);
        while (aimDiffY > 3.14159265f) aimDiffY -= 6.28318530f;
        aimDiffY = fabsf(aimDiffY);
        float aimDiffX = fabsf(targetAngleX - inst->state.turret.cannonRotX);
        bool aimingAtPlayer = (aimDiffY < TURRET_AIM_THRESHOLD && aimDiffX < TURRET_AIM_THRESHOLD);

        // Rail fired, waiting to hitscan
        if (inst->state.turret.railFired) {
            inst->state.turret.shotDelay -= deltaTime;

            if (inst->state.turret.shotDelay <= 0.0f) {
                // Hitscan along the locked aim direction
                inst->state.turret.hitPlayer = false;

                float dirX = inst->state.turret.lockedAimX;
                float dirY = inst->state.turret.lockedAimY;
                float dirZ = inst->state.turret.lockedAimZ;
                float cannonY = inst->posY + TURRET_CANNON_HEIGHT * inst->scaleY;

                float toPx = px - inst->posX;
                float toPy = (py + 18.0f) - cannonY;
                float toPz = pz - inst->posZ;
                float rayDot = toPx * dirX + toPy * dirY + toPz * dirZ;

                if (rayDot > 0) {
                    float closestX = inst->posX + dirX * rayDot;
                    float closestY = cannonY + dirY * rayDot;
                    float closestZ = inst->posZ + dirZ * rayDot;

                    float missX = px - closestX;
                    float missY = (py + 18.0f) - closestY;
                    float missZ = pz - closestZ;
                    float missDist = sqrtf(missX*missX + missY*missY + missZ*missZ);

                    float hitRadius = 12.0f;
                    if (missDist < hitRadius) {
                        bool wallBlocks = false;
                        if (map->mapLoader) {
                            wallBlocks = maploader_raycast_blocked(map->mapLoader,
                                inst->posX, cannonY, inst->posZ,
                                closestX, closestY, closestZ);
                        }
                        if (!wallBlocks) {
                            inst->state.turret.hitPlayer = true;
                        }
                    }
                }

                inst->state.turret.railFired = false;
                inst->state.turret.isFiring = false;
                inst->state.turret.lockOnTimer = -TURRET_COOLDOWN_TIME;
                inst->state.turret.lockOnComplete = false;
                inst->state.turret.zapPlayed = false;
                inst->state.turret.shotDelay = 0.0f;
                inst->state.turret.fireTimer = 0.0f;
            }
        }
        // Firing: spawn the rail after the warning beep
        else if (inst->state.turret.isFiring) {
            inst->state.turret.fireTimer += deltaTime;
            
            if (inst->state.turret.fireTimer >= TURRET_FIRE_WARNING_TIME && !inst->state.turret.railFired) {
                float dirX = inst->state.turret.lockedAimX;
                float dirY = inst->state.turret.lockedAimY;
                float dirZ = inst->state.turret.lockedAimZ;
                float cannonY = inst->posY + TURRET_CANNON_HEIGHT * inst->scaleY;

                int freeSlot = -1;
                for (int i = 0; i < TURRET_MAX_PROJECTILES; i++) {
                    if (inst->state.turret.projLife[i] <= 0.0f) {
                        freeSlot = i;
                        break;
                    }
                }

                if (freeSlot >= 0) {
                    inst->state.turret.projPosX[freeSlot] = inst->posX;
                    inst->state.turret.projPosY[freeSlot] = cannonY;
                    inst->state.turret.projPosZ[freeSlot] = inst->posZ;
                    inst->state.turret.projVelX[freeSlot] = dirX * TURRET_PROJECTILE_SPEED;
                    inst->state.turret.projVelY[freeSlot] = dirY * TURRET_PROJECTILE_SPEED;
                    inst->state.turret.projVelZ[freeSlot] = dirZ * TURRET_PROJECTILE_SPEED;
                    inst->state.turret.projRotX[freeSlot] = inst->state.turret.lockedCannonRotX;
                    inst->state.turret.projRotY[freeSlot] = inst->state.turret.lockedCannonRotY;
                    inst->state.turret.projLife[freeSlot] = TURRET_PROJECTILE_LIFETIME;
                    inst->state.turret.activeProjectiles++;

                    float muzzleOffset = 50.0f * inst->scaleX;
                    game_spawn_spark_particles(
                        inst->posX + dirX * muzzleOffset,
                        cannonY + dirY * muzzleOffset,
                        inst->posZ + dirZ * muzzleOffset,
                        5
                    );
                }

                if (inst->hasOwnSkeleton && inst->animCount > 0) {
                    T3DAnim* fireAnim = &inst->anims[0];
                    t3d_anim_set_playing(fireAnim, true);
                    t3d_anim_set_time(fireAnim, 0.001f);
                }

                inst->state.turret.railFired = true;
                inst->state.turret.shotDelay = TURRET_HITSCAN_DELAY;
            }
        }
        // Locked on: telegraph, freeze aim, start firing
        else if (inst->state.turret.lockOnComplete && !inst->state.turret.zapPlayed) {
            if (hasLineOfSight && aimingAtPlayer) {
                debugf("TURRET: Fire telegraph! Playing fire sound on channel %d\n", sfxChannel);
                wav64_play(&sfxTurretFire, sfxChannel);
                sfxChannel = SFX_CHANNEL_START + ((sfxChannel - SFX_CHANNEL_START + 1) % SFX_CHANNEL_COUNT);
                
                float cosPitch = cosf(inst->state.turret.cannonRotX);
                float sinPitch = sinf(inst->state.turret.cannonRotX);
                float cosYaw = cosf(inst->state.turret.cannonRotY);
                float sinYaw = sinf(inst->state.turret.cannonRotY);
                inst->state.turret.lockedAimX = -sinYaw * cosPitch;
                inst->state.turret.lockedAimY = -sinPitch;
                inst->state.turret.lockedAimZ = cosYaw * cosPitch;
                inst->state.turret.lockedCannonRotX = inst->state.turret.cannonRotX;
                inst->state.turret.lockedCannonRotY = inst->state.turret.cannonRotY;
                
                inst->state.turret.zapPlayed = true;
                inst->state.turret.isFiring = true;
                inst->state.turret.fireTimer = 0.0f;
            }
        }
        // Still locking on
        else if (hasLineOfSight && !inst->state.turret.lockOnComplete) {
            inst->state.turret.lockOnTimer += deltaTime;

            if (inst->state.turret.lockOnTimer >= TURRET_LOCKON_TIME) {
                inst->state.turret.lockOnComplete = true;
            }
        }
        // Lost LOS: decay lock-on or keep cooling down
        else if (!hasLineOfSight) {
            if (inst->state.turret.lockOnTimer > 0) {
                inst->state.turret.lockOnTimer -= deltaTime * 0.5f;
            } else if (inst->state.turret.lockOnTimer < 0) {
                inst->state.turret.lockOnTimer += deltaTime;
            }
            // Reset lock if lost LOS before firing
            if (inst->state.turret.lockOnComplete && !inst->state.turret.zapPlayed) {
                inst->state.turret.lockOnComplete = false;
            }
        }
        // Cooldown (lockOnTimer < 0)
        else if (inst->state.turret.lockOnTimer < 0) {
            inst->state.turret.lockOnTimer += deltaTime;
        }
    } else {
        // Out of range, but finish a shot already in progress
        if (inst->state.turret.isFiring || inst->state.turret.railFired) {
            if (inst->state.turret.railFired) {
                inst->state.turret.shotDelay -= deltaTime;
                if (inst->state.turret.shotDelay <= 0.0f) {
                    // Will miss, but completes the cycle
                    inst->state.turret.railFired = false;
                    inst->state.turret.isFiring = false;
                    inst->state.turret.lockOnTimer = -TURRET_COOLDOWN_TIME;
                    inst->state.turret.lockOnComplete = false;
                    inst->state.turret.zapPlayed = false;
                    inst->state.turret.shotDelay = 0.0f;
                    inst->state.turret.fireTimer = 0.0f;
                }
            } else {
                inst->state.turret.fireTimer += deltaTime;
            }
        } else {
            if (inst->state.turret.lockOnTimer > 0) {
                inst->state.turret.lockOnTimer -= deltaTime;
            } else if (inst->state.turret.lockOnTimer < 0) {
                inst->state.turret.lockOnTimer += deltaTime;
            }
            inst->state.turret.lockOnComplete = false;
            inst->state.turret.zapPlayed = false;
            inst->state.turret.shotDelay = 0.0f;
        }
    }

    // Projectiles are visual only: ground collision, staggered across frames
    for (int i = 0; i < TURRET_MAX_PROJECTILES; i++) {
        if (inst->state.turret.projLife[i] <= 0.0f) continue;

        inst->state.turret.projVelY[i] -= TURRET_PROJECTILE_GRAVITY;

        inst->state.turret.projPosX[i] += inst->state.turret.projVelX[i] * deltaTime;
        inst->state.turret.projPosY[i] += inst->state.turret.projVelY[i] * deltaTime;
        inst->state.turret.projPosZ[i] += inst->state.turret.projVelZ[i] * deltaTime;
        
        // Vapor trail, only near the player
        if (distSq < 250000.0f) {  // Within ~500 units
            game_spawn_trail_particles(
                inst->state.turret.projPosX[i],
                inst->state.turret.projPosY[i],
                inst->state.turret.projPosZ[i],
                1 + (rand() % 2)
            );
        }

        inst->state.turret.projLife[i] -= deltaTime;

        if (inst->state.turret.projLife[i] <= 0.0f) {
            inst->state.turret.activeProjectiles--;
            continue;
        }

        // Only collide every Nth frame; position still updates
        if ((map->frameCounter + i) % PROJECTILE_CHECK_INTERVAL != 0) {
            continue;
        }

        if (map->mapLoader) {
            float groundY = maploader_get_ground_height(map->mapLoader,
                inst->state.turret.projPosX[i],
                inst->state.turret.projPosY[i] + 50.0f,
                inst->state.turret.projPosZ[i]);

            if (groundY > -9000.0f && inst->state.turret.projPosY[i] <= groundY) {
                game_spawn_spark_particles(
                    inst->state.turret.projPosX[i],
                    groundY + 2.0f,
                    inst->state.turret.projPosZ[i],
                    5
                );
                inst->state.turret.projLife[i] = 0.0f;
                inst->state.turret.activeProjectiles--;
            }
        }
    }
}

static void turret_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    // No contact effect; projectile hits are checked in map_check_deco_collisions
}

// Hitscan result (sniper projectiles are visual only)
static inline bool turret_check_projectile_collision(DecoInstance* inst, float px, float py, float pz, float playerRadius, float playerHeight) {
    (void)px; (void)py; (void)pz; (void)playerRadius; (void)playerHeight;
    if (inst->type != DECO_TURRET) return false;

    if (inst->state.turret.hitPlayer) {
        inst->state.turret.hitPlayer = false;
        return true;
    }
    return false;
}

// Pulse turret
// Slow homing projectiles that actually do damage
#define PULSE_TURRET_DETECTION_RANGE 400.0f   // Range at which turret activates
#define PULSE_TURRET_TRACKING_SPEED 1.5f      // Radians per second for cannon rotation
#define PULSE_TURRET_FIRE_COOLDOWN 2.5f       // Seconds between shots
#define PULSE_TURRET_PROJECTILE_SPEED 80.0f   // Units per second (slow!)
#define PULSE_TURRET_PROJECTILE_HOMING 0.8f   // How much projectile steers toward player (radians/sec)
#define PULSE_TURRET_PROJECTILE_LIFETIME 5.0f // How long projectiles live
#define PULSE_TURRET_PROJECTILE_RADIUS 15.0f  // Collision radius for hitting player
#define PULSE_TURRET_CANNON_HEIGHT 20.0f      // Height offset for cannon pivot point
#define PULSE_TURRET_MAX_PROJECTILES 4        // Max active projectiles per turret
#define PULSE_TURRET_TARGET_LAG_SPEED 1.5f    // How fast lagged target catches up to player (lower = more lag)

static void turret_pulse_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.pulseTurret.cannonRotY = inst->rotY;  // Start facing same direction as base
    inst->state.pulseTurret.cannonRotX = 0.0f;
    inst->state.pulseTurret.trackingSpeed = PULSE_TURRET_TRACKING_SPEED;
    inst->state.pulseTurret.isActive = true;
    inst->state.pulseTurret.health = 1;              // 1 hit to destroy
    inst->state.pulseTurret.isDead = false;
    inst->state.pulseTurret.animInitialized = false;
    inst->state.pulseTurret.fireCooldown = 0.5f;  // Short initial delay
    inst->state.pulseTurret.activeProjectiles = 0;

    for (int i = 0; i < PULSE_TURRET_MAX_PROJECTILES; i++) {
        inst->state.pulseTurret.projLife[i] = 0.0f;
    }

    // Per-instance skeleton for the fire anim (cannon is the primary model)
    DecoTypeRuntime* pulseTurretType = map_get_deco_type(map, DECO_TURRET_PULSE);
    if (pulseTurretType && pulseTurretType->model && !inst->hasOwnSkeleton) {
        inst->skeleton = t3d_skeleton_create(pulseTurretType->model);
        inst->hasOwnSkeleton = true;
        inst->animCount = 0;
        
        uint32_t animCount = t3d_model_get_animation_count(pulseTurretType->model);
        if (animCount > 0) {
            for (uint32_t i = 0; i < animCount && inst->animCount < MAX_DECO_ANIMS; i++) {
                T3DAnim anim = t3d_anim_create(pulseTurretType->model, "turret_fire");
                if (anim.animRef) {
                    inst->anims[inst->animCount] = anim;
                    t3d_anim_attach(&inst->anims[inst->animCount], &inst->skeleton);
                    t3d_anim_set_looping(&inst->anims[inst->animCount], false);
                    t3d_anim_set_playing(&inst->anims[inst->animCount], false);
                    // 0.001s = first real frame; frame 0 is the bind pose
                    t3d_anim_set_time(&inst->anims[inst->animCount], 0.001f);
                    t3d_anim_update(&inst->anims[inst->animCount], 0.0f);
                    t3d_skeleton_update(&inst->skeleton);
                    inst->animCount++;
                    debugf("PULSE TURRET: Loaded turret_fire animation\n");
                    break;
                }
            }
        }
    }
}

static void turret_pulse_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    if (inst->state.pulseTurret.isDead) return;

    // Pose the first frame before the distance cull, so far-away turrets don't spawn in bind pose
    if (!inst->state.pulseTurret.animInitialized && inst->hasOwnSkeleton && inst->animCount > 0) {
        T3DAnim* fireAnim = &inst->anims[0];
        t3d_anim_set_playing(fireAnim, true);
        t3d_anim_set_time(fireAnim, 0.001f);
        t3d_anim_update(fireAnim, 0.0f);
        t3d_skeleton_update(&inst->skeleton);
        t3d_anim_set_playing(fireAnim, false);
        inst->state.pulseTurret.animInitialized = true;
    }

    bool isActive = (inst->activationId == 0) || activation_get(inst->activationId);
    inst->state.pulseTurret.isActive = isActive;

    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    float dx = px - inst->posX;
    float dz = pz - inst->posZ;
    float distSq = dx * dx + dz * dz;
    
    if (distSq > COLLISION_FAR_RANGE_SQ) {
        return;
    }
    
    bool useLOD = (distSq > COLLISION_UPDATE_RANGE_SQ);
    
    float horizontalDist = sqrtf(distSq);

    if (inst->hasOwnSkeleton && inst->animCount > 0) {
        T3DAnim* fireAnim = &inst->anims[0];  // turret_fire is first animation
        if (fireAnim->isPlaying) {
            t3d_anim_update(fireAnim, deltaTime);
            t3d_skeleton_update(&inst->skeleton);
            if (fireAnim->time >= fireAnim->animRef->duration) {
                t3d_anim_set_playing(fireAnim, false);
                t3d_anim_set_time(fireAnim, 0.001f);  // First frame, not bind pose
                t3d_anim_update(fireAnim, 0.0f);
                t3d_skeleton_update(&inst->skeleton);
            }
        }
    }

    bool playerInRange = isActive && distSq < PULSE_TURRET_DETECTION_RANGE * PULSE_TURRET_DETECTION_RANGE;

    if (playerInRange) {
        float targetAngleY = atan2f(-dx, dz);

        float angleDiffY = targetAngleY - inst->state.pulseTurret.cannonRotY;

        while (angleDiffY > 3.14159265f) angleDiffY -= 6.28318530f;
        while (angleDiffY < -3.14159265f) angleDiffY += 6.28318530f;

        float maxRot = inst->state.pulseTurret.trackingSpeed * deltaTime;
        if (angleDiffY > maxRot) {
            inst->state.pulseTurret.cannonRotY += maxRot;
        } else if (angleDiffY < -maxRot) {
            inst->state.pulseTurret.cannonRotY -= maxRot;
        } else {
            inst->state.pulseTurret.cannonRotY = targetAngleY;
        }

        while (inst->state.pulseTurret.cannonRotY < 0) inst->state.pulseTurret.cannonRotY += 6.28318530f;
        while (inst->state.pulseTurret.cannonRotY >= 6.28318530f) inst->state.pulseTurret.cannonRotY -= 6.28318530f;

        // Pitch toward center mass
        float cannonY = inst->posY + PULSE_TURRET_CANNON_HEIGHT * inst->scaleY;
        float targetY = py + 18.0f;
        float heightDiff = targetY - cannonY;
        float targetAngleX = -atan2f(heightDiff, horizontalDist);

        // Clamp pitch
        float maxPitch = 0.785f;   // ~45 degrees
        float minPitch = -1.047f;  // ~60 degrees
        if (targetAngleX > maxPitch) targetAngleX = maxPitch;
        if (targetAngleX < minPitch) targetAngleX = minPitch;

        float angleDiffX = targetAngleX - inst->state.pulseTurret.cannonRotX;
        if (angleDiffX > maxRot) {
            inst->state.pulseTurret.cannonRotX += maxRot;
        } else if (angleDiffX < -maxRot) {
            inst->state.pulseTurret.cannonRotX -= maxRot;
        } else {
            inst->state.pulseTurret.cannonRotX = targetAngleX;
        }

        float cannonCenterY = inst->posY + PULSE_TURRET_CANNON_HEIGHT * inst->scaleY;
        bool hasLineOfSight = true;

        // Raycast only when about to fire, and not at LOD range
        bool needsLOSCheck = !useLOD && (inst->state.pulseTurret.fireCooldown <= 0.2f);
        
        if (needsLOSCheck && map->mapLoader) {
            hasLineOfSight = !maploader_raycast_blocked(map->mapLoader,
                inst->posX, cannonCenterY, inst->posZ,
                px, py + 18.0f, pz);
        }

        if (inst->state.pulseTurret.fireCooldown > 0.0f) {
            inst->state.pulseTurret.fireCooldown -= deltaTime;
        }

        if (inst->state.pulseTurret.fireCooldown <= 0.0f && hasLineOfSight) {
            int freeSlot = -1;
            for (int i = 0; i < PULSE_TURRET_MAX_PROJECTILES; i++) {
                if (inst->state.pulseTurret.projLife[i] <= 0.0f) {
                    freeSlot = i;
                    break;
                }
            }

            if (freeSlot >= 0) {
                float projCannonY = inst->posY + PULSE_TURRET_CANNON_HEIGHT * inst->scaleY;
                inst->state.pulseTurret.projPosX[freeSlot] = inst->posX;
                inst->state.pulseTurret.projPosY[freeSlot] = projCannonY;
                inst->state.pulseTurret.projPosZ[freeSlot] = inst->posZ;

                float cosPitch = cosf(inst->state.pulseTurret.cannonRotX);
                float sinPitch = sinf(inst->state.pulseTurret.cannonRotX);
                float cosYaw = cosf(inst->state.pulseTurret.cannonRotY);
                float sinYaw = sinf(inst->state.pulseTurret.cannonRotY);

                float dirX = -sinYaw * cosPitch;
                float dirY = -sinPitch;
                float dirZ = cosYaw * cosPitch;

                inst->state.pulseTurret.projVelX[freeSlot] = dirX * PULSE_TURRET_PROJECTILE_SPEED;
                inst->state.pulseTurret.projVelY[freeSlot] = dirY * PULSE_TURRET_PROJECTILE_SPEED;
                inst->state.pulseTurret.projVelZ[freeSlot] = dirZ * PULSE_TURRET_PROJECTILE_SPEED;

                // Lagged target starts at the player and trails them, so shots chase where the player was
                inst->state.pulseTurret.projTargetX[freeSlot] = px;
                inst->state.pulseTurret.projTargetY[freeSlot] = py + 18.0f;
                inst->state.pulseTurret.projTargetZ[freeSlot] = pz;

                inst->state.pulseTurret.projLife[freeSlot] = PULSE_TURRET_PROJECTILE_LIFETIME;
                inst->state.pulseTurret.activeProjectiles++;

                float muzzleOffset = 40.0f * inst->scaleX;
                game_spawn_spark_particles(
                    inst->posX + dirX * muzzleOffset,
                    projCannonY + dirY * muzzleOffset,
                    inst->posZ + dirZ * muzzleOffset,
                    5
                );

                static int sfxChannel = SFX_CHANNEL_START;
                wav64_play(&sfxTurretZap, sfxChannel);
                sfxChannel = SFX_CHANNEL_START + ((sfxChannel - SFX_CHANNEL_START + 1) % SFX_CHANNEL_COUNT);

                if (inst->hasOwnSkeleton && inst->animCount > 0) {
                    T3DAnim* fireAnim = &inst->anims[0];
                    t3d_anim_set_playing(fireAnim, true);
                    t3d_anim_set_time(fireAnim, 0.001f);
                }

                inst->state.pulseTurret.fireCooldown = PULSE_TURRET_FIRE_COOLDOWN;
            }
        }
    }

    // Homing projectiles
    for (int i = 0; i < PULSE_TURRET_MAX_PROJECTILES; i++) {
        if (inst->state.pulseTurret.projLife[i] <= 0.0f) continue;

        // Previous position, for collision
        float prevX = inst->state.pulseTurret.projPosX[i];
        float prevY = inst->state.pulseTurret.projPosY[i];
        float prevZ = inst->state.pulseTurret.projPosZ[i];

        // Lagged target eases toward the player
        float lagAmount = PULSE_TURRET_TARGET_LAG_SPEED * deltaTime;
        inst->state.pulseTurret.projTargetX[i] += (px - inst->state.pulseTurret.projTargetX[i]) * lagAmount;
        inst->state.pulseTurret.projTargetY[i] += ((py + 18.0f) - inst->state.pulseTurret.projTargetY[i]) * lagAmount;
        inst->state.pulseTurret.projTargetZ[i] += (pz - inst->state.pulseTurret.projTargetZ[i]) * lagAmount;

        // Cheap homing: blend velocity toward the target without normalizing
        float toTargetX = inst->state.pulseTurret.projTargetX[i] - inst->state.pulseTurret.projPosX[i];
        float toTargetY = inst->state.pulseTurret.projTargetY[i] - inst->state.pulseTurret.projPosY[i];
        float toTargetZ = inst->state.pulseTurret.projTargetZ[i] - inst->state.pulseTurret.projPosZ[i];
        
        float homingAmount = PULSE_TURRET_PROJECTILE_HOMING * deltaTime * 0.5f;  // Reduced for stability
        inst->state.pulseTurret.projVelX[i] += toTargetX * homingAmount;
        inst->state.pulseTurret.projVelY[i] += toTargetY * homingAmount;
        inst->state.pulseTurret.projVelZ[i] += toTargetZ * homingAmount;
        
        // Renormalize to constant speed (one sqrt)
        float velX = inst->state.pulseTurret.projVelX[i];
        float velY = inst->state.pulseTurret.projVelY[i];
        float velZ = inst->state.pulseTurret.projVelZ[i];
        float velMagSq = velX*velX + velY*velY + velZ*velZ;
        
        if (velMagSq > 0.01f) {
            float velMag = sqrtf(velMagSq);
            float speedScale = PULSE_TURRET_PROJECTILE_SPEED / velMag;
            inst->state.pulseTurret.projVelX[i] = velX * speedScale;
            inst->state.pulseTurret.projVelY[i] = velY * speedScale;
            inst->state.pulseTurret.projVelZ[i] = velZ * speedScale;
        }

        inst->state.pulseTurret.projPosX[i] += inst->state.pulseTurret.projVelX[i] * deltaTime;
        inst->state.pulseTurret.projPosY[i] += inst->state.pulseTurret.projVelY[i] * deltaTime;
        inst->state.pulseTurret.projPosZ[i] += inst->state.pulseTurret.projVelZ[i] * deltaTime;

        inst->state.pulseTurret.projLife[i] -= deltaTime;
        
        if (inst->state.pulseTurret.projLife[i] <= 0.0f) {
            inst->state.pulseTurret.activeProjectiles--;
            continue;
        }

        // Alternate wall and ground checks per frame
        bool checkWalls = ((map->frameCounter + i) % 2 == 0);
        
        if (checkWalls) {
            // Walls matter here: slow shots let the player take cover
            if (map->mapLoader) {
                if (maploader_raycast_blocked(map->mapLoader,
                    prevX, prevY, prevZ,
                inst->state.pulseTurret.projPosX[i],
                inst->state.pulseTurret.projPosY[i],
                inst->state.pulseTurret.projPosZ[i])) {
                game_spawn_spark_particles(prevX, prevY, prevZ, 8);
                inst->state.pulseTurret.projLife[i] = 0.0f;
                inst->state.pulseTurret.activeProjectiles--;
                continue;
            }
        }
        } else {
            if (map->mapLoader) {
                float groundY = maploader_get_ground_height(map->mapLoader,
                    inst->state.pulseTurret.projPosX[i],
                    inst->state.pulseTurret.projPosY[i] + 50.0f,
                    inst->state.pulseTurret.projPosZ[i]);

                if (groundY > -9000.0f && inst->state.pulseTurret.projPosY[i] <= groundY) {
                    game_spawn_spark_particles(
                        inst->state.pulseTurret.projPosX[i],
                        groundY + 2.0f,
                        inst->state.pulseTurret.projPosZ[i],
                        8
                    );
                    inst->state.pulseTurret.projLife[i] = 0.0f;
                    inst->state.pulseTurret.activeProjectiles--;
                }
            }
        }
    }
}

static void turret_pulse_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    // No contact effect; hits come from turret_pulse_check_projectile_collision
}

// Returns true and despawns the projectile on a hit
static inline bool turret_pulse_check_projectile_collision(DecoInstance* inst, float px, float py, float pz, float playerRadius, float playerHeight) {
    if (inst->type != DECO_TURRET_PULSE) return false;

    for (int i = 0; i < PULSE_TURRET_MAX_PROJECTILES; i++) {
        if (inst->state.pulseTurret.projLife[i] <= 0.0f) continue;

        // Sphere vs cylinder, simplified
        float projX = inst->state.pulseTurret.projPosX[i];
        float projY = inst->state.pulseTurret.projPosY[i];
        float projZ = inst->state.pulseTurret.projPosZ[i];

        float dx = projX - px;
        float dz = projZ - pz;
        float horizDistSq = dx*dx + dz*dz;
        float combinedRadius = playerRadius + PULSE_TURRET_PROJECTILE_RADIUS;

        if (horizDistSq > combinedRadius * combinedRadius) continue;

        float playerBottom = py;
        float playerTop = py + playerHeight;
        float projBottom = projY - PULSE_TURRET_PROJECTILE_RADIUS;
        float projTop = projY + PULSE_TURRET_PROJECTILE_RADIUS;

        if (projBottom > playerTop || projTop < playerBottom) continue;

        game_spawn_spark_particles(projX, projY, projZ, 10);
        inst->state.pulseTurret.projLife[i] = 0.0f;
        inst->state.pulseTurret.activeProjectiles--;

        return true;
    }

    return false;
}

// Security droid
#define DROID_MAX_HEALTH 3                 // HP before death
#define DROID_COMBAT_RANGE 300.0f          // Distance to enter combat mode
#define DROID_BLOCK_RANGE 100.0f           // Distance to use block stance in combat
#define DROID_SHOOT_COOLDOWN 1.5f          // Seconds between attacks (normal)
#define DROID_CLIFF_SHOOT_COOLDOWN 0.75f   // Halved cooldown when cliff-blocked
#define DROID_SHOOT_ANIM_DURATION 1.25f    // Duration of sec_shoot animation
#define DROID_SHOOT_PROJECTILE_TIME 0.625f // Fire projectile at animation midpoint
#define DROID_BULLET_SPEED 100.0f          // Projectile travel speed
#define DROID_BULLET_LIFETIME 3.0f         // Seconds before projectile despawns
#define DROID_BULLET_DAMAGE 1              // Damage dealt by projectile
#define DROID_BULLET_RADIUS 12.0f          // Collision radius for hitting player
#define DROID_MAX_PROJECTILES 4            // Max active projectiles per droid
#define DROID_WALK_SPEED 30.0f             // Movement speed (units/sec)
#define DROID_TURN_SPEED 2.0f              // Turn rate (radians/sec)
#define DROID_IDLE_PAUSE_MIN 1.0f          // Minimum idle pause duration
#define DROID_IDLE_PAUSE_MAX 2.0f          // Maximum idle pause duration
#define DROID_CLIFF_CHECK_DIST 25.0f       // Forward distance to check for cliffs

// Animation indices (sec_idle=0, sec_walk=1, sec_block=2, sec_shoot=3 from GLB)
#define DROID_ANIM_IDLE 0     // sec_idle (1.208s)
#define DROID_ANIM_WALK 1     // sec_walk (0.833s)
#define DROID_ANIM_BLOCK 2    // sec_block (0.375s, single frame hold)
#define DROID_ANIM_SHOOT 3    // sec_shoot (1.250s, vulnerable, fire at 0.625s)

static void droid_sec_init(DecoInstance* inst, MapRuntime* map) {
    inst->state.droid.health = DROID_MAX_HEALTH;
    inst->state.droid.isAggro = false;
    inst->state.droid.isDead = false;
    inst->state.droid.shootCooldown = 0.0f;
    inst->state.droid.shootAnimTimer = 0.0f;
    inst->state.droid.hasFiredProjectile = false;
    inst->state.droid.deathTimer = 0.0f;
    inst->state.droid.currentAnim = DROID_ANIM_IDLE;
    inst->state.droid.velY = 0.0f;
    inst->state.droid.isGrounded = false;
    inst->state.droid.spawnX = inst->posX;
    inst->state.droid.spawnY = inst->posY;
    inst->state.droid.spawnZ = inst->posZ;
    inst->state.droid.spawnRotY = inst->rotY;
    inst->state.droid.moveDir = inst->rotY;
    inst->state.droid.walkSpeed = DROID_WALK_SPEED;
    inst->state.droid.idlePauseTimer = ((float)rand() / RAND_MAX) * (DROID_IDLE_PAUSE_MAX - DROID_IDLE_PAUSE_MIN) + DROID_IDLE_PAUSE_MIN;
    inst->state.droid.isIdling = true;  // Start with an idle pause
    inst->state.droid.cliffAhead = false;
    inst->state.droid.cliffShootCooldown = DROID_CLIFF_SHOOT_COOLDOWN;
    inst->state.droid.activeProjectiles = 0;
    for (int i = 0; i < DROID_MAX_PROJECTILES; i++) {
        inst->state.droid.projLife[i] = 0.0f;
    }

    // Skip per-instance skeleton in demo/replay mode
    extern bool g_demoMode;
    extern bool g_replayMode;
    if (g_demoMode || g_replayMode) {
        inst->hasOwnSkeleton = false;
        inst->animCount = 0;
        memset(&inst->skeleton, 0, sizeof(T3DSkeleton));
        return;
    }

    DecoTypeRuntime* droidType = map_get_deco_type(map, DECO_DROID_SEC);
    if (droidType && droidType->model && droidType->hasSkeleton) {
        inst->skeleton = t3d_skeleton_create(droidType->model);
        inst->hasOwnSkeleton = true;
        inst->animCount = 0;

        uint32_t animCount = t3d_model_get_animation_count(droidType->model);
        if (animCount > 0) {
            T3DChunkAnim* animChunks[animCount];
            uint32_t toLoad = animCount < MAX_DECO_ANIMS ? animCount : MAX_DECO_ANIMS;
            t3d_model_get_animations(droidType->model, animChunks);

            for (uint32_t i = 0; i < toLoad; i++) {
                T3DAnim anim = t3d_anim_create(droidType->model, animChunks[i]->name);
                t3d_anim_attach(&anim, &inst->skeleton);
                t3d_anim_set_looping(&anim, true);
                t3d_anim_set_playing(&anim, false);  // Start paused, will be activated on demand
                inst->anims[inst->animCount++] = anim;
            }
        }
    }
}

static void droid_sec_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // Projectiles first; they keep flying even after the droid dies
    for (int i = 0; i < DROID_MAX_PROJECTILES; i++) {
        if (inst->state.droid.projLife[i] > 0) {
            inst->state.droid.projPosX[i] += inst->state.droid.projVelX[i] * deltaTime;
            inst->state.droid.projPosY[i] += inst->state.droid.projVelY[i] * deltaTime;
            inst->state.droid.projPosZ[i] += inst->state.droid.projVelZ[i] * deltaTime;

            inst->state.droid.projLife[i] -= deltaTime;
            if (inst->state.droid.projLife[i] <= 0) {
                inst->state.droid.activeProjectiles--;
                continue;
            }

            float pdx = map->playerX - inst->state.droid.projPosX[i];
            float pdy = (map->playerY + 10.0f) - inst->state.droid.projPosY[i];  // Player center
            float pdz = map->playerZ - inst->state.droid.projPosZ[i];
            float distSq = pdx*pdx + pdy*pdy + pdz*pdz;

            if (distSq < DROID_BULLET_RADIUS * DROID_BULLET_RADIUS) {
                extern void player_take_damage(int damage);
                extern bool player_is_dead(void);

                if (!player_is_dead()) {
                    player_take_damage(DROID_BULLET_DAMAGE);
                    DECO_DEBUG("Droid projectile hit player!\n");
                }
                inst->state.droid.projLife[i] = 0.0f;
                inst->state.droid.activeProjectiles--;
            }
        }
    }

    if (inst->state.droid.isDead) {
        inst->state.droid.deathTimer += deltaTime;
        inst->state.droid.currentAnim = DROID_ANIM_IDLE;  // No death anim, just fade out

        if (inst->state.droid.deathTimer > 1.5f) {
            inst->active = false;

            // Death triggers linked objects permanently
            if (inst->activationId > 0) {
                activation_set(inst->activationId, true);
                DECO_DEBUG("Droid died! Set activationId=%d to true\n", inst->activationId);
            }
        }
        goto update_animation;
    }

    // Gravity and ground
    inst->state.droid.velY -= map->gravity;
    inst->posY += inst->state.droid.velY;

    if (map->mapLoader) {
        float groundY = maploader_get_ground_height(map->mapLoader, inst->posX, inst->posY + 50.0f, inst->posZ);

        // Decoration ground too (platforms)
        int myIndex = (int)(inst - map->decorations);
        float decoGroundY = map_get_deco_ground_height_ex(map, inst->posX, inst->posY, inst->posZ, myIndex);
        if (decoGroundY > groundY) {
            groundY = decoGroundY;
        }

        if (groundY > INVALID_GROUND_Y && inst->state.droid.velY <= 0 && inst->posY <= groundY + 1.0f) {
            inst->posY = groundY;
            inst->state.droid.velY = 0.0f;
            inst->state.droid.isGrounded = true;
        } else {
            inst->state.droid.isGrounded = false;
        }

        // Fell off the map: respawn
        if (inst->posY < -500.0f) {
            inst->posX = inst->state.droid.spawnX;
            inst->posY = inst->state.droid.spawnY;
            inst->posZ = inst->state.droid.spawnZ;
            inst->rotY = inst->state.droid.spawnRotY;
            inst->state.droid.velY = 0.0f;
            inst->state.droid.isGrounded = false;
            inst->state.droid.moveDir = inst->state.droid.spawnRotY;
            inst->state.droid.isAggro = false;
            inst->state.droid.isIdling = true;
            inst->state.droid.idlePauseTimer = 1.0f;  // Brief pause after respawn
            DECO_DEBUG("Security droid respawned at (%.1f, %.1f, %.1f)\n", inst->posX, inst->posY, inst->posZ);
            return;
        }
    }

    float dx = map->playerX - inst->posX;
    float dz = map->playerZ - inst->posZ;
    float distToPlayer = sqrtf(dx * dx + dz * dz);

    if (inst->state.droid.shootCooldown > 0) {
        inst->state.droid.shootCooldown -= deltaTime;
    }

    bool inCombatRange = (distToPlayer < DROID_COMBAT_RANGE);
    bool inBlockRange = (distToPlayer < DROID_BLOCK_RANGE);
    inst->state.droid.isAggro = inCombatRange;

    // Cliff check toward the player (combat) or moveDir (patrol)
    inst->state.droid.cliffAhead = false;
    float checkDir = inCombatRange ? atan2f(-dx, dz) : inst->state.droid.moveDir;
    float checkX = inst->posX - sinf(checkDir) * DROID_CLIFF_CHECK_DIST;
    float checkZ = inst->posZ + cosf(checkDir) * DROID_CLIFF_CHECK_DIST;
    float cliffY = maploader_get_ground_height(map->mapLoader, checkX, inst->posY + 50.0f, checkZ);
    if (cliffY < inst->posY - 50.0f || cliffY == INVALID_GROUND_Y) {
        inst->state.droid.cliffAhead = true;
    }

    // Shooting
    if (inst->state.droid.shootAnimTimer > 0) {
        inst->state.droid.shootAnimTimer -= deltaTime;
        inst->state.droid.currentAnim = DROID_ANIM_SHOOT;

        // Fire at the anim midpoint
        if (!inst->state.droid.hasFiredProjectile && 
            inst->state.droid.shootAnimTimer <= (DROID_SHOOT_ANIM_DURATION - DROID_SHOOT_PROJECTILE_TIME)) {
            inst->state.droid.hasFiredProjectile = true;

            int freeSlot = -1;
            for (int i = 0; i < DROID_MAX_PROJECTILES; i++) {
                if (inst->state.droid.projLife[i] <= 0) {
                    freeSlot = i;
                    break;
                }
            }

            if (freeSlot != -1) {
                float facingX = -sinf(inst->rotY);  // Inverted X
                float facingZ = cosf(inst->rotY);
                float rightX = cosf(inst->rotY);
                float rightZ = sinf(inst->rotY);
                
                // Spawn at the right arm: forward, to the side (negated), shoulder height
                inst->state.droid.projPosX[freeSlot] = inst->posX + facingX * 15.0f - rightX * 8.0f;
                inst->state.droid.projPosY[freeSlot] = inst->posY + 20.0f;
                inst->state.droid.projPosZ[freeSlot] = inst->posZ + facingZ * 15.0f - rightZ * 8.0f;

                float bdx = map->playerX - inst->state.droid.projPosX[freeSlot];
                float bdy = (map->playerY + 10.0f) - inst->state.droid.projPosY[freeSlot];  // Aim at player center
                float bdz = map->playerZ - inst->state.droid.projPosZ[freeSlot];
                float bdist = sqrtf(bdx*bdx + bdy*bdy + bdz*bdz);
                if (bdist > 0.01f) {
                    inst->state.droid.projVelX[freeSlot] = (bdx / bdist) * DROID_BULLET_SPEED;
                    inst->state.droid.projVelY[freeSlot] = (bdy / bdist) * DROID_BULLET_SPEED;
                    inst->state.droid.projVelZ[freeSlot] = (bdz / bdist) * DROID_BULLET_SPEED;
                }
                inst->state.droid.projLife[freeSlot] = DROID_BULLET_LIFETIME;
                inst->state.droid.activeProjectiles++;

                // No volume adjustment here; it conflicted with the mixer
                static int sfxChannel = SFX_CHANNEL_START;
                wav64_play(&sfxTurretZap, sfxChannel);
                sfxChannel = SFX_CHANNEL_START + ((sfxChannel - SFX_CHANNEL_START + 1) % SFX_CHANNEL_COUNT);

                DECO_DEBUG("Droid %d fired projectile %d!\n", inst->id, freeSlot);
            }
        }

        // Anim done: start cooldown (shorter if cliff-blocked)
        if (inst->state.droid.shootAnimTimer <= 0) {
            if (inst->state.droid.cliffAhead && inst->state.droid.isAggro) {
                inst->state.droid.shootCooldown = DROID_CLIFF_SHOOT_COOLDOWN;
            } else {
                inst->state.droid.shootCooldown = DROID_SHOOT_COOLDOWN;
            }
            inst->state.droid.hasFiredProjectile = false;
        }
        goto update_animation;
    }

    // Combat
    if (inst->state.droid.isAggro) {
        // Face the player (dx negated for X-axis facing)
        float targetAngle = atan2f(-dx, dz);
        float angleDiff = targetAngle - inst->rotY;
        
        while (angleDiff > 3.14159265f) angleDiff -= 6.28318530f;
        while (angleDiff < -3.14159265f) angleDiff += 6.28318530f;
        
        float maxTurn = DROID_TURN_SPEED * deltaTime;
        if (angleDiff > maxTurn) angleDiff = maxTurn;
        else if (angleDiff < -maxTurn) angleDiff = -maxTurn;
        inst->rotY += angleDiff;
        
        while (inst->rotY > 3.14159265f) inst->rotY -= 6.28318530f;
        while (inst->rotY < -3.14159265f) inst->rotY += 6.28318530f;

        // Within ~20 degrees
        bool facingPlayer = fabsf(angleDiff) < 0.35f;

        bool readyToAttack = (inst->state.droid.shootCooldown <= 0 && facingPlayer);

        // Attack
        if (readyToAttack) {
            inst->state.droid.shootAnimTimer = DROID_SHOOT_ANIM_DURATION;
            inst->state.droid.hasFiredProjectile = false;
            inst->state.droid.currentAnim = DROID_ANIM_SHOOT;
        }
        // Block: close and on cooldown
        else if (inBlockRange) {
            inst->state.droid.currentAnim = DROID_ANIM_BLOCK;
        }
        // Approach: no cliff, not too close, grounded
        else if (!inst->state.droid.cliffAhead && !inBlockRange && inst->state.droid.isGrounded) {
            float moveX = -sinf(inst->rotY) * inst->state.droid.walkSpeed * deltaTime;  // Inverted X
            float moveZ = cosf(inst->rotY) * inst->state.droid.walkSpeed * deltaTime;
            inst->posX += moveX;
            inst->posZ += moveZ;
            inst->state.droid.currentAnim = DROID_ANIM_WALK;
        }
        // Otherwise stand still
        else {
            inst->state.droid.currentAnim = DROID_ANIM_IDLE;
        }
    }
    // Patrol
    else {
        if (inst->state.droid.isIdling) {
            inst->state.droid.idlePauseTimer -= deltaTime;
            inst->state.droid.currentAnim = DROID_ANIM_IDLE;

            if (inst->state.droid.idlePauseTimer <= 0) {
                // Done idling, pick a random direction
                inst->state.droid.isIdling = false;
                inst->state.droid.moveDir = ((float)rand() / RAND_MAX) * 6.28318530f;
            }
        }
        else {
            // Cliff or airborne: idle and pick a new direction
            if (inst->state.droid.cliffAhead || !inst->state.droid.isGrounded) {
                inst->state.droid.isIdling = true;
                inst->state.droid.idlePauseTimer = ((float)rand() / RAND_MAX) * (DROID_IDLE_PAUSE_MAX - DROID_IDLE_PAUSE_MIN) + DROID_IDLE_PAUSE_MIN;
                inst->state.droid.currentAnim = DROID_ANIM_IDLE;
            } else {
                float moveX = -sinf(inst->state.droid.moveDir) * inst->state.droid.walkSpeed * deltaTime;  // Inverted X
                float moveZ = cosf(inst->state.droid.moveDir) * inst->state.droid.walkSpeed * deltaTime;
                inst->posX += moveX;
                inst->posZ += moveZ;

                float angleDiff = inst->state.droid.moveDir - inst->rotY;
                while (angleDiff > 3.14159265f) angleDiff -= 6.28318530f;
                while (angleDiff < -3.14159265f) angleDiff += 6.28318530f;
                float maxTurn = DROID_TURN_SPEED * deltaTime;
                if (angleDiff > maxTurn) angleDiff = maxTurn;
                else if (angleDiff < -maxTurn) angleDiff = -maxTurn;
                inst->rotY += angleDiff;
                while (inst->rotY > 3.14159265f) inst->rotY -= 6.28318530f;
                while (inst->rotY < -3.14159265f) inst->rotY += 6.28318530f;

                inst->state.droid.currentAnim = DROID_ANIM_WALK;

                if (((float)rand() / RAND_MAX) < 0.002f) {  // ~0.2% chance per frame (6% per second at 30fps)
                    inst->state.droid.isIdling = true;
                    inst->state.droid.idlePauseTimer = ((float)rand() / RAND_MAX) * (DROID_IDLE_PAUSE_MAX - DROID_IDLE_PAUSE_MIN) + DROID_IDLE_PAUSE_MIN;
                }
            }
        }
    }

update_animation:
    if (inst->hasOwnSkeleton && skeleton_is_valid(&inst->skeleton) && inst->animCount > 0) {
        int animIdx = inst->state.droid.currentAnim;
        
        if (animIdx >= (int)inst->animCount) {
            animIdx = 0;
        }
        
        if (animIdx >= 0 && animIdx < (int)inst->animCount) {
            T3DAnim* anim = &inst->anims[animIdx];
            
            // sec_block is a single-frame hold
            if (animIdx == DROID_ANIM_BLOCK) {
                t3d_anim_set_looping(anim, false);
                t3d_anim_set_time(anim, 0.0f);
                t3d_anim_set_playing(anim, false);
            } else {
                t3d_anim_set_looping(anim, true);
                t3d_anim_set_playing(anim, true);
            }
            
            t3d_anim_attach(anim, &inst->skeleton);
            t3d_anim_update(anim, deltaTime);
        }
        t3d_skeleton_update(&inst->skeleton);
    }
}

static void droid_sec_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map; (void)px; (void)py; (void)pz;
    // Touching doesn't hurt, only bullets do. Spin attack damage is in game.c.
}

// Droid bullet
static void droid_bullet_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.bullet.velX = 0.0f;
    inst->state.bullet.velY = 0.0f;
    inst->state.bullet.velZ = 0.0f;
    inst->state.bullet.lifetime = DROID_BULLET_LIFETIME;
    inst->state.bullet.ownerIndex = -1;
}

static void droid_bullet_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    inst->posX += inst->state.bullet.velX * deltaTime;
    inst->posY += inst->state.bullet.velY * deltaTime;
    inst->posZ += inst->state.bullet.velZ * deltaTime;

    inst->state.bullet.lifetime -= deltaTime;
    if (inst->state.bullet.lifetime <= 0) {
        inst->active = false;
        return;
    }

    float dx = map->playerX - inst->posX;
    float dy = (map->playerY + 10.0f) - inst->posY;  // Player center
    float dz = map->playerZ - inst->posZ;
    float distSq = dx*dx + dy*dy + dz*dz;

    #define BULLET_HIT_RADIUS 12.0f
    if (distSq < BULLET_HIT_RADIUS * BULLET_HIT_RADIUS) {
        // player_take_damage handles invincibility
        extern void player_take_damage(int damage);
        extern bool player_is_dead(void);

        if (!player_is_dead()) {
            player_take_damage(DROID_BULLET_DAMAGE);
            DECO_DEBUG("Bullet hit player!\n");
        }
        inst->active = false;
    }
}

static void droid_bullet_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    // Collision is handled in update for bullets
}

// Elevator
static void elevator_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.elevator.elevatorY = inst->posY;
    inst->state.elevator.targetY = inst->posY;
    inst->state.elevator.speed = ELEVATOR_SPEED;
    inst->state.elevator.lastDelta = 0.0f;
    inst->state.elevator.moving = false;
}

static void elevator_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
    bool playerOnElevator = false;

    if (decoType && decoType->loaded && decoType->collision) {
        playerOnElevator = deco_check_inside_volume_cached_rotated(decoType,
            px, py, pz, 5.0f, 0.0f,  // Small tolerance for foot placement, no radius expansion
            inst->posX, inst->posY, inst->posZ,
            inst->scaleX, inst->scaleY, inst->scaleZ,
            inst->rotY);
    }

    if (playerOnElevator) {
        inst->state.elevator.targetY = inst->state.elevator.elevatorY + ELEVATOR_RISE_HEIGHT;
        inst->state.elevator.moving = true;
    } else {
        inst->state.elevator.targetY = inst->state.elevator.elevatorY;
        inst->state.elevator.moving = (inst->posY != inst->state.elevator.elevatorY);
    }

    inst->state.elevator.lastDelta = 0.0f;

    if (inst->state.elevator.moving) {
        float prevY = inst->posY;
        float diff = inst->state.elevator.targetY - inst->posY;

        if (fabsf(diff) > ELEVATOR_STOP_THRESHOLD) {
            float movement = (diff > 0.0f ? 1.0f : -1.0f) * inst->state.elevator.speed * deltaTime;

            if (fabsf(movement) > fabsf(diff)) {
                inst->posY = inst->state.elevator.targetY;
            } else {
                inst->posY += movement;
            }

            // Delta used to carry the player
            inst->state.elevator.lastDelta = inst->posY - prevY;
        } else {
            inst->posY = inst->state.elevator.targetY;
            inst->state.elevator.moving = false;
        }
    }
}

// Transition collision
static void transition_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    // targetLevel/targetSpawn come from level_load; only reset triggered
    inst->state.transition.triggered = false;
}

static void transition_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map; (void)px; (void)py; (void)pz;

    extern void trigger_level_transition(int targetLevel, int targetSpawn);
    extern bool g_playerIsRespawning;

    // Not while respawning (a checkpoint next to a transition would fire it)
    if (g_playerIsRespawning) {
        return;
    }

    if (!inst->state.transition.triggered) {
        inst->state.transition.triggered = true;
        debugf("Transition triggered: Level %d, Spawn %d\n",
            inst->state.transition.targetLevel,
            inst->state.transition.targetSpawn);
        trigger_level_transition(inst->state.transition.targetLevel, inst->state.transition.targetSpawn);
    }
}

// Immediate level transition
// Fade to black, no celebration
static void level_transition_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.transition.triggered = false;
}

static void level_transition_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map; (void)px; (void)py; (void)pz;

    extern void trigger_immediate_level_transition(int targetLevel, int targetSpawn);
    extern bool g_playerIsRespawning;

    if (g_playerIsRespawning) {
        return;
    }

    if (!inst->state.transition.triggered) {
        inst->state.transition.triggered = true;
        debugf("Immediate level transition: Level %d, Spawn %d\n",
            inst->state.transition.targetLevel,
            inst->state.transition.targetSpawn);
        trigger_immediate_level_transition(inst->state.transition.targetLevel, inst->state.transition.targetSpawn);
    }
}

// Sign
// Tilts when the player stands on the board, not the pole

#define SIGN_BOARD_MIN_Y 0.0f       // Sign board starts at this height above base
#define SIGN_BOARD_RADIUS 35.0f     // How far sign board extends from center
#define SIGN_POLE_RADIUS 5.0f       // Pole is thin, don't tilt for pole
#define SIGN_BOARD_RADIUS_SQ (SIGN_BOARD_RADIUS * SIGN_BOARD_RADIUS)
#define SIGN_POLE_RADIUS_SQ  (SIGN_POLE_RADIUS * SIGN_POLE_RADIUS)
#define SIGN_TILT_MAX 0.8f          // Max tilt in radians (~45 degrees)
#define SIGN_TILT_SPRING 12.0f      // Spring constant for returning to neutral
#define SIGN_TILT_DAMPING 5.0f      // Damping to prevent oscillation
#define SIGN_TILT_STRENGTH 0.8f     // How much player weight tilts the sign

static void sign_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.sign.tilt = 0.0f;
    inst->state.sign.tiltVel = 0.0f;
    inst->state.sign.baseRotY = inst->rotY;
    inst->state.sign.playerOnSign = false;
}

static void sign_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)deltaTime;
    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    float dx = px - inst->posX;
    float dz = pz - inst->posZ;
    float distXZSq = dx * dx + dz * dz;
    float heightAboveSign = py - inst->posY;

    bool onSignBoard = false;
    if (heightAboveSign >= SIGN_BOARD_MIN_Y && heightAboveSign <= SIGN_BOARD_MIN_Y + 20.0f) {
        if (distXZSq > SIGN_POLE_RADIUS_SQ && distXZSq < SIGN_BOARD_RADIUS_SQ) {
            onSignBoard = true;
        }
    }

    inst->state.sign.playerOnSign = onSignBoard;

    // Tilt toward whichever side the player is on
    float targetTilt = 0.0f;

    if (onSignBoard && distXZSq > 0.0001f) {
        float distXZ = sqrtf(distXZSq);
        float tiltAmount = (distXZ / SIGN_BOARD_RADIUS) * SIGN_TILT_STRENGTH;
        targetTilt = (dx > 0 ? -1.0f : 1.0f) * tiltAmount;
    }

    // Spring physics
    float force = (targetTilt - inst->state.sign.tilt) * SIGN_TILT_SPRING
                  - inst->state.sign.tiltVel * SIGN_TILT_DAMPING;

    inst->state.sign.tiltVel += force * deltaTime;
    inst->state.sign.tilt += inst->state.sign.tiltVel * deltaTime;

    if (inst->state.sign.tilt > SIGN_TILT_MAX) inst->state.sign.tilt = SIGN_TILT_MAX;
    if (inst->state.sign.tilt < -SIGN_TILT_MAX) inst->state.sign.tilt = -SIGN_TILT_MAX;

    // rotX is applied before rotY
    inst->rotX = inst->state.sign.tilt;
    inst->rotY = inst->state.sign.baseRotY;
    inst->rotZ = 0.0f;
}

// Hanging platform
// Swings Y back and forth by 15 degrees

#define HANGING_SPIN_AMPLITUDE 0.2618f  // 15 degrees in radians
#define HANGING_SPIN_SPEED     1.5f     // Radians per second (~2.4 seconds per full cycle)

static void hanging_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.hanging.baseRotY = inst->rotY;
    // Random initial phase so multiple platforms don't sync
    inst->state.hanging.spinPhase = ((float)(inst->id % 100) / 100.0f) * 6.2831f;  // 0 to 2*PI
    inst->state.hanging.spinSpeed = HANGING_SPIN_SPEED;
    inst->state.hanging.spinAmplitude = HANGING_SPIN_AMPLITUDE;
    inst->state.hanging.prevRotY = inst->rotY;
    inst->state.hanging.playerDeltaX = 0.0f;
    inst->state.hanging.playerDeltaZ = 0.0f;
    inst->state.hanging.playerOnPlatform = false;
}

static void hanging_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    inst->state.hanging.playerDeltaX = 0.0f;
    inst->state.hanging.playerDeltaZ = 0.0f;
    inst->state.hanging.playerOnPlatform = false;

    float prevRotY = inst->rotY;

    inst->state.hanging.spinPhase += inst->state.hanging.spinSpeed * deltaTime;
    if (inst->state.hanging.spinPhase > 6.2831f) {
        inst->state.hanging.spinPhase -= 6.2831f;  // Keep in 0 to 2*PI range
    }

    // Sinusoidal swing around the base rotation
    inst->rotY = inst->state.hanging.baseRotY +
                 sinf(inst->state.hanging.spinPhase) * inst->state.hanging.spinAmplitude;

    float deltaAngle = inst->rotY - prevRotY;

    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    float dx = px - inst->posX;
    float dz = pz - inst->posZ;
    float distSq = dx*dx + dz*dz;
    if (distSq > 10000.0f) {  // ~100 units
        return;
    }

    // Player-on-platform test, same triangle loop as moveplat_update
    DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
    bool playerOn = false;

    if (decoType && decoType->collision) {
        CollisionMesh* mesh = decoType->collision;

        float cosR = fm_cosf(inst->rotY);
        float sinR = fm_sinf(inst->rotY);

        for (int i = 0; i < mesh->count && !playerOn; i++) {
            CollisionTriangle* t = &mesh->triangles[i];

            // Triangle to world space: scale, rotate Y, translate
            float sx0 = t->x0 * inst->scaleX;
            float sz0 = t->z0 * inst->scaleZ;
            float x0 = sx0 * cosR - sz0 * sinR + inst->posX;
            float y0 = t->y0 * inst->scaleY + inst->posY;
            float z0 = sx0 * sinR + sz0 * cosR + inst->posZ;
            float sx1 = t->x1 * inst->scaleX;
            float sz1 = t->z1 * inst->scaleZ;
            float x1 = sx1 * cosR - sz1 * sinR + inst->posX;
            float y1 = t->y1 * inst->scaleY + inst->posY;
            float z1 = sx1 * sinR + sz1 * cosR + inst->posZ;
            float sx2 = t->x2 * inst->scaleX;
            float sz2 = t->z2 * inst->scaleZ;
            float x2 = sx2 * cosR - sz2 * sinR + inst->posX;
            float y2 = t->y2 * inst->scaleY + inst->posY;
            float z2 = sx2 * sinR + sz2 * cosR + inst->posZ;

            // AABB culling
            float minX = fminf(fminf(x0, x1), x2);
            float maxX = fmaxf(fmaxf(x0, x1), x2);
            float minZ = fminf(fminf(z0, z1), z2);
            float maxZ = fmaxf(fmaxf(z0, z1), z2);
            if (px < minX - 5.0f || px > maxX + 5.0f || pz < minZ - 5.0f || pz > maxZ + 5.0f) continue;

            // Point in triangle, projected onto XZ
            float v0x = x2 - x0, v0z = z2 - z0;
            float v1x = x1 - x0, v1z = z1 - z0;
            float v2x = px - x0, v2z = pz - z0;

            float dot00 = v0x * v0x + v0z * v0z;
            float dot01 = v0x * v1x + v0z * v1z;
            float dot02 = v0x * v2x + v0z * v2z;
            float dot11 = v1x * v1x + v1z * v1z;
            float dot12 = v1x * v2x + v1z * v2z;

            float denom = dot00 * dot11 - dot01 * dot01;
            if (fabsf(denom) < 0.0001f) continue;  // Degenerate triangle

            float invDenom = 1.0f / denom;
            float u = (dot11 * dot02 - dot01 * dot12) * invDenom;
            float v = (dot00 * dot12 - dot01 * dot02) * invDenom;

            if (u >= -0.1f && v >= -0.1f && (u + v) <= 1.1f) {
                float triY = y0 + u * (y2 - y0) + v * (y1 - y0);
                if (py >= triY - 5.0f && py <= triY + 25.0f) {
                    playerOn = true;
                }
            }
        }
    }

    if (!playerOn) {
        return;
    }

    inst->state.hanging.playerOnPlatform = true;

    // Rotate the player around the platform center by the delta angle
    float relX = px - inst->posX;
    float relZ = pz - inst->posZ;

    float c = fast_cos(deltaAngle);
    float s = fast_sin(deltaAngle);
    float newRelX = relX * c - relZ * s;
    float newRelZ = relX * s + relZ * c;

    inst->state.hanging.playerDeltaX = newRelX - relX;
    inst->state.hanging.playerDeltaZ = newRelZ - relZ;
}

// Slime
// Jumping enemy with spring-mass jiggle

#define SLIME_JUMP_VELOCITY 10.0f       // Jump strength (higher = bouncier arc)
#define SLIME_JUMP_MIN_TIME 2.0f        // Minimum time between jumps
#define SLIME_JUMP_MAX_TIME 3.0f        // Maximum time between jumps
#define SLIME_MOVE_SPEED_BASE 40.0f     // Base horizontal movement speed (scaled by size)
#define SLIME_AGGRO_RANGE 120.0f        // Distance to detect player
#define SLIME_DEAGGRO_RANGE 200.0f      // Distance to stop chasing

// Spring constants for jiggle (F = -k*x - damping*v)
#define SLIME_JIGGLE_SPRING 50.0f       // Spring stiffness for XZ jiggle (lower = wobblier)
#define SLIME_JIGGLE_DAMPING 2.0f       // Damping for XZ jiggle (lower = longer wobble)
#define SLIME_JIGGLE_MAX 1.2f           // Maximum jiggle offset (higher = more extreme)

// Spring constants for vertical stretch
#define SLIME_STRETCH_SPRING 80.0f      // Spring stiffness for Y stretch
#define SLIME_STRETCH_DAMPING 4.5f      // Damping for Y stretch
#define SLIME_LAND_SQUASH 0.5f          // Squash amount on landing
#define SLIME_JUMP_STRETCH 1.4f         // Stretch amount when jumping

// Slime size thresholds (based on scaleX)
#define SLIME_SCALE_LARGE 1.5f          // >= 1.5 is large (3 HP, splits into 2 medium)
#define SLIME_SCALE_MEDIUM 1.0f         // >= 1.0 is medium (2 HP, splits into 2 small)
#define SLIME_SCALE_SMALL 0.5f          // >= 0.5 is small (1 HP, no split)
#define SLIME_CHILD_SCALE 0.65f         // Children are 65% of parent scale
#define SLIME_MERGE_RANGE 20.0f         // Distance for slimes to merge
#define SLIME_MERGE_COOLDOWN 3.0f       // Seconds before slime can merge after spawning

// Lava slime texture scrolling (shared by all lava slimes)
#define LAVASLIME_TEXTURE_SPEED 0.03f   // Slow lava flow speed (cycles per second)
static float g_lavaSlimeOffset = 0.0f;  // Global shared offset for all lava slime instances
static inline float lavaslime_get_offset(void) { return g_lavaSlimeOffset; }

static void slime_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.slime.velX = 0.0f;
    inst->state.slime.velY = 0.0f;
    inst->state.slime.velZ = 0.0f;
    inst->state.slime.isGrounded = false;
    inst->state.slime.jumpTimer = 0.5f + (rand() % 100) / 100.0f;  // Stagger initial jumps
    inst->state.slime.moveDir = ((float)(rand() % 628) / 100.0f) - 3.14f;
    inst->state.slime.windupTimer = 0.0f;

    inst->state.slime.jiggleX = 0.0f;
    inst->state.slime.jiggleZ = 0.0f;
    inst->state.slime.jiggleVelX = 0.0f;
    inst->state.slime.jiggleVelZ = 0.0f;

    inst->state.slime.stretchY = 1.0f;
    inst->state.slime.stretchVelY = 0.0f;

    inst->state.slime.isAggro = false;
    inst->state.slime.attackCooldown = 0.0f;

    if (inst->scaleX >= SLIME_SCALE_LARGE) {
        inst->state.slime.health = 3;
    } else if (inst->scaleX >= SLIME_SCALE_MEDIUM) {
        inst->state.slime.health = 2;
    } else {
        inst->state.slime.health = 1;
    }
    inst->state.slime.pendingSplit = false;
    inst->state.slime.mergeTimer = SLIME_MERGE_COOLDOWN;  // New slimes can't merge immediately
    inst->state.slime.shakeTimer = 0.0f;
    inst->state.slime.isDying = false;
    inst->state.slime.deathTimer = 0.0f;
    inst->state.slime.invincibleTimer = 0.0f;

    inst->state.slime.decalHead = 0;
    inst->state.slime.decalCount = 0;
    inst->state.slime.decalScale = inst->scaleX * 15.0f;
    for (int i = 0; i < 5; i++) {
        inst->state.slime.decalAlpha[i] = 0.0f;
    }

    inst->state.slime.spawnX = inst->posX;
    inst->state.slime.spawnY = inst->posY;
    inst->state.slime.spawnZ = inst->posZ;
    inst->state.slime.spawnRotY = inst->rotY;
}

static void slime_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
#ifndef NDEBUG
    g_slimeUpdateCount++;
    uint32_t t0, t1;
#endif

    // Shared lava texture offset. Runs once per lava slime per frame, so more slimes = faster scroll.
    if (inst->type == DECO_SLIME_LAVA) {
        g_lavaSlimeOffset += LAVASLIME_TEXTURE_SPEED * deltaTime;
        if (g_lavaSlimeOffset >= 1.0f) {
            g_lavaSlimeOffset -= 1.0f;
        }
    }

    if (inst->state.slime.invincibleTimer > 0.0f) {
        inst->state.slime.invincibleTimer -= deltaTime;
    }

    // Death anim
    if (inst->state.slime.isDying) {
        inst->state.slime.deathTimer += deltaTime;

        // Jiggle violently while dying
        inst->state.slime.jiggleVelX += ((rand() % 100) - 50) / 10.0f * deltaTime;
        inst->state.slime.jiggleVelZ += ((rand() % 100) - 50) / 10.0f * deltaTime;

        // Flatten and shrink over 0.4s
        float deathDuration = 0.4f;
        float progress = inst->state.slime.deathTimer / deathDuration;
        if (progress > 1.0f) progress = 1.0f;

        float originalScale = (inst->scaleX >= SLIME_SCALE_LARGE) ? SLIME_SCALE_LARGE :
                              (inst->scaleX >= SLIME_SCALE_MEDIUM) ? SLIME_SCALE_MEDIUM : SLIME_SCALE_SMALL;

        // Flatten vertically (Y shrinks faster) while XZ expands slightly then shrinks
        float yScale = originalScale * (1.0f - progress);
        float xzScale = originalScale * (1.0f + 0.3f * progress) * (1.0f - progress * 0.8f);  // XZ expands then shrinks
        inst->scaleX = xzScale;
        inst->scaleY = yScale;
        inst->scaleZ = xzScale;

        // Override the spring, keep it flat
        inst->state.slime.stretchY = 0.3f * (1.0f - progress);

        // Fully flat: particles, then split or die
        if (inst->state.slime.deathTimer >= deathDuration) {
            game_spawn_splash_particles(inst->posX, inst->posY, inst->posZ, 20, 30, 20, 40);

            // Death decal (larger, outlives the slime)
            game_spawn_death_decal(inst->posX, inst->posY + 0.5f, inst->posZ, originalScale * 50.0f, inst->type == DECO_SLIME_LAVA);

            if (inst->state.slime.pendingSplit) {
                // Split into three smaller ones
                inst->state.slime.pendingSplit = false;

                float spawnOffset = 25.0f;
                float angle = ((float)(rand() % 628) / 100.0f);

                // Three children 120 degrees apart, only if there's room in the deco array
                int slotsAvailable = 0;
                for (int j = 0; j < map->decoCount; j++) {
                    if (!map->decorations[j].active) slotsAvailable++;
                }
                slotsAvailable += (MAX_DECORATIONS - map->decoCount);
                int slimesToSpawn = (slotsAvailable < 3) ? slotsAvailable : 3;

                for (int i = 0; i < slimesToSpawn; i++) {
                    float offsetAngle = angle + (i * 2.094f);  // 120 degrees apart (2*PI/3)
                    float spawnX = inst->posX + cosf(offsetAngle) * spawnOffset;
                    float spawnZ = inst->posZ + sinf(offsetAngle) * spawnOffset;

                    // Reuse an inactive slot, else grow decoCount
                    int slotFound = -1;
                    for (int j = 0; j < map->decoCount; j++) {
                        if (!map->decorations[j].active) {
                            slotFound = j;
                            break;
                        }
                    }
                    if (slotFound < 0 && map->decoCount < MAX_DECORATIONS) {
                        slotFound = map->decoCount;
                        map->decoCount++;
                    }

                    if (slotFound >= 0) {
                        DecoInstance* newSlime = &map->decorations[slotFound];
                        newSlime->type = inst->type;  // Spawn same type (DECO_SLIME or DECO_SLIME_LAVA)
                        newSlime->active = true;
                        newSlime->initialized = true;
                        newSlime->hasOwnSkeleton = false;  // Slimes don't have per-instance skeletons
                        newSlime->animCount = 0;
                        // Reused slot may hold a stale skeleton
                        memset(&newSlime->skeleton, 0, sizeof(T3DSkeleton));
                        newSlime->id = map->nextDecoId++;
                        newSlime->posX = spawnX;
                        newSlime->posY = inst->posY + 15.0f;  // Spawn well above ground
                        newSlime->posZ = spawnZ;
                        newSlime->scaleX = SLIME_SCALE_SMALL;
                        newSlime->scaleY = SLIME_SCALE_SMALL;
                        newSlime->scaleZ = SLIME_SCALE_SMALL;
                        newSlime->rotY = 0.0f;
                        slime_init(newSlime, map);
                        // Pop up and outward when spawning
                        newSlime->state.slime.velY = 8.0f;
                        newSlime->state.slime.velX = cosf(offsetAngle) * 5.0f;
                        newSlime->state.slime.velZ = sinf(offsetAngle) * 5.0f;
                        newSlime->state.slime.isGrounded = false;
                        // 1s spawn invincibility
                        newSlime->state.slime.invincibleTimer = 1.0f;
                    }
                }
            }

            inst->active = false;
        }

        // Still update spring physics for jiggle while dying
        goto spring_physics;
    }

    // For landing detection
    bool wasGrounded = inst->state.slime.isGrounded;
    float prevVelY = inst->state.slime.velY;

#ifndef NDEBUG
    t0 = TICKS_READ();
#endif
    float dx = map->playerX - inst->posX;
    float dz = map->playerZ - inst->posZ;
    float distSq = dx * dx + dz * dz;

    if (distSq < SLIME_AGGRO_RANGE * SLIME_AGGRO_RANGE) {
        inst->state.slime.isAggro = true;
    } else if (distSq > SLIME_DEAGGRO_RANGE * SLIME_DEAGGRO_RANGE) {
        inst->state.slime.isAggro = false;
    }

    float targetDir = 0.0f;
    if (inst->state.slime.isAggro && distSq > 1.0f) {
        targetDir = atan2f(dx, dz);
    } 

    if (inst->state.slime.isGrounded && !inst->state.slime.isDying && inst->state.slime.isAggro) {
        // Windup
        const float WINDUP_DURATION = 0.5f;  // Half second anticipation
        const float WINDUP_SQUASH = 0.35f;   // Squash down to 35% height

        if (inst->state.slime.windupTimer > 0.0f) {
            inst->state.slime.windupTimer -= deltaTime;

            // Anticipation squash, eased in
            float windupProgress = 1.0f - (inst->state.slime.windupTimer / WINDUP_DURATION);
            float easedProgress = windupProgress * windupProgress;
            inst->state.slime.stretchY = 1.0f - easedProgress * (1.0f - WINDUP_SQUASH);
            inst->state.slime.stretchVelY = 0.0f;  // Hold the squash

            // Vibrate/tremble during windup (gets stronger near end)
            float trembleStrength = windupProgress * 0.4f;
            inst->state.slime.jiggleX = ((rand() % 100) - 50) / 100.0f * trembleStrength;
            inst->state.slime.jiggleZ = ((rand() % 100) - 50) / 100.0f * trembleStrength;

            if (inst->state.slime.windupTimer <= 0.0f) {
                // Smaller = faster: 1/sqrt(scale), so 0.5 -> ~1.4x, 2.0 -> ~0.7x
                float sizeSpeedMult = 1.0f / sqrtf(inst->scaleX);
                float moveSpeed = SLIME_MOVE_SPEED_BASE * sizeSpeedMult;

                inst->state.slime.velY = SLIME_JUMP_VELOCITY;
                inst->state.slime.velX = sinf(targetDir) * moveSpeed * 0.08f;
                inst->state.slime.velZ = cosf(targetDir) * moveSpeed * 0.08f;
                inst->state.slime.isGrounded = false;
                inst->state.slime.jumpTimer = SLIME_JUMP_MIN_TIME +
                    (rand() % (int)((SLIME_JUMP_MAX_TIME - SLIME_JUMP_MIN_TIME) * 100)) / 100.0f;

                // Big stretch on release
                inst->state.slime.stretchY = SLIME_JUMP_STRETCH;
                inst->state.slime.stretchVelY = 5.0f;  // Strong upward for bounce feel

                float jiggleImpulse = 1.0f;
                inst->state.slime.jiggleVelX = sinf(targetDir) * jiggleImpulse;
                inst->state.slime.jiggleVelZ = cosf(targetDir) * jiggleImpulse;
            }
        } else {
            inst->state.slime.jumpTimer -= deltaTime;

            if (inst->state.slime.jumpTimer <= 0.0f) {
                // Wind up before jumping
                inst->state.slime.windupTimer = WINDUP_DURATION;
            }
        }
    }
#ifndef NDEBUG
    t1 = TICKS_READ();
    g_slimeMathTicks += (t1 - t0);
#endif

    inst->state.slime.velY -= map->gravity * deltaTime * 60.0f;

    inst->posX += inst->state.slime.velX;
    inst->posY += inst->state.slime.velY;
    inst->posZ += inst->state.slime.velZ;

    // Fell off the map
    if (inst->posY < -500.0f) {
        inst->active = false;
        return;
    }

    // Skip collision while sitting grounded waiting to jump
    bool needsCollision = !wasGrounded ||
                          inst->state.slime.velY != 0.0f ||
                          inst->state.slime.velX != 0.0f ||
                          inst->state.slime.velZ != 0.0f;

    if (map->mapLoader && needsCollision) {
        int myIndex = (int)(inst - map->decorations);

#ifndef NDEBUG
        t0 = TICKS_READ();
#endif
        float groundY = maploader_get_ground_height(map->mapLoader, inst->posX, inst->posY + 20.0f, inst->posZ);
#ifndef NDEBUG
        t1 = TICKS_READ();
        g_slimeGroundTicks += (t1 - t0);
        t0 = TICKS_READ();
#endif
        float decoGroundY = map_get_deco_ground_height_ex(map, inst->posX, inst->posY + 20.0f, inst->posZ, myIndex);
#ifndef NDEBUG
        t1 = TICKS_READ();
        g_slimeDecoGroundTicks += (t1 - t0);
#endif

        if (decoGroundY > groundY) groundY = decoGroundY;

        inst->state.slime.isGrounded = false;
        if (groundY > INVALID_GROUND_Y && inst->state.slime.velY <= 0 && inst->posY <= groundY + 1.0f) {
            inst->posY = groundY;
            inst->state.slime.isGrounded = true;

            // Landing: squash and jiggle scaled by impact speed
            if (!wasGrounded && prevVelY < -1.0f) {
                float impactStrength = -prevVelY / 8.0f;
                if (impactStrength > 1.0f) impactStrength = 1.0f;

                inst->state.slime.stretchY = 1.0f - (1.0f - SLIME_LAND_SQUASH) * impactStrength;
                inst->state.slime.stretchVelY = -2.0f * impactStrength;  // Downward for bounce back

                inst->state.slime.jiggleVelX += ((rand() % 200) - 100) / 100.0f * impactStrength;
                inst->state.slime.jiggleVelZ += ((rand() % 200) - 100) / 100.0f * impactStrength;

                // Oil decal
                int slot = inst->state.slime.decalHead % 5;  // Ring buffer of 5
                inst->state.slime.decalX[slot] = inst->posX;
                inst->state.slime.decalY[slot] = groundY + 0.5f;  // Slightly above ground
                inst->state.slime.decalZ[slot] = inst->posZ;
                inst->state.slime.decalAlpha[slot] = 1.0f;
                inst->state.slime.decalHead = (slot + 1) % 5;
                if (inst->state.slime.decalCount < 5) inst->state.slime.decalCount++;

                // Oil splash, dark purple
                int numParticles = 4 + (int)(impactStrength * 4);
                game_spawn_splash_particles(inst->posX, groundY, inst->posZ, numParticles, 30, 20, 40);
            }

            inst->state.slime.velX = 0.0f;
            inst->state.slime.velY = 0.0f;
            inst->state.slime.velZ = 0.0f;
        }

        // Walls, only when moving
        if (inst->state.slime.velX != 0.0f || inst->state.slime.velZ != 0.0f) {
#ifndef NDEBUG
            t0 = TICKS_READ();
#endif
            float pushX = 0.0f, pushZ = 0.0f;
            if (maploader_check_walls(map->mapLoader, inst->posX, inst->posY, inst->posZ,
                    ENEMY_RADIUS, ENEMY_HEIGHT, &pushX, &pushZ)) {
                inst->posX += pushX;
                inst->posZ += pushZ;
                inst->state.slime.jiggleVelX -= pushX * 2.0f;
                inst->state.slime.jiggleVelZ -= pushZ * 2.0f;
            }
#ifndef NDEBUG
            t1 = TICKS_READ();
            g_slimeWallTicks += (t1 - t0);
#endif
        }
    }

    // Negated: the model faces the other way
    inst->rotY = -targetDir;

    // Spring physics: F = -k*x - damping*v
spring_physics:
#ifndef NDEBUG
    t0 = TICKS_READ();
#endif

    // XZ jiggle spring (point mass oscillation)
    float forceX = -SLIME_JIGGLE_SPRING * inst->state.slime.jiggleX
                   - SLIME_JIGGLE_DAMPING * inst->state.slime.jiggleVelX;
    float forceZ = -SLIME_JIGGLE_SPRING * inst->state.slime.jiggleZ
                   - SLIME_JIGGLE_DAMPING * inst->state.slime.jiggleVelZ;

    inst->state.slime.jiggleVelX += forceX * deltaTime;
    inst->state.slime.jiggleVelZ += forceZ * deltaTime;
    inst->state.slime.jiggleX += inst->state.slime.jiggleVelX * deltaTime;
    inst->state.slime.jiggleZ += inst->state.slime.jiggleVelZ * deltaTime;

    if (inst->state.slime.jiggleX > SLIME_JIGGLE_MAX) inst->state.slime.jiggleX = SLIME_JIGGLE_MAX;
    if (inst->state.slime.jiggleX < -SLIME_JIGGLE_MAX) inst->state.slime.jiggleX = -SLIME_JIGGLE_MAX;
    if (inst->state.slime.jiggleZ > SLIME_JIGGLE_MAX) inst->state.slime.jiggleZ = SLIME_JIGGLE_MAX;
    if (inst->state.slime.jiggleZ < -SLIME_JIGGLE_MAX) inst->state.slime.jiggleZ = -SLIME_JIGGLE_MAX;

    float stretchForce = -SLIME_STRETCH_SPRING * (inst->state.slime.stretchY - 1.0f)
                         - SLIME_STRETCH_DAMPING * inst->state.slime.stretchVelY;
    inst->state.slime.stretchVelY += stretchForce * deltaTime;
    inst->state.slime.stretchY += inst->state.slime.stretchVelY * deltaTime;

    // Allow extreme squash/stretch
    if (inst->state.slime.stretchY < 0.25f) inst->state.slime.stretchY = 0.25f;
    if (inst->state.slime.stretchY > 1.8f) inst->state.slime.stretchY = 1.8f;

#ifndef NDEBUG
    t1 = TICKS_READ();
    g_slimeSpringTicks += (t1 - t0);
#endif

    if (inst->state.slime.attackCooldown > 0.0f) {
        inst->state.slime.attackCooldown -= deltaTime;
    }

    if (inst->state.slime.mergeTimer > 0.0f) {
        inst->state.slime.mergeTimer -= deltaTime;
    }

    if (inst->state.slime.shakeTimer > 0.0f) {
        inst->state.slime.shakeTimer -= deltaTime;
    }

    // Merge with a nearby grounded slime of the same type
    if (inst->state.slime.isGrounded && inst->state.slime.mergeTimer <= 0.0f) {
        for (int i = 0; i < map->decoCount; i++) {
            DecoInstance* other = &map->decorations[i];

            if (other == inst || !other->active || other->type != inst->type) continue;
            if (!other->state.slime.isGrounded || other->state.slime.mergeTimer > 0.0f) continue;
            if (other->state.slime.pendingSplit) continue;

            float mdx = other->posX - inst->posX;
            float mdz = other->posZ - inst->posZ;
            float mergeDist = SLIME_MERGE_RANGE * (inst->scaleX + other->scaleX) * 0.5f;
            if (mdx * mdx + mdz * mdz < mergeDist * mergeDist) {
                // Smaller one (or lower id on a tie) merges into the other
                if (inst->scaleX < other->scaleX || (inst->scaleX == other->scaleX && inst->id < other->id)) {
                    float newScale = sqrtf(inst->scaleX * inst->scaleX + other->scaleX * other->scaleX);
                    float newX = (inst->posX + other->posX) * 0.5f;
                    float newZ = (inst->posZ + other->posZ) * 0.5f;

                    other->scaleX = other->scaleY = other->scaleZ = newScale;
                    other->posX = newX;
                    other->posZ = newZ;

                    if (newScale >= SLIME_SCALE_LARGE) {
                        other->state.slime.health = 3;
                    } else if (newScale >= SLIME_SCALE_MEDIUM) {
                        other->state.slime.health = 2;
                    } else {
                        other->state.slime.health = 1;
                    }
                    other->state.slime.mergeTimer = SLIME_MERGE_COOLDOWN;

                    other->state.slime.stretchY = 1.5f;
                    other->state.slime.stretchVelY = 2.0f;
                    other->state.slime.shakeTimer = 0.5f;

                    DECO_DEBUG("Slime %d merged into %d, new scale %.2f\n", inst->id, other->id, newScale);
                    inst->active = false;
                    return;
                }
            }
        }
    }

    // Slime landed inside the player: push out and damage
    if (inst->state.slime.attackCooldown <= 0.0f) {
        extern bool player_is_dead(void);
        extern void player_take_damage(int damage);
        extern void player_knockback(float fromX, float fromZ, float strength);
        extern void player_squash(float amount);

        if (!player_is_dead()) {
            float dx = map->playerX - inst->posX;
            float dz = map->playerZ - inst->posZ;
            float distSq = dx * dx + dz * dz;

            // Slime radius ~15, player ~10
            float overlapRadius = 20.0f;
            if (distSq < overlapRadius * overlapRadius) {
                // Player ~40 tall, slime ~25
                float playerTop = map->playerY + 40.0f;
                float slimeTop = inst->posY + 25.0f;

                if (map->playerY < slimeTop && playerTop > inst->posY) {
                    DECO_DEBUG("Slime %d overlapping player - pushing out!\n", inst->id);
                    player_take_damage(1);
                    player_knockback(inst->posX, inst->posZ, 10.0f);  // Stronger push
                    player_squash(0.07f);
                    inst->state.slime.attackCooldown = 1.0f;

                    inst->state.slime.stretchY = 0.5f;
                    inst->state.slime.stretchVelY = -1.5f;
                }
            }
        }
    }

    // Fade slowly so 3-4 decals show at once
    for (int i = 0; i < 5; i++) {
        if (inst->state.slime.decalAlpha[i] > 0.0f) {
            inst->state.slime.decalAlpha[i] -= deltaTime * 0.06f;  // Fade over ~16 seconds
            if (inst->state.slime.decalAlpha[i] < 0.0f) {
                inst->state.slime.decalAlpha[i] = 0.0f;
            }
        }
    }
}

static void slime_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map;

    extern bool player_is_dead(void);
    extern void player_take_damage(int damage);
    extern void player_knockback(float fromX, float fromZ, float strength);
    extern void player_squash(float amount);

    if (player_is_dead()) return;

    float dx = px - inst->posX;
    float dz = pz - inst->posZ;
    float dist = sqrtf(dx * dx + dz * dz);

    if (dist > 0.01f) {
        dx /= dist;
        dz /= dist;

        // Wobble away from the player
        float impulseStrength = 1.5f;
        inst->state.slime.jiggleVelX -= dx * impulseStrength;
        inst->state.slime.jiggleVelZ -= dz * impulseStrength;

        inst->state.slime.stretchY = 0.5f;
        inst->state.slime.stretchVelY = -1.5f;
    }

    // Player above = stomp
    float heightDiff = py - inst->posY;
    if (heightDiff > 5.0f && heightDiff < 25.0f) {
        DECO_DEBUG("Slime %d stomped by player! HP: %d\n", inst->id, inst->state.slime.health);

        inst->state.slime.health--;

        inst->state.slime.stretchY = SLIME_LAND_SQUASH;
        inst->state.slime.stretchVelY = -3.0f;

        inst->state.slime.jiggleVelX += ((rand() % 200) - 100) / 50.0f;
        inst->state.slime.jiggleVelZ += ((rand() % 200) - 100) / 50.0f;

        extern void player_bounce(float strength);
        player_bounce(8.0f);

        if (inst->state.slime.health <= 0) {
            extern void game_trigger_hitstop(float duration);
            game_trigger_hitstop(0.12f);  // ~4 frames at 30FPS - noticeable pause

            if (inst->scaleX >= SLIME_SCALE_MEDIUM) {
                // Children spawn at the end of the death anim
                inst->state.slime.pendingSplit = true;
                DECO_DEBUG("Slime %d will split!\n", inst->id);
            } else {
                DECO_DEBUG("Slime %d killed!\n", inst->id);
                inst->active = false;
            }
        }
    } else {
        // Slime bounced into the player
        if (inst->state.slime.attackCooldown <= 0.0f) {
            DECO_DEBUG("Slime %d hit player!\n", inst->id);
            player_take_damage(1);
            player_knockback(inst->posX, inst->posZ, 8.0f);
            player_squash(0.07f);
            inst->state.slime.attackCooldown = 1.0f;
        }
    }
}

// Oil puddle behavior

static void oilpuddle_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    // Scale 1.0 = 20 unit radius
    inst->state.oilpuddle.radius = inst->scaleX * 20.0f;
}

static void oilpuddle_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)deltaTime;

    float dx = map->playerX - inst->posX;
    float dz = map->playerZ - inst->posZ;
    float distSq = dx * dx + dz * dz;
    float radius = inst->state.oilpuddle.radius;

    // Within the radius (XZ) and ~10 units of the puddle's Y
    float heightDiff = fabsf(map->playerY - inst->posY);

    if (distSq < radius * radius && heightDiff < 15.0f) {
        // game.c copies this into playerState
        map->playerOnOil = true;
    }
}

// Cog (rotating platform, like a ferris wheel)
#define COG_ROTATION_SPEED 0.8f  // Radians per second (about 45 deg/sec)

static void cog_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.cog.rotSpeed = COG_ROTATION_SPEED;
    inst->state.cog.prevRotZ = inst->rotZ;
    inst->state.cog.playerDeltaX = 0.0f;
    inst->state.cog.playerDeltaY = 0.0f;
    inst->state.cog.playerDeltaZ = 0.0f;
    inst->state.cog.lastGroundY = INVALID_GROUND_Y;
    inst->state.cog.playerOnCog = false;
    inst->state.cog.wallPushX = 0.0f;
    inst->state.cog.wallPushZ = 0.0f;
    inst->state.cog.hitWall = false;
}

static void cog_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    inst->state.cog.playerDeltaX = 0.0f;
    inst->state.cog.playerDeltaY = 0.0f;
    inst->state.cog.playerDeltaZ = 0.0f;
    inst->state.cog.playerOnCog = false;
    inst->state.cog.wallPushX = 0.0f;
    inst->state.cog.wallPushZ = 0.0f;
    inst->state.cog.hitWall = false;

    float px = map->playerX;
    float pz = map->playerZ;
    float py = map->playerY;

    float dx = px - inst->posX;
    float dz = pz - inst->posZ;
    float distSq = dx*dx + dz*dz;

    const float TWO_PI = 6.28318530718f;
    float deltaAngle = inst->state.cog.rotSpeed * deltaTime;

    // Only spin within visibility range (700 units)
    if (distSq <= 490000.0f) {
        inst->rotZ -= deltaAngle;
        while (inst->rotZ >= TWO_PI) inst->rotZ -= TWO_PI;
        while (inst->rotZ < 0.0f) inst->rotZ += TWO_PI;
    }

    // Player physics only up close (100 units)
    if (distSq > 10000.0f) {
        return;
    }

    DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
    if (!decoType || !collision_mesh_is_valid(decoType->collision)) {
        return;
    }

    // +PI on rotZ lines collision up with the model
    const float PI = 3.14159265f;
    float collisionRotZ = inst->rotZ + PI;

    // Walls: always, whether or not the player is on the cog
    float wallPushX = 0.0f, wallPushZ = 0.0f;
    bool hitWall = collision_check_walls_full_rotation(decoType->collision,
        px, py, pz, 8.0f, 30.0f,  // radius, playerHeight
        inst->posX, inst->posY, inst->posZ,
        inst->scaleX, inst->scaleY, inst->scaleZ,
        inst->rotX, inst->rotY, collisionRotZ,
        &wallPushX, &wallPushZ);

    if (hitWall) {
        inst->state.cog.wallPushX = wallPushX;
        inst->state.cog.wallPushZ = wallPushZ;
        inst->state.cog.hitWall = true;
    }

    // Ground

    // "Any surface" query that accepts tilted faces, so the tilt doesn't unground the player
    float surfaceY = collision_get_surface_height_full_rotation(decoType->collision,
        px, py, pz,
        inst->posX, inst->posY, inst->posZ,
        inst->scaleX, inst->scaleY, inst->scaleZ,
        inst->rotX, inst->rotY, collisionRotZ);

    // Not on the cog if jumping off it
    float playerVelY = map->playerVelY;
    bool isJumping = (playerVelY > 2.0f);  // Upward velocity threshold

    // Widen tolerance with fall speed so fast falls don't tunnel through
    float fallSpeed = (playerVelY < 0) ? -playerVelY : 0.0f;
    float aboveTolerance = 12.0f + fallSpeed * 0.5f;  // More margin when falling fast
    float belowTolerance = 8.0f + fallSpeed * 0.5f;   // Catch players who fell through

    bool onCog = (surfaceY > INVALID_GROUND_Y) &&
                 (py - surfaceY < aboveTolerance) &&
                 (py - surfaceY > -belowTolerance) &&
                 !isJumping;

    if (!onCog) {
        return;
    }

    // Snap player to surface if they're below it (fell through)
    if (py < surfaceY) {
        inst->state.cog.playerDeltaY = (surfaceY + 2.0f) - py;
    }

    inst->state.cog.playerOnCog = true;

    // Surface height after rotation (same PI offset)
    float newSurfaceY = collision_get_surface_height_full_rotation(decoType->collision,
        px, py, pz,
        inst->posX, inst->posY, inst->posZ,
        inst->scaleX, inst->scaleY, inst->scaleZ,
        inst->rotX, inst->rotY, collisionRotZ);

    // Rotate the player around the cog center in the XY plane
    float relX = px - inst->posX;
    float relY = py - inst->posY;

    // Flip rotation direction to match visual cog movement
    float c = fast_cos(deltaAngle);
    float s = fast_sin(deltaAngle);
    float newRelX = relX * c - relY * s;
    float newRelY = relX * s + relY * c;

    inst->state.cog.playerDeltaX = newRelX - relX;
    inst->state.cog.playerDeltaY = newRelY - relY;

    // If player is below the surface after rotation, push them up
    if (newSurfaceY > INVALID_GROUND_Y && py < newSurfaceY + 2.0f) {
        inst->state.cog.playerDeltaY = (newSurfaceY + 2.0f) - py;
    }
}

// Round button behavior
// Static base; the top sinks when the player stands on it.

#define BUTTON_PRESS_DEPTH 8.0f      // How far the top moves down when fully pressed
#define BUTTON_PRESS_SPEED 15.0f     // Speed of press animation
#define BUTTON_RELEASE_SPEED 8.0f    // Speed of release animation
#define BUTTON_DETECT_RADIUS 15.0f   // Horizontal radius for player detection
#define BUTTON_DETECT_HEIGHT 20.0f   // How high above button to detect player

static void roundbutton_init(DecoInstance* inst, MapRuntime* map) {
    inst->state.button.pressed = false;
    inst->state.button.pressDepth = 0.0f;
    inst->state.button.pressVel = 0.0f;

    // Load the top here, not lazily: an out-of-view button still needs collision
    if (!map->buttonTopLoaded) {
        debugf("roundbutton_init: Loading button top resources\n");
        map->buttonTopModel = t3d_model_load("rom:/RoundButtonTop.t3dm");
        map->buttonTopCollision = collision_find("RoundButtonTop");
        map->buttonTopLoaded = true;
        debugf("roundbutton_init: model=%p collision=%p\n",
            (void*)map->buttonTopModel, (void*)map->buttonTopCollision);
    }
}

static void roundbutton_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    // Debug: log about once per second per button
    static int updateDbgFrame = 0;
    updateDbgFrame++;
    if ((updateDbgFrame % 30) == 0) {
        float dx = px - inst->posX;
        float dz = pz - inst->posZ;
        float distXZ = sqrtf(dx*dx + dz*dz);
        debugf("BTN_UPD[%d]: dist=%.0f btnY=%.0f playerY=%.0f\n",
            inst->activationId, distXZ, inst->posY, py);
    }

    bool playerOnButton = false;
    float dx = px - inst->posX;
    float dz = pz - inst->posZ;
    float distXZ = sqrtf(dx*dx + dz*dz);
    float topY = inst->posY - inst->state.button.pressDepth;

    if (map->buttonTopCollision) {
        float groundY = collision_get_ground_height_rotated(map->buttonTopCollision,
            px, py, pz,
            inst->posX, topY, inst->posZ,
            inst->scaleX, inst->scaleY, inst->scaleZ,
            inst->rotY);

        if (groundY > -9000.0f && py >= groundY - 2.0f && py <= groundY + BUTTON_DETECT_HEIGHT) {
            playerOnButton = true;
        }

        // Radius fallback for when the mesh test misses (rotation/scale edge cases)
        if (!playerOnButton) {
            float scaledRadius = BUTTON_DETECT_RADIUS * inst->scaleX;
            if (distXZ < scaledRadius &&
                py >= topY - 2.0f &&
                py <= topY + BUTTON_DETECT_HEIGHT) {
                playerOnButton = true;
            }
        }
    } else {
        // No collision loaded: radius check
        float scaledRadius = BUTTON_DETECT_RADIUS * inst->scaleX;
        if (distXZ < scaledRadius &&
            py >= topY - 2.0f &&
            py <= topY + BUTTON_DETECT_HEIGHT) {
            playerOnButton = true;
        }
    }

    bool wasPressed = inst->state.button.pressed;
    inst->state.button.pressed = playerOnButton;

    float targetDepth = playerOnButton ? BUTTON_PRESS_DEPTH : 0.0f;
    float speed = playerOnButton ? BUTTON_PRESS_SPEED : BUTTON_RELEASE_SPEED;

    if (inst->state.button.pressDepth < targetDepth) {
        inst->state.button.pressDepth += speed * deltaTime;
        if (inst->state.button.pressDepth > targetDepth) {
            inst->state.button.pressDepth = targetDepth;
        }
    } else if (inst->state.button.pressDepth > targetDepth) {
        inst->state.button.pressDepth -= speed * deltaTime;
        if (inst->state.button.pressDepth < targetDepth) {
            inst->state.button.pressDepth = targetDepth;
        }
    }

    // Toggle on the rising edge of fully pressed, not while held
    if (inst->activationId > 0) {
        bool fullyPressed = (inst->state.button.pressDepth >= BUTTON_PRESS_DEPTH * 0.9f);

        if (fullyPressed && !wasPressed) {
            bool currentState = activation_get(inst->activationId);
            activation_set(inst->activationId, !currentState);
            DECO_DEBUG("Button toggled! activationId=%d now=%d\n", inst->activationId, !currentState);
        }
    }
}

// Laser wall behavior
// On by default; an active activationId turns it off.
// On: beams, 3 damage (instant death). Off: frame only, harmless.

static void laserwall_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.laser.isOn = true;
}

static void laserwall_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;
    (void)deltaTime;

    if (inst->activationId > 0) {
        inst->state.laser.isOn = !activation_get(inst->activationId);
    } else {
        inst->state.laser.isOn = true;  // No activation link = always on
    }
}

static void laserwall_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)px;
    (void)py;
    (void)pz;
    (void)map;

    if (!inst->state.laser.isOn) {
        return;
    }

    extern void player_take_damage(int damage);
    extern bool player_is_dead(void);

    if (!player_is_dead()) {
        // 3 = max health, so instant death
        player_take_damage(3);
    }
}

// Fan behavior
// Top spins while active and lifts a player standing above it.

#define FAN_SPIN_SPEED 15.0f           // Radians per second when active
#define FAN_BLOW_RADIUS 70.0f          // Horizontal radius of air stream (matches propeller size)
#define FAN_BLOW_HEIGHT 80.0f          // How high the air stream reaches (reduced)
#define FAN_BLOW_FORCE 75.0f           // Upward force on player (strong lift)
#define FAN2_BLOW_FORCE 50.0f          // Upward force for FAN2

static void fan_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    debugf("fan_init called for instance at (%.1f, %.1f, %.1f) activationId=%d\n",
           inst->posX, inst->posY, inst->posZ, inst->activationId);
    inst->state.fan.spinAngle = 0.0f;
    inst->state.fan.playerInStream = false;
    debugf("fan_init done\n");
}

static void fan_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // On by default; activation turns it off
    bool isActive = true;
    if (inst->activationId > 0 && inst->activationId < MAX_ACTIVATION_IDS) {
        if (activation_get(inst->activationId)) {
            isActive = false;  // Button pressed = fan off
        }
    }

    inst->state.fan.playerInStream = false;

    if (!isActive) {
        return;
    }

    inst->state.fan.spinAngle += FAN_SPIN_SPEED * deltaTime;
    if (inst->state.fan.spinAngle > 6.283185f) {
        inst->state.fan.spinAngle -= 6.283185f;
    }

    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    float dx = px - inst->posX;
    float dz = pz - inst->posZ;
    float horizDistSq = dx * dx + dz * dz;
    float radiusSq = FAN_BLOW_RADIUS * FAN_BLOW_RADIUS * inst->scaleX * inst->scaleX;

    float fanTopY = inst->posY + 10.0f * inst->scaleY;  // Approximate top of fan
    if (horizDistSq < radiusSq && py >= fanTopY && py < fanTopY + FAN_BLOW_HEIGHT * inst->scaleY) {
        inst->state.fan.playerInStream = true;
    }
}

// Fan2
// Single-model fan with the same wind behavior as FAN.

#define FAN2_TEXTURE_SPEED 0.05f  // Texture scroll speed (cycles per second) - upward wind effect
static float g_fan2Offset = 0.0f;  // Shared by all instances
static inline float fan2_get_offset(void) { return g_fan2Offset; }

static void fan2_init(DecoInstance* inst, MapRuntime* map) {
    debugf("fan2_init called for instance at (%.1f, %.1f, %.1f) activationId=%d\n",
           inst->posX, inst->posY, inst->posZ, inst->activationId);
    inst->state.fan2.spinAngle = 0.0f;
    inst->state.fan2.playerInStream = false;

    // Per-instance skeleton for the gust anim
    DecoTypeRuntime* fan2Type = map_get_deco_type(map, DECO_FAN2);
    debugf("fan2_init: fan2Type=%p model=%p hasSkeleton=%d\n",
           fan2Type, fan2Type ? fan2Type->model : NULL,
           fan2Type ? fan2Type->hasSkeleton : 0);

    if (fan2Type && fan2Type->model) {
        const T3DChunkSkeleton* skelChunk = t3d_model_get_skeleton(fan2Type->model);
        debugf("fan2_init: skelChunk=%p\n", skelChunk);

        if (skelChunk) {
            inst->skeleton = t3d_skeleton_create(fan2Type->model);
            inst->hasOwnSkeleton = true;
            inst->animCount = 0;

            T3DAnim anim = t3d_anim_create(fan2Type->model, "gust");
            debugf("fan2_init: anim.animRef=%p\n", anim.animRef);
            if (anim.animRef) {
                t3d_anim_attach(&anim, &inst->skeleton);
                t3d_anim_set_looping(&anim, true);
                t3d_anim_set_playing(&anim, true);
                inst->anims[inst->animCount++] = anim;
                debugf("fan2_init: loaded gust animation successfully\n");
            } else {
                debugf("fan2_init: ERROR - gust animation not found in model\n");
            }
        } else {
            debugf("fan2_init: ERROR - model has no skeleton\n");
        }
    }
    debugf("fan2_init done\n");
}

static void fan2_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // On by default; activation turns it off
    bool isActive = true;
    if (inst->activationId > 0 && inst->activationId < MAX_ACTIVATION_IDS) {
        if (activation_get(inst->activationId)) {
            isActive = false;  // Button pressed = fan off
        }
    }

    inst->state.fan2.playerInStream = false;

    if (!isActive) {
        return;
    }

    if (inst->hasOwnSkeleton && inst->animCount > 0) {
        t3d_anim_update(&inst->anims[0], deltaTime);
        t3d_skeleton_update(&inst->skeleton);
    }

    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    float dx = px - inst->posX;
    float dz = pz - inst->posZ;
    float horizDistSq = dx * dx + dz * dz;
    float radiusSq = FAN_BLOW_RADIUS * FAN_BLOW_RADIUS * inst->scaleX * inst->scaleX;

    // Lift zone extends a bit below the fan top so grounded players get picked up
    float fanTopY = inst->posY + 10.0f * inst->scaleY;  // Approximate top of fan
    float liftZone = 30.0f * inst->scaleY;  // How far below fan top to still lift player
    if (horizDistSq < radiusSq && py >= (fanTopY - liftZone) && py < fanTopY + FAN_BLOW_HEIGHT * inst->scaleY) {
        inst->state.fan2.playerInStream = true;
    }
}

// Conveyor belt behavior
// Pushes the player along the belt while active; texture scrolls to match.

#define CONVEYOR_SPEED 30.0f           // Units per second to push player
#define CONVEYOR_TEXTURE_SPEED 1.5f    // Texture scroll speed (cycles per second)
#define CONVEYOR_DETECT_RADIUS 40.0f   // How wide the belt is for player detection
#define CONVEYOR_DETECT_LENGTH 80.0f   // How long the belt is
#define CONVEYOR_DETECT_HEIGHT 15.0f   // Height above belt to detect player

static float g_conveyorOffset = 0.0f;  // Shared by all conveyors
static inline float conveyor_get_offset(void) { return g_conveyorOffset; }

static void conveyor_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.conveyor.speed = CONVEYOR_SPEED;
    inst->state.conveyor.playerOnBelt = false;

    // Models are rotated 90 deg on import, so local X is world Z
    float angle = inst->rotY;
    inst->state.conveyor.pushX = -cosf(angle);
    inst->state.conveyor.pushZ = -sinf(angle);
}

static void conveyor_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    bool isActive = true;  // Default on if no activationId
    if (inst->activationId > 0) {
        isActive = activation_get(inst->activationId);
    }

    inst->state.conveyor.playerOnBelt = false;

    if (!isActive) {
        return;  // Conveyor is off - no movement, no texture scroll
    }

    g_conveyorOffset += CONVEYOR_TEXTURE_SPEED * deltaTime;
    if (g_conveyorOffset >= 1.0f) {
        g_conveyorOffset -= 1.0f;
    }

    float px = map->playerX;
    float py = map->playerY;
    float pz = map->playerZ;

    if (!map->conveyorBeltCollision) return;

    float groundY = collision_get_ground_height_rotated(map->conveyorBeltCollision,
        px, py, pz,
        inst->posX, inst->posY, inst->posZ,
        inst->scaleX, inst->scaleY, inst->scaleZ,
        inst->rotY);

    if (groundY > -9000.0f && py >= groundY - 2.0f && py <= groundY + CONVEYOR_DETECT_HEIGHT) {
        inst->state.conveyor.playerOnBelt = true;
    }
}

// Dialogue trigger behavior
// Invisible zone that fires scriptId when the player enters.
// Sets triggered; the scene runs the script and clears it.

#define DIALOGUE_TRIGGER_DEFAULT_RADIUS 50.0f

static void dialoguetrigger_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    // scaleX scales the radius
    inst->state.dialogueTrigger.triggerRadius = DIALOGUE_TRIGGER_DEFAULT_RADIUS * inst->scaleX;
    // scriptId comes from the level loader
    inst->state.dialogueTrigger.triggered = false;
    inst->state.dialogueTrigger.onceOnly = false;  // Set by level loader if needed
    inst->state.dialogueTrigger.hasTriggered = false;

    DECO_DEBUG("DialogueTrigger init at (%.1f, %.1f, %.1f) radius=%.1f scriptId=%d onceOnly=%d\n",
           inst->posX, inst->posY, inst->posZ,
           inst->state.dialogueTrigger.triggerRadius,
           inst->state.dialogueTrigger.scriptId,
           inst->state.dialogueTrigger.onceOnly);
}

static void dialoguetrigger_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)deltaTime;

    if (inst->state.dialogueTrigger.onceOnly && inst->state.dialogueTrigger.hasTriggered) {
        return;
    }

    // Waiting for the scene to handle it
    if (inst->state.dialogueTrigger.triggered) {
        return;
    }

    float dx = map->playerX - inst->posX;
    float dy = map->playerY - inst->posY;
    float dz = map->playerZ - inst->posZ;
    float distSq = dx * dx + dy * dy + dz * dz;
    float radiusSq = inst->state.dialogueTrigger.triggerRadius * inst->state.dialogueTrigger.triggerRadius;

    if (distSq < radiusSq) {
        inst->state.dialogueTrigger.triggered = true;
        if (inst->state.dialogueTrigger.onceOnly) {
            inst->state.dialogueTrigger.hasTriggered = true;
        }
        DECO_DEBUG("DialogueTrigger ACTIVATED scriptId=%d\n", inst->state.dialogueTrigger.scriptId);
    }
}

// Interact trigger behavior
// Shows an A prompt in range; pressing A starts the dialogue.
// Player turns to lookAtAngle for the dialogue, then back.

#define INTERACT_TRIGGER_DEFAULT_RADIUS 50.0f

static void interacttrigger_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    // scaleX scales the radius
    inst->state.interactTrigger.triggerRadius = INTERACT_TRIGGER_DEFAULT_RADIUS * inst->scaleX;
    // scriptId comes from the level loader; rotY is the look-at angle
    inst->state.interactTrigger.lookAtAngle = inst->rotY;
    inst->state.interactTrigger.playerInRange = false;
    inst->state.interactTrigger.interacting = false;
    inst->state.interactTrigger.savedPlayerAngle = 0.0f;
    inst->state.interactTrigger.onceOnly = false;  // Set by level loader if needed
    inst->state.interactTrigger.hasTriggered = false;

    debugf("InteractTrigger init at (%.1f, %.1f, %.1f) radius=%.1f scriptId=%d lookAt=%.1f onceOnly=%d\n",
           inst->posX, inst->posY, inst->posZ,
           inst->state.interactTrigger.triggerRadius,
           inst->state.interactTrigger.scriptId,
           inst->state.interactTrigger.lookAtAngle,
           inst->state.interactTrigger.onceOnly);
}

static void interacttrigger_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)deltaTime;

    if (inst->state.interactTrigger.onceOnly && inst->state.interactTrigger.hasTriggered) {
        inst->state.interactTrigger.playerInRange = false;
        return;
    }

    // Leave playerInRange alone during dialogue
    if (inst->state.interactTrigger.interacting) {
        return;
    }

    float dx = map->playerX - inst->posX;
    float dy = map->playerY - inst->posY;
    float dz = map->playerZ - inst->posZ;
    float distSq = dx * dx + dy * dy + dz * dz;
    float radiusSq = inst->state.interactTrigger.triggerRadius * inst->state.interactTrigger.triggerRadius;

    inst->state.interactTrigger.playerInRange = (distSq < radiusSq);
}

// Toxic pipe behavior
// Static pipe, scrolling liquid texture.

#define TOXIC_PIPE_TEXTURE_SPEED 0.5f  // Texture scroll speed (cycles per second)

static void toxicpipe_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.toxicPipe.textureOffset = 0.0f;
    debugf("ToxicPipe init at (%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ);
}

static void toxicpipe_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;
    inst->state.toxicPipe.textureOffset += TOXIC_PIPE_TEXTURE_SPEED * deltaTime;
    if (inst->state.toxicPipe.textureOffset >= 1.0f) {
        inst->state.toxicPipe.textureOffset -= 1.0f;
    }
}

// Toxic running behavior
// Scrolling toxic liquid.

#define TOXIC_RUNNING_TEXTURE_SPEED 0.5f  // Texture scroll speed (cycles per second)

static void toxicrunning_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.toxicRunning.textureOffset = 0.0f;
    debugf("ToxicRunning init at (%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ);
}

static void toxicrunning_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;
    inst->state.toxicRunning.textureOffset += TOXIC_RUNNING_TEXTURE_SPEED * deltaTime;
    if (inst->state.toxicRunning.textureOffset >= 1.0f) {
        inst->state.toxicRunning.textureOffset -= 1.0f;
    }
}

// Lava floor
// Scrolling texture; one global offset so all instances move together.

#define LAVAFLOOR_TEXTURE_SPEED 0.025f  // Texture scroll speed (cycles per second)
static float g_lavaFloorOffset = 0.0f;  // Shared by all instances
static inline float lavafloor_get_offset(void) { return g_lavaFloorOffset; }

static void lavafloor_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    (void)inst;
    // Uses global offset, no per-instance state needed
}

static void lavafloor_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;
    (void)inst;
    // Called once per instance per frame, which is fine here
    g_lavaFloorOffset += LAVAFLOOR_TEXTURE_SPEED * deltaTime;
    if (g_lavaFloorOffset >= 1.0f) {
        g_lavaFloorOffset -= 1.0f;
    }
}

// Lava falls
// Scrolling texture; one global offset so all instances move together.

#define LAVAFALLS_TEXTURE_SPEED 0.05f  // Texture scroll speed (cycles per second)
static float g_lavaFallsOffset = 0.0f;  // Shared by all instances
static inline float lavafalls_get_offset(void) { return g_lavaFallsOffset; }

static void lavafalls_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    (void)inst;
    // Uses global offset, no per-instance state needed
}

static void lavafalls_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;
    (void)inst;
    // Called once per instance per frame, which is fine here
    g_lavaFallsOffset += LAVAFALLS_TEXTURE_SPEED * deltaTime;
    if (g_lavaFallsOffset >= 1.0f) {
        g_lavaFallsOffset -= 1.0f;
    }
}

// Level 3 stream
// Poison stream/waterfall, scrolling texture, damages on contact.
// Drawn at origin; always visible and collidable.

#define LVL3STREAM_TEXTURE_SPEED 0.08f  // Texture scroll speed (cycles per second) - downward flow
static float g_lvl3StreamOffset = 0.0f;  // Shared by all instances
static inline float lvl3stream_get_offset(void) { return g_lvl3StreamOffset; }

static void lvl3stream_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    (void)inst;
    // Uses global offset, no per-instance state needed
}

static void lvl3stream_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;
    (void)inst;
    // Called once per instance per frame, which is fine here
    g_lvl3StreamOffset += LVL3STREAM_TEXTURE_SPEED * deltaTime;
    if (g_lvl3StreamOffset >= 1.0f) {
        g_lvl3StreamOffset -= 1.0f;
    }
}

static void lvl3stream_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    extern void player_take_damage(int damage);
    extern bool player_is_dead(void);

    // 1 poison damage
    if (!player_is_dead()) {
        player_take_damage(1);
    }
}

// Grinder behavior
// Spins around Z like the cog.

#define GRINDER_ROTATION_SPEED 2.4f  // Radians per second (3x the cog)

static void grinder_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.grinder.rotSpeed = GRINDER_ROTATION_SPEED;
    debugf("Grinder init at (%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ);
}

static void grinder_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;

    const float TWO_PI = 6.28318530718f;
    float deltaAngle = inst->state.grinder.rotSpeed * deltaTime;

    inst->rotZ -= deltaAngle;
    while (inst->rotZ >= TWO_PI) inst->rotZ -= TWO_PI;
    while (inst->rotZ < 0.0f) inst->rotZ += TWO_PI;
}

static void grinder_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)inst; (void)map; (void)px; (void)py; (void)pz;
    extern void player_take_damage(int damage);
    extern bool player_is_dead(void);

    if (!player_is_dead()) {
        player_take_damage(1);
    }
}

// Cutscene falloff behavior
// Invisible zone that starts the cliff-fall cutscene (robot loses its body parts).

#define CUTSCENE_FALLOFF_TRIGGER_RADIUS 80.0f

// Polled by game.c
static bool g_cutsceneFalloffTriggered = false;
static float g_cutsceneFalloffX = 0.0f;
static float g_cutsceneFalloffY = 0.0f;
static float g_cutsceneFalloffZ = 0.0f;
static float g_cutsceneFalloffRotY = 0.0f;

static void cutscene_falloff_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.cutsceneFalloff.triggerRadius = CUTSCENE_FALLOFF_TRIGGER_RADIUS * inst->scaleX;
    inst->state.cutsceneFalloff.triggered = false;
    inst->state.cutsceneFalloff.playing = false;
    inst->state.cutsceneFalloff.animTime = 0.0f;
    debugf("CutsceneFalloff init at (%.1f, %.1f, %.1f) radius=%.1f\n",
           inst->posX, inst->posY, inst->posZ,
           inst->state.cutsceneFalloff.triggerRadius);
}

static void cutscene_falloff_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)deltaTime;

    if (inst->state.cutsceneFalloff.triggered) {
        return;
    }

    float dx = map->playerX - inst->posX;
    float dy = map->playerY - inst->posY;
    float dz = map->playerZ - inst->posZ;
    float distSq = dx*dx + dy*dy + dz*dz;
    float radiusSq = inst->state.cutsceneFalloff.triggerRadius * inst->state.cutsceneFalloff.triggerRadius;

    if (distSq < radiusSq) {
        inst->state.cutsceneFalloff.triggered = true;
        inst->state.cutsceneFalloff.playing = true;

        g_cutsceneFalloffTriggered = true;
        g_cutsceneFalloffX = inst->posX;
        g_cutsceneFalloffY = inst->posY;
        g_cutsceneFalloffZ = inst->posZ;
        g_cutsceneFalloffRotY = inst->rotY;

        debugf("CUTSCENE FALLOFF TRIGGERED at (%.1f, %.1f, %.1f)!\n",
               inst->posX, inst->posY, inst->posZ);
    }
}

// Cutscene 2 (slideshow) trigger
// Defined in game.c, polled there
extern bool g_cs2Triggered;

static void cs2_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map; (void)px; (void)py; (void)pz;

    if (g_cs2Triggered) return;

    g_cs2Triggered = true;
    inst->active = false;  // Deactivate trigger so it doesn't keep firing
    debugf("CUTSCENE 2 TRIGGERED!\n");
}

// Cutscene 3 (ending slideshow) trigger
// Defined in game.c, polled there
extern bool g_cs3Triggered;

static void cs3_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map; (void)px; (void)py; (void)pz;

    if (g_cs3Triggered) return;

    g_cs3Triggered = true;
    inst->active = false;  // Deactivate trigger so it doesn't keep firing
    debugf("CUTSCENE 3 (ENDING) TRIGGERED!\n");
}

// Sink platform behavior
// Sinks while stood on, rises back when the player leaves.

#define SINK_PLAT_DEFAULT_DEPTH 200.0f  // How far to sink (units) - deep enough to fall through
#define SINK_PLAT_SINK_SPEED 30.0f      // How fast to sink (units/sec)
#define SINK_PLAT_RISE_SPEED 30.0f      // How fast to rise back (units/sec)

static void sinkplat_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.sinkPlat.originalY = inst->posY;
    inst->state.sinkPlat.currentY = 0.0f;
    inst->state.sinkPlat.sinkDepth = SINK_PLAT_DEFAULT_DEPTH * inst->scaleY;
    inst->state.sinkPlat.sinkSpeed = SINK_PLAT_SINK_SPEED;
    inst->state.sinkPlat.riseSpeed = SINK_PLAT_RISE_SPEED;
    inst->state.sinkPlat.lastDelta = 0.0f;
    inst->state.sinkPlat.playerOnPlat = false;
    debugf("SinkPlat init at (%.1f, %.1f, %.1f) depth=%.1f\n",
           inst->posX, inst->posY, inst->posZ, inst->state.sinkPlat.sinkDepth);
}

static void sinkplat_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // Player-on-platform test against the collision triangles
    DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
    bool playerOn = false;

    if (decoType && decoType->collision) {
        CollisionMesh* mesh = decoType->collision;
        float px = map->playerX;
        float py = map->playerY;
        float pz = map->playerZ;

        float cosR = fm_cosf(inst->rotY);
        float sinR = fm_sinf(inst->rotY);

        for (int i = 0; i < mesh->count && !playerOn; i++) {
            CollisionTriangle* t = &mesh->triangles[i];

            // Transform triangle to world space: scale -> rotate Y -> translate
            float sx0 = t->x0 * inst->scaleX;
            float sz0 = t->z0 * inst->scaleZ;
            float x0 = sx0 * cosR - sz0 * sinR + inst->posX;
            float y0 = t->y0 * inst->scaleY + inst->posY;
            float z0 = sx0 * sinR + sz0 * cosR + inst->posZ;
            float sx1 = t->x1 * inst->scaleX;
            float sz1 = t->z1 * inst->scaleZ;
            float x1 = sx1 * cosR - sz1 * sinR + inst->posX;
            float y1 = t->y1 * inst->scaleY + inst->posY;
            float z1 = sx1 * sinR + sz1 * cosR + inst->posZ;
            float sx2 = t->x2 * inst->scaleX;
            float sz2 = t->z2 * inst->scaleZ;
            float x2 = sx2 * cosR - sz2 * sinR + inst->posX;
            float y2 = t->y2 * inst->scaleY + inst->posY;
            float z2 = sx2 * sinR + sz2 * cosR + inst->posZ;

            // AABB culling
            float minX = fminf(fminf(x0, x1), x2);
            float maxX = fmaxf(fmaxf(x0, x1), x2);
            float minZ = fminf(fminf(z0, z1), z2);
            float maxZ = fmaxf(fmaxf(z0, z1), z2);
            if (px < minX - 5.0f || px > maxX + 5.0f || pz < minZ - 5.0f || pz > maxZ + 5.0f) continue;

            // Point in triangle, projected onto XZ
            float v0x = x2 - x0, v0z = z2 - z0;
            float v1x = x1 - x0, v1z = z1 - z0;
            float v2x = px - x0, v2z = pz - z0;

            float dot00 = v0x * v0x + v0z * v0z;
            float dot01 = v0x * v1x + v0z * v1z;
            float dot02 = v0x * v2x + v0z * v2z;
            float dot11 = v1x * v1x + v1z * v1z;
            float dot12 = v1x * v2x + v1z * v2z;

            float invDenom = 1.0f / (dot00 * dot11 - dot01 * dot01);
            float u = (dot11 * dot02 - dot01 * dot12) * invDenom;
            float v = (dot00 * dot12 - dot01 * dot02) * invDenom;

            if (u >= -0.1f && v >= -0.1f && (u + v) <= 1.1f) {
                // Inside: interpolate Y
                float triY = y0 + u * (y2 - y0) + v * (y1 - y0);

                if (py >= triY - 5.0f && py <= triY + 25.0f) {
                    playerOn = true;
                }
            }
        }
    }

    inst->state.sinkPlat.playerOnPlat = playerOn;

    float prevY = inst->state.sinkPlat.currentY;

    if (playerOn) {
        inst->state.sinkPlat.currentY += inst->state.sinkPlat.sinkSpeed * deltaTime;
        if (inst->state.sinkPlat.currentY > inst->state.sinkPlat.sinkDepth) {
            inst->state.sinkPlat.currentY = inst->state.sinkPlat.sinkDepth;
        }
    } else {
        inst->state.sinkPlat.currentY -= inst->state.sinkPlat.riseSpeed * deltaTime;
        if (inst->state.sinkPlat.currentY < 0.0f) {
            inst->state.sinkPlat.currentY = 0.0f;
        }
    }

    // Delta used to carry the player
    inst->state.sinkPlat.lastDelta = -(inst->state.sinkPlat.currentY - prevY);

    inst->posY = inst->state.sinkPlat.originalY - inst->state.sinkPlat.currentY;
}

// Spinner behavior
// Spins around Y.

#define SPINNER_ROTATION_SPEED 2.0f  // Radians per second (moderate spin)

static void spinner_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.spinner.rotSpeed = SPINNER_ROTATION_SPEED;
    debugf("Spinner init at (%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ);
}

static void spinner_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;

    const float TWO_PI = 6.28318530718f;
    float deltaAngle = inst->state.spinner.rotSpeed * deltaTime;

    inst->rotY += deltaAngle;
    while (inst->rotY >= TWO_PI) inst->rotY -= TWO_PI;
    while (inst->rotY < 0.0f) inst->rotY += TWO_PI;
}

// Spin rock behavior
// Spinner rotation plus sink plat sinking.

#define SPIN_ROCK_ROTATION_SPEED 0.5f  // Slower than spinner (radians per second)

static void spinrock_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.spinRock.originalY = inst->posY;
    inst->state.spinRock.currentY = 0.0f;
    inst->state.spinRock.sinkDepth = SINK_PLAT_DEFAULT_DEPTH * inst->scaleY;
    inst->state.spinRock.sinkSpeed = SINK_PLAT_SINK_SPEED;
    inst->state.spinRock.riseSpeed = SINK_PLAT_RISE_SPEED;
    inst->state.spinRock.lastDelta = 0.0f;
    inst->state.spinRock.playerOnPlat = false;
    inst->state.spinRock.rotSpeed = SPIN_ROCK_ROTATION_SPEED;
    debugf("SpinRock init at (%.1f, %.1f, %.1f) depth=%.1f\n",
           inst->posX, inst->posY, inst->posZ, inst->state.spinRock.sinkDepth);
}

static void spinrock_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // Rotation
    const float TWO_PI = 6.28318530718f;
    float deltaAngle = inst->state.spinRock.rotSpeed * deltaTime;
    inst->rotY += deltaAngle;
    while (inst->rotY >= TWO_PI) inst->rotY -= TWO_PI;
    while (inst->rotY < 0.0f) inst->rotY += TWO_PI;

    // Sinking (same test as sink plat)
    DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
    bool playerOn = false;

    if (decoType && decoType->collision) {
        CollisionMesh* mesh = decoType->collision;
        float px = map->playerX;
        float py = map->playerY;
        float pz = map->playerZ;

        float cosR = fm_cosf(inst->rotY);
        float sinR = fm_sinf(inst->rotY);

        for (int i = 0; i < mesh->count && !playerOn; i++) {
            CollisionTriangle* t = &mesh->triangles[i];

            // Transform triangle to world space: scale -> rotate Y -> translate
            float sx0 = t->x0 * inst->scaleX;
            float sz0 = t->z0 * inst->scaleZ;
            float x0 = sx0 * cosR - sz0 * sinR + inst->posX;
            float y0 = t->y0 * inst->scaleY + inst->posY;
            float z0 = sx0 * sinR + sz0 * cosR + inst->posZ;
            float sx1 = t->x1 * inst->scaleX;
            float sz1 = t->z1 * inst->scaleZ;
            float x1 = sx1 * cosR - sz1 * sinR + inst->posX;
            float y1 = t->y1 * inst->scaleY + inst->posY;
            float z1 = sx1 * sinR + sz1 * cosR + inst->posZ;
            float sx2 = t->x2 * inst->scaleX;
            float sz2 = t->z2 * inst->scaleZ;
            float x2 = sx2 * cosR - sz2 * sinR + inst->posX;
            float y2 = t->y2 * inst->scaleY + inst->posY;
            float z2 = sx2 * sinR + sz2 * cosR + inst->posZ;

            // AABB culling
            float minX = fminf(fminf(x0, x1), x2);
            float maxX = fmaxf(fmaxf(x0, x1), x2);
            float minZ = fminf(fminf(z0, z1), z2);
            float maxZ = fmaxf(fmaxf(z0, z1), z2);
            if (px < minX - 5.0f || px > maxX + 5.0f || pz < minZ - 5.0f || pz > maxZ + 5.0f) continue;

            // Point in triangle, projected onto XZ
            float v0x = x2 - x0, v0z = z2 - z0;
            float v1x = x1 - x0, v1z = z1 - z0;
            float v2x = px - x0, v2z = pz - z0;

            float dot00 = v0x * v0x + v0z * v0z;
            float dot01 = v0x * v1x + v0z * v1z;
            float dot02 = v0x * v2x + v0z * v2z;
            float dot11 = v1x * v1x + v1z * v1z;
            float dot12 = v1x * v2x + v1z * v2z;

            float invDenom = 1.0f / (dot00 * dot11 - dot01 * dot01);
            float u = (dot11 * dot02 - dot01 * dot12) * invDenom;
            float v = (dot00 * dot12 - dot01 * dot02) * invDenom;

            if (u >= -0.1f && v >= -0.1f && (u + v) <= 1.1f) {
                // Inside: interpolate Y
                float triY = y0 + u * (y2 - y0) + v * (y1 - y0);

                if (py >= triY - 5.0f && py <= triY + 25.0f) {
                    playerOn = true;
                }
            }
        }
    }

    inst->state.spinRock.playerOnPlat = playerOn;

    float prevY = inst->state.spinRock.currentY;

    if (playerOn) {
        inst->state.spinRock.currentY += inst->state.spinRock.sinkSpeed * deltaTime;
        if (inst->state.spinRock.currentY > inst->state.spinRock.sinkDepth) {
            inst->state.spinRock.currentY = inst->state.spinRock.sinkDepth;
        }
    } else {
        inst->state.spinRock.currentY -= inst->state.spinRock.riseSpeed * deltaTime;
        if (inst->state.spinRock.currentY < 0.0f) {
            inst->state.spinRock.currentY = 0.0f;
        }
    }

    // Delta used to carry the player
    inst->state.spinRock.lastDelta = -(inst->state.spinRock.currentY - prevY);

    inst->posY = inst->state.spinRock.originalY - inst->state.spinRock.currentY;
}

// Moving platform behavior
// Ping-pongs between start and target.

#define MOVE_PLAT_DEFAULT_SPEED 60.0f  // Units per second

static void moveplat_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.movePlat.startX = inst->posX;
    inst->state.movePlat.startY = inst->posY;
    inst->state.movePlat.startZ = inst->posZ;
    // Target comes from level_load; all zeros means unconfigured
    if (inst->state.movePlat.targetX == 0.0f &&
        inst->state.movePlat.targetY == 0.0f &&
        inst->state.movePlat.targetZ == 0.0f) {
        inst->state.movePlat.targetX = inst->posX;
        inst->state.movePlat.targetY = inst->posY;
        inst->state.movePlat.targetZ = inst->posZ;
    }
    inst->state.movePlat.progress = 0.0f;
    if (inst->state.movePlat.speed <= 0.0f) {
        inst->state.movePlat.speed = MOVE_PLAT_DEFAULT_SPEED;
    }
    inst->state.movePlat.direction = 1;
    inst->state.movePlat.lastDeltaX = 0.0f;
    inst->state.movePlat.lastDeltaY = 0.0f;
    inst->state.movePlat.lastDeltaZ = 0.0f;
    inst->state.movePlat.playerOnPlat = false;
    // startStationary in level_load may have cleared activated; don't override it
    if (inst->activationId == 0 || inst->state.movePlat.activated != false) {
        inst->state.movePlat.activated = true;
    }
    debugf("MovePlat init at (%.1f, %.1f, %.1f) -> target (%.1f, %.1f, %.1f) activated=%d\n",
           inst->posX, inst->posY, inst->posZ,
           inst->state.movePlat.targetX, inst->state.movePlat.targetY, inst->state.movePlat.targetZ,
           inst->state.movePlat.activated);
}

static void moveplat_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // Distance cull at 2000 units
    float dx = inst->posX - map->playerX;
    float dy = inst->posY - map->playerY;
    float dz = inst->posZ - map->playerZ;
    float distSq = dx*dx + dy*dy + dz*dz;
    
    if (distSq > 2000.0f * 2000.0f) {
        inst->state.movePlat.playerOnPlat = false;
        // Keep moving if activated, just skip player checks
        goto skip_player_check;
    }

    // Player check every 3rd frame, staggered by index
    int decoIndex = inst - map->decorations;
    int checkInterval = 3;
    bool shouldCheck = (map->frameCounter + decoIndex) % checkInterval == 0;
    
    if (shouldCheck) {
        // Cheap unrotated AABB instead of the triangle mesh (coal carts are ~30 wide)
        float halfWidth = 30.0f * inst->scaleX;
        float halfDepth = 30.0f * inst->scaleZ;
        float height = 20.0f * inst->scaleY;
        
        float px = map->playerX;
        float py = map->playerY;
        float pz = map->playerZ;
        
        bool inAABB = (px >= inst->posX - halfWidth && px <= inst->posX + halfWidth &&
                      pz >= inst->posZ - halfDepth && pz <= inst->posZ + halfDepth &&
                      py >= inst->posY - 5.0f && py <= inst->posY + height);
        
        inst->state.movePlat.playerOnPlat = inAABB;
        inst->state.movePlat.lastCheckFrame = map->frameCounter;
    }
    // Between checks, playerOnPlat holds its last value

skip_player_check:
    // Start moving once the activation id fires
    if (!inst->state.movePlat.activated && inst->activationId > 0) {
        if (activation_get(inst->activationId)) {
            inst->state.movePlat.activated = true;
            debugf("MovePlat activated via activationId=%d\n", inst->activationId);
        }
    }

    float prevX = inst->posX;
    float prevY = inst->posY;
    float prevZ = inst->posZ;

    if (inst->state.movePlat.activated) {
        float dx = inst->state.movePlat.targetX - inst->state.movePlat.startX;
        float dy = inst->state.movePlat.targetY - inst->state.movePlat.startY;
        float dz = inst->state.movePlat.targetZ - inst->state.movePlat.startZ;
        float totalDist = sqrtf(dx * dx + dy * dy + dz * dz);

        if (totalDist > 0.1f) {
            float progressDelta = (inst->state.movePlat.speed * deltaTime) / totalDist;
            inst->state.movePlat.progress += progressDelta * inst->state.movePlat.direction;

            if (inst->state.movePlat.progress >= 1.0f) {
                inst->state.movePlat.progress = 1.0f;
                inst->state.movePlat.direction = -1;
            } else if (inst->state.movePlat.progress <= 0.0f) {
                inst->state.movePlat.progress = 0.0f;
                inst->state.movePlat.direction = 1;
            }

            float t = inst->state.movePlat.progress;

            inst->posX = inst->state.movePlat.startX + dx * t;
            inst->posY = inst->state.movePlat.startY + dy * t;
            inst->posZ = inst->state.movePlat.startZ + dz * t;
        }
    }

    // Deltas used to carry the player
    inst->state.movePlat.lastDeltaX = inst->posX - prevX;
    inst->state.movePlat.lastDeltaY = inst->posY - prevY;
    inst->state.movePlat.lastDeltaZ = inst->posZ - prevZ;
}

// Hive moving platform behavior
// Moves to target while stood on, returns after the player leaves.

#define HIVE_MOVING_DEFAULT_SPEED 80.0f  // Units per second

static void hivemoving_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.movePlat.startX = inst->posX;
    inst->state.movePlat.startY = inst->posY;
    inst->state.movePlat.startZ = inst->posZ;
    // All-zero target means unconfigured
    if (inst->state.movePlat.targetX == 0.0f &&
        inst->state.movePlat.targetY == 0.0f &&
        inst->state.movePlat.targetZ == 0.0f) {
        inst->state.movePlat.targetX = inst->posX;
        inst->state.movePlat.targetY = inst->posY;
        inst->state.movePlat.targetZ = inst->posZ;
    }
    inst->state.movePlat.progress = 0.0f;
    if (inst->state.movePlat.speed <= 0.0f) {
        inst->state.movePlat.speed = HIVE_MOVING_DEFAULT_SPEED;
    }
    inst->state.movePlat.direction = 0;
    inst->state.movePlat.lastDeltaX = 0.0f;
    inst->state.movePlat.lastDeltaY = 0.0f;
    inst->state.movePlat.lastDeltaZ = 0.0f;
    inst->state.movePlat.playerOnPlat = false;
    inst->state.movePlat.activated = true;  // Always active
    inst->state.movePlat.returnDelayTimer = 0.0f;
    debugf("HiveMoving init at (%.1f, %.1f, %.1f) -> target (%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ,
           inst->state.movePlat.targetX, inst->state.movePlat.targetY, inst->state.movePlat.targetZ);
}

static void hivemoving_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // Player-on-platform test against the collision triangles
    DecoTypeRuntime* decoType = map_get_deco_type(map, inst->type);
    bool playerOn = false;

    if (decoType && decoType->collision) {
        CollisionMesh* mesh = decoType->collision;
        float px = map->playerX;
        float py = map->playerY;
        float pz = map->playerZ;

        float cosR = fm_cosf(inst->rotY);
        float sinR = fm_sinf(inst->rotY);

        for (int i = 0; i < mesh->count && !playerOn; i++) {
            CollisionTriangle* t = &mesh->triangles[i];

            // Transform triangle to world space: scale -> rotate Y -> translate
            float sx0 = t->x0 * inst->scaleX;
            float sz0 = t->z0 * inst->scaleZ;
            float x0 = sx0 * cosR - sz0 * sinR + inst->posX;
            float y0 = t->y0 * inst->scaleY + inst->posY;
            float z0 = sx0 * sinR + sz0 * cosR + inst->posZ;
            float sx1 = t->x1 * inst->scaleX;
            float sz1 = t->z1 * inst->scaleZ;
            float x1 = sx1 * cosR - sz1 * sinR + inst->posX;
            float y1 = t->y1 * inst->scaleY + inst->posY;
            float z1 = sx1 * sinR + sz1 * cosR + inst->posZ;
            float sx2 = t->x2 * inst->scaleX;
            float sz2 = t->z2 * inst->scaleZ;
            float x2 = sx2 * cosR - sz2 * sinR + inst->posX;
            float y2 = t->y2 * inst->scaleY + inst->posY;
            float z2 = sx2 * sinR + sz2 * cosR + inst->posZ;

            // AABB culling
            float minX = fminf(fminf(x0, x1), x2);
            float maxX = fmaxf(fmaxf(x0, x1), x2);
            float minZ = fminf(fminf(z0, z1), z2);
            float maxZ = fmaxf(fmaxf(z0, z1), z2);
            if (px < minX - 5.0f || px > maxX + 5.0f || pz < minZ - 5.0f || pz > maxZ + 5.0f) continue;

            // Point in triangle, projected onto XZ
            float v0x = x2 - x0, v0z = z2 - z0;
            float v1x = x1 - x0, v1z = z1 - z0;
            float v2x = px - x0, v2z = pz - z0;

            float dot00 = v0x * v0x + v0z * v0z;
            float dot01 = v0x * v1x + v0z * v1z;
            float dot02 = v0x * v2x + v0z * v2z;
            float dot11 = v1x * v1x + v1z * v1z;
            float dot12 = v1x * v2x + v1z * v2z;

            float invDenom = 1.0f / (dot00 * dot11 - dot01 * dot01);
            float u = (dot11 * dot02 - dot01 * dot12) * invDenom;
            float v = (dot00 * dot12 - dot01 * dot02) * invDenom;

            if (u >= -0.1f && v >= -0.1f && (u + v) <= 1.1f) {
                float triY = y0 + u * (y2 - y0) + v * (y1 - y0);
                if (py >= triY - 5.0f && py <= triY + 25.0f) {
                    playerOn = true;
                }
            }
        }
    }

    inst->state.movePlat.playerOnPlat = playerOn;

    // On: head to target. Off: wait 1s, then return.
    if (playerOn) {
        inst->state.movePlat.direction = 1;
        inst->state.movePlat.returnDelayTimer = 0.0f;
    } else {
        inst->state.movePlat.returnDelayTimer += deltaTime;
        if (inst->state.movePlat.returnDelayTimer >= 1.0f) {
            inst->state.movePlat.direction = -1;  // Return to start after delay
        } else {
            inst->state.movePlat.direction = 0;  // Stay in place during delay
        }
    }

    float prevX = inst->posX;
    float prevY = inst->posY;
    float prevZ = inst->posZ;

    float dx = inst->state.movePlat.targetX - inst->state.movePlat.startX;
    float dy = inst->state.movePlat.targetY - inst->state.movePlat.startY;
    float dz = inst->state.movePlat.targetZ - inst->state.movePlat.startZ;
    float totalDist = sqrtf(dx * dx + dy * dy + dz * dz);

    if (totalDist > 0.1f) {
        float progressDelta = (inst->state.movePlat.speed * deltaTime) / totalDist;
        inst->state.movePlat.progress += progressDelta * inst->state.movePlat.direction;

        if (inst->state.movePlat.progress >= 1.0f) {
            inst->state.movePlat.progress = 1.0f;
        } else if (inst->state.movePlat.progress <= 0.0f) {
            inst->state.movePlat.progress = 0.0f;
        }

        float t = inst->state.movePlat.progress;

        inst->posX = inst->state.movePlat.startX + dx * t;
        inst->posY = inst->state.movePlat.startY + dy * t;
        inst->posZ = inst->state.movePlat.startZ + dz * t;
    }

    // Deltas used to carry the player
    inst->state.movePlat.lastDeltaX = inst->posX - prevX;
    inst->state.movePlat.lastDeltaY = inst->posY - prevY;
    inst->state.movePlat.lastDeltaZ = inst->posZ - prevZ;
}

// Moving rock behavior
// Cycles through up to 4 waypoints, snapping back to the first; rideable.

#define MOVING_ROCK_DEFAULT_SPEED 60.0f  // Units per second

static void movingrock_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    // Starting position is waypoint 0
    inst->state.movingRock.waypoints[0][0] = inst->posX;
    inst->state.movingRock.waypoints[0][1] = inst->posY;
    inst->state.movingRock.waypoints[0][2] = inst->posZ;

    // If waypoints weren't set from level file, default to staying in place
    if (inst->state.movingRock.waypointCount < 2) {
        inst->state.movingRock.waypointCount = 1;
    }

    inst->state.movingRock.currentTarget = 1;
    inst->state.movingRock.progress = 0.0f;

    if (inst->state.movingRock.speed <= 0.0f) {
        inst->state.movingRock.speed = MOVING_ROCK_DEFAULT_SPEED;
    }

    inst->state.movingRock.lastDeltaX = 0.0f;
    inst->state.movingRock.lastDeltaY = 0.0f;
    inst->state.movingRock.lastDeltaZ = 0.0f;
    inst->state.movingRock.playerOnPlat = false;

    // startStationary in level_load may have cleared activated; don't override it
    if (inst->activationId == 0 || inst->state.movingRock.activated != false) {
        inst->state.movingRock.activated = true;
    }

    debugf("MovingRock init at (%.1f, %.1f, %.1f) with %d waypoints, speed=%.1f\n",
           inst->posX, inst->posY, inst->posZ,
           inst->state.movingRock.waypointCount, inst->state.movingRock.speed);
}

static void movingrock_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    // Distance cull at 2000 units
    float dx = inst->posX - map->playerX;
    float dy = inst->posY - map->playerY;
    float dz = inst->posZ - map->playerZ;
    float distSq = dx*dx + dy*dy + dz*dz;
    
    if (distSq > 2000.0f * 2000.0f) {
        inst->state.movingRock.playerOnPlat = false;
        // Keep moving if activated, just skip player checks
        goto skip_player_check;
    }

    // Player check every 3rd frame, staggered by index
    int decoIndex = inst - map->decorations;
    int checkInterval = 3;
    bool shouldCheck = (map->frameCounter + decoIndex) % checkInterval == 0;
    
    if (shouldCheck) {
        // Cheap unrotated AABB instead of the triangle mesh (rocks are ~50 wide)
        float halfWidth = 50.0f * inst->scaleX;
        float halfDepth = 50.0f * inst->scaleZ;
        float height = 30.0f * inst->scaleY;
        
        float px = map->playerX;
        float py = map->playerY;
        float pz = map->playerZ;
        
        bool inAABB = (px >= inst->posX - halfWidth && px <= inst->posX + halfWidth &&
                      pz >= inst->posZ - halfDepth && pz <= inst->posZ + halfDepth &&
                      py >= inst->posY - 5.0f && py <= inst->posY + height);
        
        inst->state.movingRock.playerOnPlat = inAABB;
        inst->state.movingRock.lastCheckFrame = map->frameCounter;
    }
    // Between checks, playerOnPlat holds its last value

skip_player_check:
    if (!inst->state.movingRock.activated && inst->activationId > 0) {
        if (activation_get(inst->activationId)) {
            inst->state.movingRock.activated = true;
            debugf("MovingRock activated via activationId=%d\n", inst->activationId);
        }
    }

    float prevX = inst->posX;
    float prevY = inst->posY;
    float prevZ = inst->posZ;

    if (inst->state.movingRock.activated && inst->state.movingRock.waypointCount >= 2) {
        // 0 -> 1 -> 2 -> 3, then snap back to 0
        int current = (inst->state.movingRock.currentTarget - 1 + inst->state.movingRock.waypointCount) % inst->state.movingRock.waypointCount;
        int target = inst->state.movingRock.currentTarget;

        float startX = inst->state.movingRock.waypoints[current][0];
        float startY = inst->state.movingRock.waypoints[current][1];
        float startZ = inst->state.movingRock.waypoints[current][2];
        float targetX = inst->state.movingRock.waypoints[target][0];
        float targetY = inst->state.movingRock.waypoints[target][1];
        float targetZ = inst->state.movingRock.waypoints[target][2];

        float dx = targetX - startX;
        float dy = targetY - startY;
        float dz = targetZ - startZ;
        float totalDist = sqrtf(dx * dx + dy * dy + dz * dz);

        if (totalDist > 0.1f) {
            // 3x faster going down
            float speedMult = (dy < -1.0f) ? 3.0f : 1.0f;

            float progressDelta = (inst->state.movingRock.speed * speedMult * deltaTime) / totalDist;
            inst->state.movingRock.progress += progressDelta;

            if (inst->state.movingRock.progress >= 1.0f) {
                inst->state.movingRock.progress = 0.0f;

                inst->state.movingRock.currentTarget++;

                // Past the last waypoint: snap back to 0
                if (inst->state.movingRock.currentTarget >= inst->state.movingRock.waypointCount) {
                    inst->state.movingRock.currentTarget = 1;
                    inst->posX = inst->state.movingRock.waypoints[0][0];
                    inst->posY = inst->state.movingRock.waypoints[0][1];
                    inst->posZ = inst->state.movingRock.waypoints[0][2];
                }
            }

            float t = inst->state.movingRock.progress;

            inst->posX = startX + dx * t;
            inst->posY = startY + dy * t;
            inst->posZ = startZ + dz * t;
        }
    }

    // Deltas used to carry the player
    inst->state.movingRock.lastDeltaX = inst->posX - prevX;
    inst->state.movingRock.lastDeltaY = inst->posY - prevY;
    inst->state.movingRock.lastDeltaZ = inst->posZ - prevZ;
}

// Jukebox behavior
// Animated skeleton plus a UV-scrolled FX overlay.

#define JUKEBOX_FX_TEXTURE_SPEED 0.8f  // Texture scroll speed (cycles per second)

static void jukebox_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.jukebox.textureOffset = 0.0f;
    inst->state.jukebox.isPlaying = false;
    inst->state.jukebox.blendIn = 0.0f;
    debugf("Jukebox init at (%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ);
}

static void jukebox_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;
    if (inst->state.jukebox.isPlaying) {
        // Blend idle -> anim
        if (inst->state.jukebox.blendIn < 1.0f) {
            inst->state.jukebox.blendIn += deltaTime * 0.5f;  // 2 second blend
            if (inst->state.jukebox.blendIn > 1.0f) {
                inst->state.jukebox.blendIn = 1.0f;
            }
        }
        inst->state.jukebox.textureOffset += JUKEBOX_FX_TEXTURE_SPEED * deltaTime;
        if (inst->state.jukebox.textureOffset >= 1.0f) {
            inst->state.jukebox.textureOffset -= 1.0f;
        }
    }
}

// Monitor table behavior
// Screen texture scrolls downward like a data readout

#define MONITOR_SCREEN_TEXTURE_SPEED 1.5f  // Texture scroll speed (cycles per second)

static void monitortable_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.monitorTable.textureOffset = 0.0f;
    debugf("MonitorTable init at (%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ);
}

static void monitortable_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    (void)map;
    // No wrap: UV tiling repeats it, and wrapping caused a visible jump
    inst->state.monitorTable.textureOffset += MONITOR_SCREEN_TEXTURE_SPEED * deltaTime;
    // Wrap at a large value to avoid float precision loss over long sessions
    if (inst->state.monitorTable.textureOffset > 1000.0f) {
        inst->state.monitorTable.textureOffset -= 1000.0f;
    }
}

// Disco ball behavior
// Starts up high, drops and spins while a jukebox plays.

#define DISCOBALL_DESCENT_SPEED 30.0f    // Units per second descent
#define DISCOBALL_DESCENT_AMOUNT 80.0f   // How far to descend
#define DISCOBALL_ROTATION_SPEED 2.0f    // Radians per second

static void discoball_init(DecoInstance* inst, MapRuntime* map) {
    (void)map;
    inst->state.discoBall.startY = inst->posY;
    inst->state.discoBall.targetY = inst->posY - DISCOBALL_DESCENT_AMOUNT;
    inst->state.discoBall.currentY = 0.0f;  // Offset from original position
    inst->state.discoBall.rotation = 0.0f;
    inst->state.discoBall.isActive = false;
    inst->state.discoBall.isSpinning = false;
    debugf("DiscoBall init at (%.1f, %.1f, %.1f)\n",
           inst->posX, inst->posY, inst->posZ);
}

static void discoball_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    bool jukeboxPlaying = false;
    for (int i = 0; i < map->decoCount; i++) {
        DecoInstance* other = &map->decorations[i];
        if (other->active && other->type == DECO_JUKEBOX && other->state.jukebox.isPlaying) {
            jukeboxPlaying = true;
            break;
        }
    }

    if (jukeboxPlaying && !inst->state.discoBall.isActive) {
        inst->state.discoBall.isActive = true;
        inst->state.discoBall.isSpinning = false;
    }

    if (inst->state.discoBall.isActive) {
        if (!inst->state.discoBall.isSpinning) {
            inst->state.discoBall.currentY -= DISCOBALL_DESCENT_SPEED * deltaTime;
            if (inst->state.discoBall.currentY <= -DISCOBALL_DESCENT_AMOUNT) {
                inst->state.discoBall.currentY = -DISCOBALL_DESCENT_AMOUNT;
                inst->state.discoBall.isSpinning = true;
                debugf("DiscoBall finished descending, now spinning!\n");
            }
        }

        if (inst->state.discoBall.isSpinning) {
            inst->state.discoBall.rotation += DISCOBALL_ROTATION_SPEED * deltaTime;
        } else {
            inst->state.discoBall.rotation += DISCOBALL_ROTATION_SPEED * 0.2f * deltaTime;
        }

        if (inst->state.discoBall.rotation > 6.28318f) {
            inst->state.discoBall.rotation -= 6.28318f;
        }
    }
}

// Bulldozer behavior

#define BULLDOZER_SPEED 40.0f
#define BULLDOZER_TURN_SPEED 0.5f    // Radians per second
#define BULLDOZER_PUSH_STRENGTH 15.0f
#define BULLDOZER_PUSH_COOLDOWN 0.3f
#define BULLDOZER_GRAVITY 400.0f
#define BULLDOZER_DETECTION_RANGE 200.0f
#define BULLDOZER_CLIFF_CHECK_DIST 70.0f  // How far ahead to check for cliffs (bulldozer is big)
#define BULLDOZER_MAX_STEP_DOWN 25.0f      // Max drop before refusing to move
#define BULLDOZER_CLIFF_PAUSE_TIME 0.5f    // Pause at cliff edge before reversing
#define BULLDOZER_CLIFF_REVERSE_TIME 1.0f  // Time to reverse away from cliff

static void bulldozer_init(DecoInstance* inst, MapRuntime* map) {
    inst->state.bulldozer.velX = 0.0f;
    inst->state.bulldozer.velZ = 0.0f;
    inst->state.bulldozer.velY = 0.0f;
    inst->state.bulldozer.isGrounded = false;
    inst->state.bulldozer.moveDir = 0.0f;
    inst->state.bulldozer.pushCooldown = 0.0f;
    inst->state.bulldozer.damageCooldown = 0.0f;
    inst->state.bulldozer.spawnX = inst->posX;
    inst->state.bulldozer.spawnY = inst->posY;
    inst->state.bulldozer.spawnZ = inst->posZ;
    inst->state.bulldozer.spawnRotY = inst->rotY;
    inst->state.bulldozer.speed = BULLDOZER_SPEED;
    // Set by map_add_decoration_patrol
    inst->state.bulldozer.patrolPoints = NULL;
    inst->state.bulldozer.patrolPointCount = 0;
    inst->state.bulldozer.currentPatrolIndex = 0;
    inst->state.bulldozer.pauseTimer = 0.0f;
    inst->state.bulldozer.chasingPlayer = false;
    inst->state.bulldozer.cliffPauseTimer = 0.0f;
    inst->state.bulldozer.reverseTimer = 0.0f;

    DecoTypeRuntime* dozerType = map_get_deco_type(map, DECO_BULLDOZER);
    if (dozerType && dozerType->model && dozerType->hasSkeleton) {
        inst->skeleton = t3d_skeleton_create(dozerType->model);
        inst->hasOwnSkeleton = true;
        inst->animCount = 0;

        T3DAnim anim = t3d_anim_create(dozerType->model, "dozer_loop");
        if (anim.animRef) {
            t3d_anim_attach(&anim, &inst->skeleton);
            t3d_anim_set_looping(&anim, true);
            t3d_anim_set_playing(&anim, true);
            inst->anims[inst->animCount++] = anim;
        }
    }
}

static void bulldozer_update(DecoInstance* inst, MapRuntime* map, float deltaTime) {
    if (inst->state.bulldozer.pushCooldown > 0.0f) {
        inst->state.bulldozer.pushCooldown -= deltaTime;
    }
    if (inst->state.bulldozer.damageCooldown > 0.0f) {
        inst->state.bulldozer.damageCooldown -= deltaTime;
    }

    // Cliff avoidance: pause, then reverse, then back to normal
    if (inst->state.bulldozer.cliffPauseTimer > 0.0f) {
        inst->state.bulldozer.cliffPauseTimer -= deltaTime;
        inst->state.bulldozer.velX = 0.0f;
        inst->state.bulldozer.velZ = 0.0f;

        if (inst->state.bulldozer.cliffPauseTimer <= 0.0f) {
            inst->state.bulldozer.cliffPauseTimer = 0.0f;
            inst->state.bulldozer.reverseTimer = BULLDOZER_CLIFF_REVERSE_TIME;
        }
    }
    else if (inst->state.bulldozer.reverseTimer > 0.0f) {
        // Reverse away from the cliff
        inst->state.bulldozer.reverseTimer -= deltaTime;
        float dirX = sinf(inst->state.bulldozer.moveDir);
        float dirZ = cosf(inst->state.bulldozer.moveDir);
        inst->state.bulldozer.velX = dirX * inst->state.bulldozer.speed * 0.5f;  // Half speed reverse
        inst->state.bulldozer.velZ = -dirZ * inst->state.bulldozer.speed * 0.5f;

        if (inst->state.bulldozer.reverseTimer <= 0.0f) {
            inst->state.bulldozer.reverseTimer = 0.0f;
        }
    }
    // Waypoint pause (separate from the cliff pause)
    else if (inst->state.bulldozer.pauseTimer > 0.0f) {
        inst->state.bulldozer.pauseTimer -= deltaTime;
        inst->state.bulldozer.velX = 0.0f;
        inst->state.bulldozer.velZ = 0.0f;
    } else {
        float dx = map->playerX - inst->posX;
        float dz = map->playerZ - inst->posZ;
        float distSq = dx * dx + dz * dz;

        bool playerInRange = distSq < BULLDOZER_DETECTION_RANGE * BULLDOZER_DETECTION_RANGE;
        inst->state.bulldozer.chasingPlayer = playerInRange;

        if (playerInRange) {
            // Chase
            float dist = sqrtf(distSq);
            float dirX = dx / dist;
            float dirZ = dz / dist;
            float targetDir = atan2f(-dirX, dirZ);
            while (targetDir < 0) targetDir += 6.283185f;
            while (inst->state.bulldozer.moveDir < 0) inst->state.bulldozer.moveDir += 6.283185f;
            if(inst->state.bulldozer.moveDir - targetDir > 0.6f || inst->state.bulldozer.moveDir - targetDir < -0.6f) { // Player more than ~35 degrees off moveDir
                inst->state.bulldozer.velX = 0.0f;
                inst->state.bulldozer.velZ = 0.0f;
                float dirDiff = targetDir - inst->state.bulldozer.moveDir;
                if (dirDiff > 3.141592f) dirDiff -= 6.283185f;
                if (dirDiff < -3.141592f) dirDiff += 6.283185f;

                float turnAmount = BULLDOZER_TURN_SPEED * deltaTime;
                if (fabsf(dirDiff) < turnAmount) {
                    inst->state.bulldozer.moveDir = targetDir;
                } else {
                    if (dirDiff > 0) {
                        inst->state.bulldozer.moveDir += turnAmount;
                    } else {
                        inst->state.bulldozer.moveDir -= turnAmount;
                    }
                }
            } else{
                dirX = sinf(inst->state.bulldozer.moveDir);
                dirZ = cosf(inst->state.bulldozer.moveDir);
                inst->state.bulldozer.velX = -dirX * inst->state.bulldozer.speed;
                inst->state.bulldozer.velZ = dirZ * inst->state.bulldozer.speed;
            }
        } else if (inst->state.bulldozer.patrolPoints != NULL && inst->state.bulldozer.patrolPointCount > 1) {
            T3DVec3* target = &inst->state.bulldozer.patrolPoints[inst->state.bulldozer.currentPatrolIndex];

            float pdx = target->v[0] - inst->posX;
            float pdz = target->v[2] - inst->posZ;
            float pDistSq = pdx * pdx + pdz * pdz;

            if (pDistSq < 100.0f) {
                inst->state.bulldozer.currentPatrolIndex = (inst->state.bulldozer.currentPatrolIndex + 1) % inst->state.bulldozer.patrolPointCount;
                inst->state.bulldozer.pauseTimer = 0.5f;
                inst->state.bulldozer.velX = 0.0f;
                inst->state.bulldozer.velZ = 0.0f;
            } else {
                float pDist = sqrtf(pDistSq);
                float pdirX = pdx / pDist;
                float pdirZ = pdz / pDist;

                inst->state.bulldozer.velX = pdirX * inst->state.bulldozer.speed * 0.6f;  // Slower patrol
                inst->state.bulldozer.velZ = pdirZ * inst->state.bulldozer.speed * 0.6f;
                inst->state.bulldozer.moveDir = atan2f(-pdirX, pdirZ);
            }
        } else {
            inst->state.bulldozer.velX = 0.0f;
            inst->state.bulldozer.velZ = 0.0f;
        }
    }

    if (!inst->state.bulldozer.isGrounded) {
        inst->state.bulldozer.velY -= BULLDOZER_GRAVITY * deltaTime;
    }

    // Cliff check far ahead (it's big), only when driving forward
    bool isReversing = inst->state.bulldozer.reverseTimer > 0.0f;
    bool isCliffPausing = inst->state.bulldozer.cliffPauseTimer > 0.0f;
    if (!isReversing && !isCliffPausing &&
        (inst->state.bulldozer.velX != 0.0f || inst->state.bulldozer.velZ != 0.0f) && map->mapLoader) {
        float velLen = sqrtf(inst->state.bulldozer.velX * inst->state.bulldozer.velX +
                            inst->state.bulldozer.velZ * inst->state.bulldozer.velZ);
        if (velLen > 0.1f) {
            float dirX = inst->state.bulldozer.velX / velLen;
            float dirZ = inst->state.bulldozer.velZ / velLen;
            float checkX = inst->posX + dirX * BULLDOZER_CLIFF_CHECK_DIST;
            float checkZ = inst->posZ + dirZ * BULLDOZER_CLIFF_CHECK_DIST;

            float currentGroundY = maploader_get_ground_height(map->mapLoader, inst->posX, inst->posY + 50.0f, inst->posZ);
            float aheadGroundY = maploader_get_ground_height(map->mapLoader, checkX, inst->posY + 50.0f, checkZ);

            if (currentGroundY > INVALID_GROUND_Y && aheadGroundY > INVALID_GROUND_Y) {
                if (currentGroundY - aheadGroundY > BULLDOZER_MAX_STEP_DOWN) {
                    // Stop and pause at the edge
                    inst->state.bulldozer.velX = 0.0f;
                    inst->state.bulldozer.velZ = 0.0f;
                    inst->state.bulldozer.cliffPauseTimer = BULLDOZER_CLIFF_PAUSE_TIME;
                }
            }
        }
    }

    inst->posX += inst->state.bulldozer.velX * deltaTime;
    inst->posZ += inst->state.bulldozer.velZ * deltaTime;
    inst->posY += inst->state.bulldozer.velY * deltaTime;

    // Fell off the map: respawn
    if (inst->posY < -500.0f) {
        inst->posX = inst->state.bulldozer.spawnX;
        inst->posY = inst->state.bulldozer.spawnY;
        inst->posZ = inst->state.bulldozer.spawnZ;
        inst->rotY = inst->state.bulldozer.spawnRotY;
        inst->state.bulldozer.velX = 0.0f;
        inst->state.bulldozer.velY = 0.0f;
        inst->state.bulldozer.velZ = 0.0f;
        inst->state.bulldozer.isGrounded = false;
        inst->state.bulldozer.moveDir = inst->state.bulldozer.spawnRotY;
        inst->state.bulldozer.chasingPlayer = false;
        inst->state.bulldozer.currentPatrolIndex = 0;
        inst->state.bulldozer.pauseTimer = 0.5f;
        inst->state.bulldozer.cliffPauseTimer = 0.0f;
        inst->state.bulldozer.reverseTimer = 0.0f;
        return;
    }

    if (map->mapLoader) {
        float groundY = maploader_get_ground_height(map->mapLoader, inst->posX, inst->posY + 50.0f, inst->posZ);
        inst->state.bulldozer.isGrounded = false;
        if (groundY > INVALID_GROUND_Y && inst->state.bulldozer.velY <= 0 && inst->posY <= groundY + 1.0f) {
            inst->posY = groundY;
            inst->state.bulldozer.velY = 0.0f;
            inst->state.bulldozer.isGrounded = true;
        }

        float pushX = 0.0f, pushZ = 0.0f;
        if (maploader_check_walls(map->mapLoader, inst->posX, inst->posY, inst->posZ, 15.0f, 30.0f, &pushX, &pushZ)) {
            inst->posX += pushX;
            inst->posZ += pushZ;
        }
    }

    inst->rotY = inst->state.bulldozer.moveDir;

    if (inst->hasOwnSkeleton && inst->animCount > 0) {
        t3d_anim_update(&inst->anims[0], deltaTime);
        if (skeleton_is_valid(&inst->skeleton)) {
            t3d_skeleton_update(&inst->skeleton);
        }
    }
}

static void bulldozer_on_player_collide(DecoInstance* inst, MapRuntime* map, float px, float py, float pz) {
    (void)map;
    (void)px;
    (void)py;
    (void)pz;

    extern bool player_is_dead(void);
    extern void player_push(float fromX, float fromZ, float strength);
    extern void player_take_damage(int damage);

    if (player_is_dead()) return;

    // Constant push, no cooldown
    player_push(inst->posX, inst->posZ, BULLDOZER_PUSH_STRENGTH);

    // 1 damage every 0.5s
    if (inst->state.bulldozer.damageCooldown <= 0.0f) {
        player_take_damage(1);
        inst->state.bulldozer.damageCooldown = 0.5f;
    }
}

#endif // MAP_DATA_H
