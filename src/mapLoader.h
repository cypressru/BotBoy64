#ifndef MAP_LOADER_H
#define MAP_LOADER_H

#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmodel.h>
#include "collision.h"
#include "collision_registry.h"
#include <stdbool.h>
#include <string.h>
#include <math.h>

#define MAX_MAP_SEGMENTS 32
#define MAX_CACHED_MODELS 16
#define MAX_COLLISION_CHUNKS 8  // per segment

// Collision is looked up by model name, scale defaults to 1.0
typedef struct {
    const char* modelPath;           // e.g. "rom:/test_map.t3dm"
    float scaleX, scaleY, scaleZ;
} MapSegmentDef;

typedef struct {
    const char* path;
    T3DModel* model;
} CachedModel;

typedef struct {
    T3DModel* model;
    CollisionMesh* collision;           // used when not chunked
    CollisionMesh* collisionChunks[MAX_COLLISION_CHUNKS];
    int collisionChunkCount;            // 0 = use single collision
    float posX, posY, posZ;
    float scaleX, scaleY, scaleZ;
    float rotY;  // radians, on top of the base 90 deg
    float collisionOffX, collisionOffZ;  // may differ from posX/Z for chunks
    float collisionScaleX, collisionScaleZ;  // may differ from scaleX/Z for chunks
    float width;
    float extentMin, extentMax;  // X extent after rotation (from model Z AABB)
    // World bounds for visibility culling
    float worldMinX, worldMaxX;
    float worldMinY, worldMaxY;
    float worldMinZ, worldMaxZ;
    bool isChunk;  // chunk with baked world-space transforms
    bool active;
    bool loaded;
} MapSegment;

typedef struct {
    MapSegment segments[MAX_MAP_SEGMENTS];
    int count;
    float visibilityRange;
    T3DMat4FP* matrixFP;
    int fbCount;

    CachedModel modelCache[MAX_CACHED_MODELS];
    int cacheCount;

    // From LevelData.mapRotY, used by the collision rebuild (visuals handle it separately)
    float mapRotY;
} MapLoader;

// Model caching

static inline T3DModel* maploader_get_cached_model(MapLoader* loader, const char* path) {
    for (int i = 0; i < loader->cacheCount; i++) {
        if (strcmp(loader->modelCache[i].path, path) == 0) {
            return loader->modelCache[i].model;
        }
    }

    if (loader->cacheCount >= MAX_CACHED_MODELS) {
        debugf("MapLoader: Model cache full!\n");
        return NULL;
    }

    T3DModel* model = t3d_model_load(path);
    if (model) {
        loader->modelCache[loader->cacheCount].path = path;
        loader->modelCache[loader->cacheCount].model = model;
        loader->cacheCount++;
        debugf("MapLoader: Loaded model %s\n", path);
    }
    return model;
}

static inline void maploader_init(MapLoader* loader, int fbCount, float visibilityRange) {
    loader->count = 0;
    loader->fbCount = fbCount;
    loader->visibilityRange = visibilityRange;
    loader->matrixFP = NULL;
    loader->cacheCount = 0;
    loader->mapRotY = 0.0f;

    for (int i = 0; i < MAX_MAP_SEGMENTS; i++) {
        loader->segments[i].model = NULL;
        loader->segments[i].collision = NULL;
        loader->segments[i].collisionChunkCount = 0;
        for (int j = 0; j < MAX_COLLISION_CHUNKS; j++) {
            loader->segments[i].collisionChunks[j] = NULL;
        }
        loader->segments[i].collisionOffX = 0.0f;
        loader->segments[i].collisionOffZ = 0.0f;
        loader->segments[i].collisionScaleX = 1.0f;
        loader->segments[i].collisionScaleZ = 1.0f;
        loader->segments[i].worldMinX = -99999.0f;
        loader->segments[i].worldMaxX = 99999.0f;
        loader->segments[i].worldMinY = -99999.0f;
        loader->segments[i].worldMaxY = 99999.0f;
        loader->segments[i].worldMinZ = -99999.0f;
        loader->segments[i].worldMaxZ = 99999.0f;
        loader->segments[i].isChunk = false;
        loader->segments[i].loaded = false;
        loader->segments[i].active = false;
    }

    for (int i = 0; i < MAX_CACHED_MODELS; i++) {
        loader->modelCache[i].path = NULL;
        loader->modelCache[i].model = NULL;
    }
}

