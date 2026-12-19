#ifndef PARTICLES_H
#define PARTICLES_H

#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include <t3d/t3dmodel.h>
#include <stdbool.h>
#include <stdint.h>

// Screen-space particles, no collision

#define PARTICLES_MAX 24

typedef struct {
    float x, y, z;
    float velX, velY, velZ;  // per frame, not per second
    float life;              // seconds left
    float maxLife;           // for the fade
    uint8_t r, g, b;
    float size;              // half-size in screen px
    bool active;
} Particle;

// Ground splats left on death

#define DECALS_MAX 8

typedef struct {
    float x, y, z;
    float scale;
    float alpha;
    bool active;
} DeathDecal;

// Cartoon stars circling the player's head

#define IMPACT_STAR_COUNT 4
#define IMPACT_STAR_RADIUS 12.0f
#define IMPACT_STAR_HEIGHT 25.0f   // above the player's feet
#define IMPACT_STAR_DURATION 2.0f  // seconds

void particles_init(void);

void particles_update(float deltaTime);

// Slime splash
void particles_spawn_splash(float x, float y, float z, int count,
                            uint8_t r, uint8_t g, uint8_t b);

// Landing dust: big, slow puffs
void particles_spawn_dust(float x, float y, float z, int count);

// Oil splatter on slime hits
void particles_spawn_oil(float x, float y, float z, int count);

// Bolt pickup sparks
void particles_spawn_sparks(float x, float y, float z, int count);

void particles_spawn_decal(float x, float y, float z, float scale);

void particles_spawn_impact_stars(void);

// After 3D, before the HUD
void particles_draw(T3DViewport* viewport);

void particles_draw_impact_stars(T3DViewport* viewport,
                                 float playerX, float playerY, float playerZ);

// 3D pass. decalMat needs DECALS_MAX entries.
void particles_draw_decals(T3DModel* decalModel, T3DMat4FP* decalMat);

// 0 when not showing
float particles_get_impact_stars_timer(void);

bool particles_any_active(void);

#endif // PARTICLES_H
