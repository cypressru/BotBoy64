#ifndef COLLISION_LOADER_H
#define COLLISION_LOADER_H

// Loads .col collision files from ROM, which keeps the data out of the ELF and saves RAM.
// Format (big-endian): "COL1", u32 triangle count, then 36 bytes (9 floats) per triangle.

#include <libdragon.h>
#include <asset.h>
#include <stdlib.h>
#include <string.h>
#include "collision.h"

// Level 4 needs 40+ for all its decoration types
#define MAX_LOADED_COLLISION 48

#define COL_MAGIC 0x434F4C31  // "COL1"

typedef struct {
    char name[32];              // e.g. "level1_chunk0"
    CollisionMesh mesh;
    CollisionTriangle* data;    // owned, freed on unload
    bool loaded;
} LoadedCollision;

// Defined in collision_loader.c
extern LoadedCollision g_loadedCollision[MAX_LOADED_COLLISION];
extern int g_loadedCollisionCount;
extern bool g_collisionLoaderInitialized;

static inline void collision_loader_init(void) {
    if (g_collisionLoaderInitialized) return;

    for (int i = 0; i < MAX_LOADED_COLLISION; i++) {
        g_loadedCollision[i].loaded = false;
        g_loadedCollision[i].data = NULL;
        g_loadedCollision[i].mesh.triangles = NULL;
        g_loadedCollision[i].mesh.count = 0;
        g_loadedCollision[i].mesh.grid.built = false;
    }
    g_loadedCollisionCount = 0;
    g_collisionLoaderInitialized = true;
    debugf("Collision loader initialized\n");
}

// Cached by name. NULL on failure.
static inline CollisionMesh* collision_load(const char* name) {
    if (!g_collisionLoaderInitialized) {
        collision_loader_init();
    }

    for (int i = 0; i < g_loadedCollisionCount; i++) {
        if (g_loadedCollision[i].loaded &&
            strcmp(g_loadedCollision[i].name, name) == 0) {
            return &g_loadedCollision[i].mesh;
        }
    }

    if (g_loadedCollisionCount >= MAX_LOADED_COLLISION) {
        debugf("Collision loader: too many meshes loaded (max %d)\n", MAX_LOADED_COLLISION);
        return NULL;
    }

    LoadedCollision* slot = &g_loadedCollision[g_loadedCollisionCount];

    char romPath[64];
    snprintf(romPath, sizeof(romPath), "rom:/%s.col", name);

    // asset_load handles DFS for us
    int fileSize = 0;
    uint8_t* fileData = asset_load(romPath, &fileSize);
    if (!fileData) {
        debugf("Collision loader: failed to load %s\n", romPath);
        return NULL;
    }

    // 8-byte header
    if (fileSize < 8) {
        debugf("Collision loader: %s too small (%d bytes)\n", romPath, fileSize);
        free(fileData);
        return NULL;
    }

    uint32_t magic = *(uint32_t*)fileData;
    if (magic != COL_MAGIC) {
        debugf("Collision loader: invalid magic in %s (got 0x%08X)\n", romPath, magic);
        free(fileData);
        return NULL;
    }

    uint32_t triCount = *(uint32_t*)(fileData + 4);

    if (triCount == 0) {
        debugf("Collision loader: %s has 0 triangles\n", romPath);
        free(fileData);
        return NULL;
    }

    int expectedSize = 8 + triCount * sizeof(CollisionTriangle);
    if (triCount > (uint32_t)(fileSize - 8) / sizeof(CollisionTriangle)) {
        debugf("Collision loader: %s truncated (got %d, expected %d)\n", romPath, fileSize, expectedSize);
        free(fileData);
        return NULL;
    }

    // Copy the triangles out, fileData gets freed
    CollisionTriangle* triangles = malloc(sizeof(CollisionTriangle) * triCount);
    if (!triangles) {
        debugf("Collision loader: failed to allocate %d triangles for %s\n", triCount, name);
        free(fileData);
        return NULL;
    }

    memcpy(triangles, fileData + 8, sizeof(CollisionTriangle) * triCount);

    free(fileData);

    strncpy(slot->name, name, sizeof(slot->name) - 1);
    slot->name[sizeof(slot->name) - 1] = '\0';
    slot->data = triangles;
    slot->mesh.triangles = triangles;
    slot->mesh.count = triCount;
    slot->mesh.grid.built = false;
    slot->loaded = true;

    g_loadedCollisionCount++;

    debugf("Collision loaded: %s (%d triangles, %d bytes)\n",
           name, triCount, (int)(sizeof(CollisionTriangle) * triCount));

    return &slot->mesh;
}

static inline void collision_loader_free_all(void) {
    for (int i = 0; i < g_loadedCollisionCount; i++) {
        if (g_loadedCollision[i].loaded && g_loadedCollision[i].data) {
            free(g_loadedCollision[i].data);
            g_loadedCollision[i].data = NULL;
            g_loadedCollision[i].mesh.triangles = NULL;
            g_loadedCollision[i].mesh.count = 0;
            g_loadedCollision[i].loaded = false;
        }
    }
    g_loadedCollisionCount = 0;
    debugf("Collision loader: freed all meshes\n");
}

static inline void collision_loader_free(const char* name) {
    for (int i = 0; i < g_loadedCollisionCount; i++) {
        if (g_loadedCollision[i].loaded &&
            strcmp(g_loadedCollision[i].name, name) == 0) {
            if (g_loadedCollision[i].data) {
                free(g_loadedCollision[i].data);
            }
            g_loadedCollision[i].data = NULL;
            g_loadedCollision[i].mesh.triangles = NULL;
            g_loadedCollision[i].mesh.count = 0;
            g_loadedCollision[i].loaded = false;
            debugf("Collision loader: freed %s\n", name);
            return;
        }
    }
}

#endif // COLLISION_LOADER_H