// Loads segments in order, laid end to end along -X
static inline void maploader_load(MapLoader* loader, MapSegmentDef* defs, int count) {
    if (count > MAX_MAP_SEGMENTS) count = MAX_MAP_SEGMENTS;

    char nameBuffer[64];

    for (int i = 0; i < count; i++) {
        MapSegment* seg = &loader->segments[i];

        seg->model = maploader_get_cached_model(loader, defs[i].modelPath);

        seg->scaleX = defs[i].scaleX > 0 ? defs[i].scaleX : 1.0f;
        seg->scaleY = defs[i].scaleY > 0 ? defs[i].scaleY : 1.0f;
        seg->scaleZ = defs[i].scaleZ > 0 ? defs[i].scaleZ : 1.0f;

        extract_model_name(defs[i].modelPath, nameBuffer, sizeof(nameBuffer));

        bool isChunkName = (strstr(nameBuffer, "_chunk") != NULL);

        if (isChunkName) {
            // Chunk segment: one matching collision chunk
            seg->collision = collision_find_single_chunk(nameBuffer);
            seg->collisionChunkCount = 0;
            if (seg->collision) {
                debugf("MapLoader: Found single chunk collision for %s (%d triangles)\n",
                    nameBuffer, seg->collision->count);
            } else {
                debugf("MapLoader: No chunk collision found for %s\n", nameBuffer);
            }
        } else {
            // Otherwise try a chunked collision group first
            seg->collisionChunkCount = collision_find_chunks(nameBuffer, seg->collisionChunks, MAX_COLLISION_CHUNKS);

            if (seg->collisionChunkCount > 0) {
                seg->collision = NULL;
                int totalTris = 0;
                for (int c = 0; c < seg->collisionChunkCount; c++) {
                    totalTris += seg->collisionChunks[c]->count;
                }
                debugf("MapLoader: Found %d collision chunks for %s (%d total triangles)\n",
                    seg->collisionChunkCount, nameBuffer, totalTris);
            } else {
                // Fall back to a single mesh
                seg->collision = collision_find(nameBuffer);
                if (seg->collision) {
                    debugf("MapLoader: Found collision for %s (%d triangles)\n",
                        nameBuffer, seg->collision->count);
                } else {
                    debugf("MapLoader: No collision found for %s\n", nameBuffer);
                }
            }
        }

        seg->loaded = true;

        // Chunks sit at the origin, their verts are already world-space
        seg->isChunk = isChunkName;

        if (seg->model != NULL) {
            debugf("MapLoader: %s AABB X[%d,%d] Y[%d,%d] Z[%d,%d]\n",
                nameBuffer,
                seg->model->aabbMin[0], seg->model->aabbMax[0],
                seg->model->aabbMin[1], seg->model->aabbMax[1],
                seg->model->aabbMin[2], seg->model->aabbMax[2]);

            if (seg->isChunk) {
                // Effectively unrotated, world X = model X
                seg->extentMin = seg->model->aabbMin[0] * seg->scaleX;
                seg->extentMax = seg->model->aabbMax[0] * seg->scaleX;
            } else {
                // 90 deg Y rotation: local Z becomes world -X
                seg->extentMin = -seg->model->aabbMax[2] * seg->scaleZ;
                seg->extentMax = -seg->model->aabbMin[2] * seg->scaleZ;
            }
            seg->width = seg->extentMax - seg->extentMin;
            debugf("MapLoader: %s extents [%.1f, %.1f] width=%.1f\n",
                nameBuffer, seg->extentMin, seg->extentMax, seg->width);
        } else {
            seg->extentMin = -50.0f;
            seg->extentMax = 50.0f;
            seg->width = 100.0f;
        }

        if (seg->isChunk) {
            seg->posX = 0.0f;
            seg->posY = 0.0f;
            seg->posZ = 0.0f;
            seg->rotY = 0.0f;

            // World bounds come later in maploader_rebuild_collision_grids, once mapRotY is known
            debugf("MapLoader: [%d] %s is a chunk\n", i, nameBuffer);
        } else if (i == 0) {
            // First segment: right edge at X=0
            seg->posX = -seg->extentMax;
            debugf("MapLoader: [%d] %s first segment, posX = -extentMax = %.1f\n",
                i, nameBuffer, seg->posX);
        } else {
            // Right edge touches the previous segment's left edge
            MapSegment* prev = &loader->segments[i - 1];
            float prevLeftEdge = prev->posX + prev->extentMin;
            seg->posX = prevLeftEdge - seg->extentMax;
            debugf("MapLoader: [%d] %s prev[%d] leftEdge=%.1f, posX = %.1f - %.1f = %.1f\n",
                i, nameBuffer, i-1, prevLeftEdge, prevLeftEdge, seg->extentMax, seg->posX);
        }
        if (!seg->isChunk) {
            seg->posY = 0.0f;
            seg->posZ = 0.0f;
        }

        debugf("MapLoader: [%d] %s FINAL pos=(%.1f, %.1f, %.1f) edges=[%.1f, %.1f]\n",
            i, nameBuffer, seg->posX, seg->posY, seg->posZ,
            seg->posX + seg->extentMin, seg->posX + seg->extentMax);

        // 90 deg to match the T3D coordinate system
        float collisionRotY = T3D_DEG_TO_RAD(90.0f);

        seg->collisionOffX = seg->posX;
        seg->collisionOffZ = seg->posZ;
        seg->collisionScaleX = seg->scaleX;
        seg->collisionScaleZ = seg->scaleZ;

        if (seg->collisionChunkCount > 0) {
            for (int c = 0; c < seg->collisionChunkCount; c++) {
                if (seg->collisionChunks[c] && seg->collisionChunks[c]->count > 0) {
                    collision_build_spatial_grid(seg->collisionChunks[c], seg->collisionOffX, seg->collisionOffZ, seg->collisionScaleX, seg->collisionScaleZ, collisionRotY);
                }
            }
            debugf("MapLoader: Built spatial grids for %d chunks with rot=%.1f deg, offset=%.1f, scale=%.2f\n", seg->collisionChunkCount, collisionRotY * 180.0f / 3.14159f, seg->collisionOffX, seg->collisionScaleX);
        } else if (seg->collision && seg->collision->count > 0) {
            collision_build_spatial_grid(seg->collision, seg->collisionOffX, seg->collisionOffZ, seg->collisionScaleX, seg->collisionScaleZ, collisionRotY);
            debugf("MapLoader: Built spatial grid for %s (%d tris)\n", nameBuffer, seg->collision->count);
        }
    }

    loader->count = count;

    if (loader->matrixFP != NULL) {
        free_uncached(loader->matrixFP);
    }
    loader->matrixFP = malloc_uncached(sizeof(T3DMat4FP) * loader->fbCount * count);
}

