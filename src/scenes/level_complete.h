#ifndef N64_LEVEL_COMPLETE_H
#define N64_LEVEL_COMPLETE_H

// Fill this in before switching to the level complete scene
typedef struct {
    int levelId;
    int boltsCollected;
    int totalBoltsInLevel;
    int deathCount;  // Deaths this attempt
    float levelTime;  // Seconds
} LevelCompleteData;

void level_complete_set_data(int levelId, int boltsCollected, int totalBolts, int deaths, float time);

void init_level_complete_scene(void);
void deinit_level_complete_scene(void);
void update_level_complete_scene(void);
void draw_level_complete_scene(void);

#endif
