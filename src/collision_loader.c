// Collision loader globals, one definition shared by all translation units

#include "collision_loader.h"

LoadedCollision g_loadedCollision[MAX_LOADED_COLLISION];
int g_loadedCollisionCount = 0;
bool g_collisionLoaderInitialized = false;