static inline void maploader_load_simple(MapLoader* loader, const char* const* modelPaths, int count) {
    MapSegmentDef defs[MAX_MAP_SEGMENTS];
    for (int i = 0; i < count && i < MAX_MAP_SEGMENTS; i++) {
        defs[i].modelPath = modelPaths[i];
        defs[i].scaleX = 1.0f;
        defs[i].scaleY = 1.0f;
        defs[i].scaleZ = 1.0f;
    }
    maploader_load(loader, defs, count);
}

// Call after level_load sets loader->mapRotY. Rebuilds the grids with the final
// rotation and computes world bounds for visibility culling.
static inline void maploader_rebuild_collision_grids(MapLoader* loader) {
    // Collision data is in unrotated model space: base 90 deg + level rotation
    float collisionRotY = T3D_DEG_TO_RAD(90.0f) + loader->mapRotY;
    float cosR = fast_cos(collisionRotY);
    float sinR = fast_sin(collisionRotY);

    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];

        // Chunks: bounds from the model AABB, since this is for visual culling
        if (seg->isChunk) {
            if (seg->collision && seg->collision->count > 0) {
                collision_build_spatial_grid(seg->collision, seg->collisionOffX, seg->collisionOffZ,
                    seg->collisionScaleX, seg->collisionScaleZ, collisionRotY);
            }

            if (seg->model) {
                float aabbMinX = seg->model->aabbMin[0] * seg->scaleX;
                float aabbMaxX = seg->model->aabbMax[0] * seg->scaleX;
                float aabbMinY = seg->model->aabbMin[1] * seg->scaleY;
                float aabbMaxY = seg->model->aabbMax[1] * seg->scaleY;
                float aabbMinZ = seg->model->aabbMin[2] * seg->scaleZ;
                float aabbMaxZ = seg->model->aabbMax[2] * seg->scaleZ;

                // Rotate all 4 XZ corners, same rotation as collision (incl. mapRotY)
                seg->worldMinX = 99999.0f;
                seg->worldMaxX = -99999.0f;
                seg->worldMinZ = 99999.0f;
                seg->worldMaxZ = -99999.0f;

                float rx = aabbMinX * cosR - aabbMinZ * sinR + seg->posX;
                float rz = aabbMinX * sinR + aabbMinZ * cosR + seg->posZ;
                if (rx < seg->worldMinX) seg->worldMinX = rx;
                if (rx > seg->worldMaxX) seg->worldMaxX = rx;
                if (rz < seg->worldMinZ) seg->worldMinZ = rz;
                if (rz > seg->worldMaxZ) seg->worldMaxZ = rz;

                rx = aabbMinX * cosR - aabbMaxZ * sinR + seg->posX;
                rz = aabbMinX * sinR + aabbMaxZ * cosR + seg->posZ;
                if (rx < seg->worldMinX) seg->worldMinX = rx;
                if (rx > seg->worldMaxX) seg->worldMaxX = rx;
                if (rz < seg->worldMinZ) seg->worldMinZ = rz;
                if (rz > seg->worldMaxZ) seg->worldMaxZ = rz;

                rx = aabbMaxX * cosR - aabbMinZ * sinR + seg->posX;
                rz = aabbMaxX * sinR + aabbMinZ * cosR + seg->posZ;
                if (rx < seg->worldMinX) seg->worldMinX = rx;
                if (rx > seg->worldMaxX) seg->worldMaxX = rx;
                if (rz < seg->worldMinZ) seg->worldMinZ = rz;
                if (rz > seg->worldMaxZ) seg->worldMaxZ = rz;

                rx = aabbMaxX * cosR - aabbMaxZ * sinR + seg->posX;
                rz = aabbMaxX * sinR + aabbMaxZ * cosR + seg->posZ;
                if (rx < seg->worldMinX) seg->worldMinX = rx;
                if (rx > seg->worldMaxX) seg->worldMaxX = rx;
                if (rz < seg->worldMinZ) seg->worldMinZ = rz;
                if (rz > seg->worldMaxZ) seg->worldMaxZ = rz;

                seg->worldMinY = aabbMinY + seg->posY;
                seg->worldMaxY = aabbMaxY + seg->posY;

                debugf("Chunk %d bounds (from model AABB, rot=%.0f°): X[%.0f,%.0f] Z[%.0f,%.0f]\n",
                    i, collisionRotY * 180.0f / 3.14159f, seg->worldMinX, seg->worldMaxX, seg->worldMinZ, seg->worldMaxZ);
            } else {
                // No model: always visible
                seg->worldMinX = -99999.0f;
                seg->worldMaxX = 99999.0f;
                seg->worldMinY = -99999.0f;
                seg->worldMaxY = 99999.0f;
                seg->worldMinZ = -99999.0f;
                seg->worldMaxZ = 99999.0f;

                debugf("Chunk %d bounds: no model, always visible\n", i);
            }
            continue;
        }

        // Non-chunk segments: bounds from collision data
        seg->worldMinX = 99999.0f;
        seg->worldMaxX = -99999.0f;
        seg->worldMinY = 99999.0f;
        seg->worldMaxY = -99999.0f;
        seg->worldMinZ = 99999.0f;
        seg->worldMaxZ = -99999.0f;

        if (seg->collisionChunkCount > 0) {
            // Use collision scale, not visual scale
            for (int c = 0; c < seg->collisionChunkCount; c++) {
                CollisionMesh* chunk = seg->collisionChunks[c];
                if (chunk && chunk->count > 0) {
                    collision_build_spatial_grid(chunk, seg->collisionOffX, seg->collisionOffZ, seg->collisionScaleX, seg->collisionScaleZ, collisionRotY);

                    for (int t = 0; t < chunk->count; t++) {
                        CollisionTriangle* tri = &chunk->triangles[t];
                        float x0 = (tri->x0 * cosR - tri->z0 * sinR) * seg->collisionScaleX + seg->collisionOffX;
                        float y0 = tri->y0 * seg->scaleY + seg->posY;
                        float z0 = (tri->x0 * sinR + tri->z0 * cosR) * seg->collisionScaleZ + seg->collisionOffZ;
                        float x1 = (tri->x1 * cosR - tri->z1 * sinR) * seg->collisionScaleX + seg->collisionOffX;
                        float y1 = tri->y1 * seg->scaleY + seg->posY;
                        float z1 = (tri->x1 * sinR + tri->z1 * cosR) * seg->collisionScaleZ + seg->collisionOffZ;
                        float x2 = (tri->x2 * cosR - tri->z2 * sinR) * seg->collisionScaleX + seg->collisionOffX;
                        float y2 = tri->y2 * seg->scaleY + seg->posY;
                        float z2 = (tri->x2 * sinR + tri->z2 * cosR) * seg->collisionScaleZ + seg->collisionOffZ;

                        if (x0 < seg->worldMinX) seg->worldMinX = x0;
                        if (x0 > seg->worldMaxX) seg->worldMaxX = x0;
                        if (x1 < seg->worldMinX) seg->worldMinX = x1;
                        if (x1 > seg->worldMaxX) seg->worldMaxX = x1;
                        if (x2 < seg->worldMinX) seg->worldMinX = x2;
                        if (x2 > seg->worldMaxX) seg->worldMaxX = x2;

                        if (y0 < seg->worldMinY) seg->worldMinY = y0;
                        if (y0 > seg->worldMaxY) seg->worldMaxY = y0;
                        if (y1 < seg->worldMinY) seg->worldMinY = y1;
                        if (y1 > seg->worldMaxY) seg->worldMaxY = y1;
                        if (y2 < seg->worldMinY) seg->worldMinY = y2;
                        if (y2 > seg->worldMaxY) seg->worldMaxY = y2;

                        if (z0 < seg->worldMinZ) seg->worldMinZ = z0;
                        if (z0 > seg->worldMaxZ) seg->worldMaxZ = z0;
                        if (z1 < seg->worldMinZ) seg->worldMinZ = z1;
                        if (z1 > seg->worldMaxZ) seg->worldMaxZ = z1;
                        if (z2 < seg->worldMinZ) seg->worldMinZ = z2;
                        if (z2 > seg->worldMaxZ) seg->worldMaxZ = z2;
                    }
                }
            }
            debugf("MapLoader: Segment %d rebuilt %d chunks, bounds X[%.0f,%.0f] Z[%.0f,%.0f]\n",
                i, seg->collisionChunkCount, seg->worldMinX, seg->worldMaxX, seg->worldMinZ, seg->worldMaxZ);
        } else if (seg->collision && seg->collision->count > 0) {
            collision_build_spatial_grid(seg->collision, seg->collisionOffX, seg->collisionOffZ, seg->collisionScaleX, seg->collisionScaleZ, collisionRotY);

            for (int t = 0; t < seg->collision->count; t++) {
                CollisionTriangle* tri = &seg->collision->triangles[t];
                float x0 = (tri->x0 * cosR - tri->z0 * sinR) * seg->collisionScaleX + seg->collisionOffX;
                float y0 = tri->y0 * seg->scaleY + seg->posY;
                float z0 = (tri->x0 * sinR + tri->z0 * cosR) * seg->collisionScaleZ + seg->collisionOffZ;
                float x1 = (tri->x1 * cosR - tri->z1 * sinR) * seg->collisionScaleX + seg->collisionOffX;
                float y1 = tri->y1 * seg->scaleY + seg->posY;
                float z1 = (tri->x1 * sinR + tri->z1 * cosR) * seg->collisionScaleZ + seg->collisionOffZ;
                float x2 = (tri->x2 * cosR - tri->z2 * sinR) * seg->collisionScaleX + seg->collisionOffX;
                float y2 = tri->y2 * seg->scaleY + seg->posY;
                float z2 = (tri->x2 * sinR + tri->z2 * cosR) * seg->collisionScaleZ + seg->collisionOffZ;

                if (x0 < seg->worldMinX) seg->worldMinX = x0;
                if (x0 > seg->worldMaxX) seg->worldMaxX = x0;
                if (x1 < seg->worldMinX) seg->worldMinX = x1;
                if (x1 > seg->worldMaxX) seg->worldMaxX = x1;
                if (x2 < seg->worldMinX) seg->worldMinX = x2;
                if (x2 > seg->worldMaxX) seg->worldMaxX = x2;

                if (y0 < seg->worldMinY) seg->worldMinY = y0;
                if (y0 > seg->worldMaxY) seg->worldMaxY = y0;
                if (y1 < seg->worldMinY) seg->worldMinY = y1;
                if (y1 > seg->worldMaxY) seg->worldMaxY = y1;
                if (y2 < seg->worldMinY) seg->worldMinY = y2;
                if (y2 > seg->worldMaxY) seg->worldMaxY = y2;

                if (z0 < seg->worldMinZ) seg->worldMinZ = z0;
                if (z0 > seg->worldMaxZ) seg->worldMaxZ = z0;
                if (z1 < seg->worldMinZ) seg->worldMinZ = z1;
                if (z1 > seg->worldMaxZ) seg->worldMaxZ = z1;
                if (z2 < seg->worldMinZ) seg->worldMinZ = z2;
                if (z2 > seg->worldMaxZ) seg->worldMaxZ = z2;
            }
            debugf("MapLoader: Segment %d rebuilt, bounds X[%.0f,%.0f] Z[%.0f,%.0f]\n",
                i, seg->worldMinX, seg->worldMaxX, seg->worldMinZ, seg->worldMaxZ);
        }
    }
}

