#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdbool.h>
#include <math.h>
#include "collision.h"
#include "constants.h"

// Moving platforms
// The player tracks the platform it's standing on. Each frame the platform's
// displacement (velocity + rotation) is applied before other physics, then
// physics runs as normal. Platforms update themselves and register here, so
// there are no special cases scattered around.

struct DecoInstance;
struct MapRuntime;

typedef enum {
    PLATFORM_NONE = 0,
    PLATFORM_ELEVATOR,      // Moves up/down only
    PLATFORM_COG,           // Rotates around Z axis (ferris wheel style)
} PlatformType;

// What to apply to the player this frame
typedef struct {
    float deltaX, deltaY, deltaZ;
    bool onPlatform;
    bool overrideGroundPhysics;  // skip normal ground collision
    PlatformType type;
    struct DecoInstance* platform;   // unused for now
    float wallPushX, wallPushZ;      // for rotating platforms
    bool hitWall;
} PlatformResult;

// platform_get_displacement() lives in mapData.h, after DecoInstance is defined.
// Call it once per frame, before movement and collision.

static inline void platform_result_init(PlatformResult* result) {
    result->deltaX = 0.0f;
    result->deltaY = 0.0f;
    result->deltaZ = 0.0f;
    result->onPlatform = false;
    result->overrideGroundPhysics = false;
    result->type = PLATFORM_NONE;
    result->platform = NULL;
    result->wallPushX = 0.0f;
    result->wallPushZ = 0.0f;
    result->hitWall = false;
}

#endif // PLATFORM_H
