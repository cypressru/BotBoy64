#ifndef LEVEL1_H
#define LEVEL1_H

// Level 1: playground / test hub

static const LevelData LEVEL_1_DATA = {
    .name = "Welcome to BotBoy",

    // Segments are laid out left to right
    .segments = {
        "rom:/level1.t3dm"
    },
    .segmentCount = 1,

    // Decorations (X coordinates adjusted by -514.4 for non-chunked map alignment)
    .decorations = {
    { DECO_TRANSITIONCOLLISION, 153.3f, 52.0f, 478.5f, -0.00f, 0.25f, 0.25f, 0.25f, .targetLevel = 1 },
{ DECO_PLAYERSPAWN, 107.5f, 52.2f, 13.6f, -0.00f, 0.17f, 0.17f, 0.17f },
{ DECO_TRANSITIONCOLLISION, 76.8f, 52.0f, 478.5f, -0.00f, 0.25f, 0.25f, 0.25f, .targetLevel = 2 },
{ DECO_TRANSITIONCOLLISION, -9.9f, 52.0f, 478.5f, -0.00f, 0.25f, 0.25f, 0.25f, .targetLevel = 3 },
{ DECO_TRANSITIONCOLLISION, -91.7f, 52.0f, 478.5f, -0.00f, 0.25f, 0.25f, 0.25f, .targetLevel = 4 },
{ DECO_TRANSITIONCOLLISION, -185.9f, 52.0f, 478.5f, -0.00f, 0.25f, 0.25f, 0.25f, .targetLevel = 5 },
{ DECO_TRANSITIONCOLLISION, -275.2f, 52.0f, 478.5f, -0.00f, 0.25f, 0.25f, 0.25f, .targetLevel = 6 },
{ DECO_LEVEL_TRANSITION, -1929.5f, 109.9f, 13.6f, -0.00f, 2.93f, 2.93f, 2.93f, .targetLevel = 1 },

},
.decorationCount = 8,

    // Map spans X=-2022..320
    .playerStartX = 0.0f,
    .playerStartY = 0.0f,
    .playerStartZ = 0.0f,

    .music = "rom:/scrap1.wav64",

    // 3 = full body (legs)
    .bodyPart = 3,

    // Lines collision up with the visuals
    .mapRotY = 90.0f,

    // Optional point light
    .hasPointLight = false,
    .lightX = 0.0f,
    .lightY = 0.0f,
    .lightZ = 0.0f,

    // Directional light, pointing toward the light (0,0,0 = default 1,1,1)
    .lightDirX = -0.2f,
    .lightDirY = 0.5f,
    .lightDirZ = -1.0f,

    // Ambient, 0-255 (0,0,0 = default 80 gray)
    .ambientR = 0,
    .ambientG = 0,
    .ambientB = 0,

    // Directional color, 0-255 (0,0,0 = default white)
    .directionalR = 0,
    .directionalG = 0,
    .directionalB = 0,

    // Clear color
    .bgR = 0,
    .bgG = 0,
    .bgB = 0,

    // Fog (off)
    .fogEnabled = false,
    .fogR = 0,
    .fogG = 0,
    .fogB = 0,
    .fogNear = 0,
    .fogFar = 0,
};

#endif // LEVEL1_H