// A segment is active while the point is inside its XZ bounds plus visibilityRange
static inline void maploader_update_visibility(MapLoader* loader, float checkX, float checkZ) {
    float visMargin = loader->visibilityRange;

    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (!seg->loaded) continue;

        bool wasActive = seg->active;

        bool inX = (checkX >= seg->worldMinX - visMargin && checkX <= seg->worldMaxX + visMargin);
        bool inZ = (checkZ >= seg->worldMinZ - visMargin && checkZ <= seg->worldMaxZ + visMargin);

        seg->active = (inX && inZ);

        if (seg->active != wasActive) {
            if (seg->active) {
                debugf("Chunk %d LOADED (pos: %.0f,%.0f in X[%.0f,%.0f] Z[%.0f,%.0f])\n",
                    i, checkX, checkZ, seg->worldMinX, seg->worldMaxX,
                    seg->worldMinZ, seg->worldMaxZ);
            } else {
                debugf("Chunk %d UNLOADED (pos: %.0f,%.0f outside X[%.0f,%.0f] Z[%.0f,%.0f])\n",
                    i, checkX, checkZ, seg->worldMinX, seg->worldMaxX,
                    seg->worldMinZ, seg->worldMaxZ);
            }
        }
    }
}

// Multiplayer: active if any player is in range
static inline void maploader_update_visibility_multi(MapLoader* loader,
    float* checkXs, float* checkZs, int numPlayers) {
    float visMargin = loader->visibilityRange;

    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (!seg->loaded) continue;

        bool wasActive = seg->active;
        bool anyPlayerInRange = false;

        for (int p = 0; p < numPlayers; p++) {
            float checkX = checkXs[p];
            float checkZ = checkZs[p];
            bool inX = (checkX >= seg->worldMinX - visMargin && checkX <= seg->worldMaxX + visMargin);
            bool inZ = (checkZ >= seg->worldMinZ - visMargin && checkZ <= seg->worldMaxZ + visMargin);
            if (inX && inZ) {
                anyPlayerInRange = true;
                break;
            }
        }

        seg->active = anyPlayerInRange;

        if (seg->active != wasActive) {
            if (seg->active) {
                debugf("Chunk %d LOADED (multiplayer)\n", i);
            } else {
                debugf("Chunk %d UNLOADED (multiplayer)\n", i);
            }
        }
    }
}

