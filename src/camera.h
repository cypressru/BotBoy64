#ifndef CAMERA_H
#define CAMERA_H

#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include <stdbool.h>

#include "mapLoader.h"

// Third-person follow camera with smoothing and wall collision

#define CAM_Y_OFFSET 49.0f
#define CAM_Z_OFFSET -150.0f
#define CAM_Z_OFFSET_MULTIPLAYER -60.0f  // closer for the half-height splitscreen views
#define CAM_CHARGE_PULLBACK -30.0f   // extra pullback while charging a jump
#define CAM_LEAD_AMOUNT 3.0f         // look-ahead = velocity * this
#define CAM_SMOOTH_X 0.08f           // lerp factors, per frame
#define CAM_SMOOTH_Y 0.06f
#define CAM_COLLISION_SMOOTH 0.06f

typedef struct {
    T3DVec3 pos;
    T3DVec3 target;
    float smoothX;
    float smoothY;
    float smoothTargetX;  // look-at X, drifts toward the jump arc while charging
    float chargePullback;
    float zOffset;        // negative = behind the player
    // Smoothed separately so wall pushes don't snap the camera
    float collisionSmoothX;
    float collisionSmoothY;
    float collisionSmoothZ;
} CameraState;

void camera_init(CameraState* cam, float playerX, float playerY, float playerZ);

// CAM_Z_OFFSET_MULTIPLAYER for splitscreen
void camera_set_z_offset(CameraState* cam, float zOffset);

// chargeRatio is 0..1; arcEndX is where the charged jump would land
void camera_update(CameraState* cam,
                   float playerX, float playerY, float playerZ,
                   float velX, float velZ,
                   bool isCharging, float chargeRatio, float arcEndX);

// Like camera_update, but pulls the camera in front of walls.
// mapLoader may be NULL (no collision). deathZoom is 0..1.
void camera_update_with_collision(CameraState* cam,
                                  float playerX, float playerY, float playerZ,
                                  float velX, float velZ,
                                  bool isCharging, float chargeRatio, float arcEndX,
                                  MapLoader* mapLoader, float deathZoom);

void camera_get_vectors(CameraState* cam, T3DVec3* outPos, T3DVec3* outTarget);

void camera_apply_shake(CameraState* cam, float shakeX, float shakeY);

// Jump straight behind the player, no smoothing
void camera_snap(CameraState* cam, float playerX, float playerY, float playerZ);

#endif // CAMERA_H