static inline bool maploader_segment_has_collision(MapSegment* seg) {
    if (seg->collisionChunkCount > 0) return true;
    return (seg->collision != NULL && seg->collision->count > 0);
}

static inline float maploader_get_ground_height(MapLoader* loader, float px, float py, float pz) {
    float bestY = -9999.0f;

    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (!seg->active || !maploader_segment_has_collision(seg)) continue;

        // Use collision scale, not visual scale
        if (seg->collisionChunkCount > 0) {
            for (int c = 0; c < seg->collisionChunkCount; c++) {
                CollisionMesh* chunk = seg->collisionChunks[c];
                if (!chunk || chunk->count == 0 || !chunk->triangles) continue;

                // Skip chunks whose grid doesn't contain the player
                if (chunk->grid.built) {
                    SpatialGrid* grid = &chunk->grid;
                    float gridMaxX = grid->gridMinX + grid->cellSizeX * SPATIAL_GRID_WIDTH;
                    float gridMaxZ = grid->gridMinZ + grid->cellSizeZ * SPATIAL_GRID_DEPTH;
                    if (px < grid->gridMinX || px > gridMaxX ||
                        pz < grid->gridMinZ || pz > gridMaxZ) {
                        continue;
                    }
                }

                float groundY = collision_get_ground_height_scaled(
                    chunk, px, py, pz,
                    seg->collisionOffX, seg->posY, seg->collisionOffZ,
                    seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ
                );
                if (groundY > bestY) bestY = groundY;
            }
        } else if (seg->collision) {
            // Same early-out for a single mesh
            CollisionMesh* mesh = seg->collision;
            if (mesh->grid.built) {
                SpatialGrid* grid = &mesh->grid;
                float gridMaxX = grid->gridMinX + grid->cellSizeX * SPATIAL_GRID_WIDTH;
                float gridMaxZ = grid->gridMinZ + grid->cellSizeZ * SPATIAL_GRID_DEPTH;
                if (px < grid->gridMinX || px > gridMaxX ||
                    pz < grid->gridMinZ || pz > gridMaxZ) {
                    continue;
                }
            }

            float groundY = collision_get_ground_height_scaled(
                mesh, px, py, pz,
                seg->collisionOffX, seg->posY, seg->collisionOffZ,
                seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ
            );
            if (groundY > bestY) bestY = groundY;
        }
    }

    return bestY;
}

// For head bonks. INVALID_CEILING_Y if there's no ceiling.
static inline float maploader_get_ceiling_height(MapLoader* loader, float px, float py, float pz) {
    float bestY = INVALID_CEILING_Y;

    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (!seg->active || !maploader_segment_has_collision(seg)) continue;

        // No grid early-out here: the grid is built from the floor XZ projection and
        // angled ceilings may fall outside it
        if (seg->collisionChunkCount > 0) {
            for (int c = 0; c < seg->collisionChunkCount; c++) {
                CollisionMesh* chunk = seg->collisionChunks[c];
                if (!chunk || chunk->count == 0 || !chunk->triangles) continue;

                float ceilingY = collision_get_ceiling_height_scaled(
                    chunk, px, py, pz,
                    seg->collisionOffX, seg->posY, seg->collisionOffZ,
                    seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ
                );
                if (ceilingY < bestY) bestY = ceilingY;
            }
        } else if (seg->collision) {
            float ceilingY = collision_get_ceiling_height_scaled(
                seg->collision, px, py, pz,
                seg->collisionOffX, seg->posY, seg->collisionOffZ,
                seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ
            );
            if (ceilingY < bestY) bestY = ceilingY;
        }
    }

    return bestY;
}

// Ground height and normal, for shadow projection
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
static inline float maploader_get_ground_height_normal(MapLoader* loader, float px, float py, float pz,
    float* outNX, float* outNY, float* outNZ) {
    float bestY = -9999.0f;
    *outNX = 0.0f; *outNY = 1.0f; *outNZ = 0.0f;  // Default: up

    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (!seg->active || !maploader_segment_has_collision(seg)) continue;

        // Use collision scale, not visual scale
        if (seg->collisionChunkCount > 0) {
            for (int c = 0; c < seg->collisionChunkCount; c++) {
                CollisionMesh* chunk = seg->collisionChunks[c];
                if (!chunk || chunk->count == 0 || !chunk->triangles) continue;

                // Skip chunks whose grid doesn't contain the player. This is the big win.
                if (chunk->grid.built) {
                    SpatialGrid* grid = &chunk->grid;
                    float gridMaxX = grid->gridMinX + grid->cellSizeX * SPATIAL_GRID_WIDTH;
                    float gridMaxZ = grid->gridMinZ + grid->cellSizeZ * SPATIAL_GRID_DEPTH;
                    if (px < grid->gridMinX || px > gridMaxX ||
                        pz < grid->gridMinZ || pz > gridMaxZ) {
                        continue;
                    }
                }

                float nx, ny, nz;
                float groundY = collision_get_ground_height_normal(
                    chunk, px, py, pz,
                    seg->collisionOffX, seg->posY, seg->collisionOffZ,
                    seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ,
                    &nx, &ny, &nz
                );
                if (groundY > bestY) {
                    bestY = groundY;
                    *outNX = nx; *outNY = ny; *outNZ = nz;
                }
            }
        } else if (seg->collision) {
            // Same early-out for a single mesh
            CollisionMesh* mesh = seg->collision;
            if (mesh->grid.built) {
                SpatialGrid* grid = &mesh->grid;
                float gridMaxX = grid->gridMinX + grid->cellSizeX * SPATIAL_GRID_WIDTH;
                float gridMaxZ = grid->gridMinZ + grid->cellSizeZ * SPATIAL_GRID_DEPTH;
                if (px < grid->gridMinX || px > gridMaxX ||
                    pz < grid->gridMinZ || pz > gridMaxZ) {
                    continue;
                }
            }

            float nx, ny, nz;
            float groundY = collision_get_ground_height_normal(
                mesh, px, py, pz,
                seg->collisionOffX, seg->posY, seg->collisionOffZ,
                seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ,
                &nx, &ny, &nz
            );
            if (groundY > bestY) {
                bestY = groundY;
                *outNX = nx; *outNY = ny; *outNZ = nz;
            }
        }
    }

    return bestY;
}
#pragma GCC diagnostic pop

static inline bool maploader_check_walls_ex(MapLoader* loader,
    float px, float py, float pz, float radius, float playerHeight,
    float* outPushX, float* outPushZ, float playerGroundY) {

    *outPushX = 0.0f;
    *outPushZ = 0.0f;
    bool collided = false;

    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (!seg->active || !maploader_segment_has_collision(seg)) continue;

        // Use collision scale, not visual scale
        if (seg->collisionChunkCount > 0) {
            for (int c = 0; c < seg->collisionChunkCount; c++) {
                CollisionMesh* chunk = seg->collisionChunks[c];
                if (!chunk || chunk->count == 0 || !chunk->triangles) continue;

                // Skip chunks whose grid doesn't contain the player (radius as margin)
                if (chunk->grid.built) {
                    SpatialGrid* grid = &chunk->grid;
                    float gridMaxX = grid->gridMinX + grid->cellSizeX * SPATIAL_GRID_WIDTH;
                    float gridMaxZ = grid->gridMinZ + grid->cellSizeZ * SPATIAL_GRID_DEPTH;
                    if (px < grid->gridMinX - radius || px > gridMaxX + radius ||
                        pz < grid->gridMinZ - radius || pz > gridMaxZ + radius) {
                        continue;
                    }
                }

                float pushX = 0.0f, pushZ = 0.0f;
                if (collision_check_walls_ex(chunk,
                    px, py, pz, radius, playerHeight,
                    seg->collisionOffX, seg->posY, seg->collisionOffZ,
                    seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ,
                    &pushX, &pushZ, playerGroundY)) {
                    *outPushX += pushX;
                    *outPushZ += pushZ;
                    collided = true;
                }
            }
        } else if (seg->collision) {
            // Same early-out for a single mesh
            CollisionMesh* mesh = seg->collision;
            if (mesh->grid.built) {
                SpatialGrid* grid = &mesh->grid;
                float gridMaxX = grid->gridMinX + grid->cellSizeX * SPATIAL_GRID_WIDTH;
                float gridMaxZ = grid->gridMinZ + grid->cellSizeZ * SPATIAL_GRID_DEPTH;
                if (px < grid->gridMinX - radius || px > gridMaxX + radius ||
                    pz < grid->gridMinZ - radius || pz > gridMaxZ + radius) {
                    continue;
                }
            }

            float pushX = 0.0f, pushZ = 0.0f;
            if (collision_check_walls_ex(mesh,
                px, py, pz, radius, playerHeight,
                seg->collisionOffX, seg->posY, seg->collisionOffZ,
                seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ,
                &pushX, &pushZ, playerGroundY)) {
                *outPushX += pushX;
                *outPushZ += pushZ;
                collided = true;
            }
        }
    }

    return collided;
}

// Legacy wrapper without ground height
static inline bool maploader_check_walls(MapLoader* loader,
    float px, float py, float pz, float radius, float playerHeight,
    float* outPushX, float* outPushZ) {
    return maploader_check_walls_ex(loader, px, py, pz, radius, playerHeight,
        outPushX, outPushZ, INVALID_GROUND_Y);
}

// Line of sight test, used for decal occlusion
static inline bool maploader_raycast_blocked(MapLoader* loader,
    float fromX, float fromY, float fromZ,
    float toX, float toY, float toZ) {

    float collisionRotY = T3D_DEG_TO_RAD(90.0f) + loader->mapRotY;

    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (!seg->active || !maploader_segment_has_collision(seg)) continue;

        // Use collision scale, not visual scale
        if (seg->collisionChunkCount > 0) {
            for (int c = 0; c < seg->collisionChunkCount; c++) {
                CollisionMesh* chunk = seg->collisionChunks[c];
                if (!chunk) continue;

                if (collision_raycast_blocked_rotated(chunk,
                    fromX, fromY, fromZ, toX, toY, toZ,
                    seg->collisionOffX, seg->posY, seg->collisionOffZ,
                    seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ,
                    collisionRotY)) {
                    return true;
                }
            }
        } else if (seg->collision) {
            if (collision_raycast_blocked_rotated(seg->collision,
                fromX, fromY, fromZ, toX, toY, toZ,
                seg->collisionOffX, seg->posY, seg->collisionOffZ,
                seg->collisionScaleX, seg->scaleY, seg->collisionScaleZ,
                collisionRotY)) {
                return true;
            }
        }
    }
    return false;
}

static bool maploader_frustum_filter(void* userData, const T3DObject *obj) {
    (void)userData;
    return obj->isVisible;
}

static inline void maploader_draw_culled(MapLoader* loader, int frameIdx, T3DViewport* viewport) {
    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (!seg->active || seg->model == NULL) continue;

        int matIdx = frameIdx * loader->count + i;
        // Base 90 deg + level rotation, same as collision
        float totalRotY = T3D_DEG_TO_RAD(90.0f) + seg->rotY;
        t3d_mat4fp_from_srt_euler(&loader->matrixFP[matIdx],
            (float[3]){seg->scaleX, seg->scaleY, seg->scaleZ},
            (float[3]){0.0f, totalRotY, 0.0f},
            (float[3]){seg->posX, seg->posY, seg->posZ}
        );

        const T3DBvh* bvh = t3d_model_bvh_get(seg->model);
        if (bvh && viewport) {
            T3DModelIter it = t3d_model_iter_create(seg->model, T3D_CHUNK_TYPE_OBJECT);
            while (t3d_model_iter_next(&it)) {
                it.object->isVisible = false;
            }

            // Build the MVP so the frustum comes out in model space for the BVH query
            T3DMat4 modelMat, mvpMat;
            t3d_mat4_from_srt_euler(&modelMat,
                (float[3]){seg->scaleX, seg->scaleY, seg->scaleZ},
                (float[3]){0.0f, totalRotY, 0.0f},
                (float[3]){seg->posX, seg->posY, seg->posZ}
            );

            T3DMat4 vmMat;
            t3d_mat4_mul(&vmMat, &viewport->matCamera, &modelMat);
            t3d_mat4_mul(&mvpMat, &viewport->matProj, &vmMat);

            T3DFrustum modelFrustum;
            t3d_mat4_to_frustum(&modelFrustum, &mvpMat);

            t3d_model_bvh_query_frustum(bvh, &modelFrustum);

            t3d_matrix_push(&loader->matrixFP[matIdx]);
            t3d_model_draw_custom(seg->model, (T3DModelDrawConf){
                .filterCb = maploader_frustum_filter
            });
            t3d_matrix_pop(1);
        } else {
            t3d_matrix_push(&loader->matrixFP[matIdx]);
            t3d_model_draw(seg->model);
            t3d_matrix_pop(1);
        }

        // Flush per segment or the RDP command buffer overflows
        rspq_flush();
    }

}

// Legacy, no frustum culling
static inline void maploader_draw(MapLoader* loader, int frameIdx) {
    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (!seg->active || seg->model == NULL) continue;

        int matIdx = frameIdx * loader->count + i;
        // Base 90 deg + level rotation
        float totalRotY = T3D_DEG_TO_RAD(90.0f) + seg->rotY;
        t3d_mat4fp_from_srt_euler(&loader->matrixFP[matIdx],
            (float[3]){seg->scaleX, seg->scaleY, seg->scaleZ},
            (float[3]){0.0f, totalRotY, 0.0f},
            (float[3]){seg->posX, seg->posY, seg->posZ}
        );

        t3d_matrix_push(&loader->matrixFP[matIdx]);
        t3d_model_draw(seg->model);
        t3d_matrix_pop(1);
    }
}

static inline int maploader_get_active_verts(MapLoader* loader) {
    int total = 0;
    for (int i = 0; i < loader->count; i++) {
        MapSegment* seg = &loader->segments[i];
        if (seg->active && seg->model != NULL) {
            total += seg->model->totalVertCount;
        }
    }
    return total;
}

static inline void maploader_free(MapLoader* loader) {
    // Each cached model is freed once
    for (int i = 0; i < loader->cacheCount; i++) {
        if (loader->modelCache[i].model) {
            t3d_model_free(loader->modelCache[i].model);
            loader->modelCache[i].model = NULL;
        }
    }
    loader->cacheCount = 0;

    // Clear collision pointers too so nothing holds stale references
    for (int i = 0; i < loader->count; i++) {
        loader->segments[i].model = NULL;
        loader->segments[i].collision = NULL;
        for (int j = 0; j < MAX_COLLISION_CHUNKS; j++) {
            loader->segments[i].collisionChunks[j] = NULL;
        }
    }

    if (loader->matrixFP != NULL) {
        free_uncached(loader->matrixFP);
        loader->matrixFP = NULL;
    }

    loader->count = 0;
}

#endif // MAP_LOADER_H
