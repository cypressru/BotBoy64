#ifndef SAVE_H
#define SAVE_H

#include <libdragon.h>
#include <string.h>
#include <stdbool.h>

// EEPROM save data: 3 slots plus a small global settings header.

#define SAVE_FILE_COUNT 3
#define MAX_BOLTS_PER_LEVEL 32
#define MAX_SCREWG_PER_LEVEL 8  // Golden screws are rare, 8 is plenty
#define SAVE_MAGIC 0x4E363442  // "N64B"
#define SAVE_MAX_LEVELS 12  // Must match LEVEL_COUNT in levels_generated.h
#define SETTINGS_MAGIC 0x53455454  // "SETT"

// Replays live in RAM only, way too big for EEPROM
#define REPLAY_MAX_FRAMES 5400    // 3 minutes at 30fps
#define REPLAY_MAGIC 0x52504C59   // "RPLY"

// One save slot. Layout is on-disk format, don't reorder.
typedef struct {
    uint32_t magic;
    uint8_t version;
    uint8_t flags;  // SAVE_FLAG_* bits
    uint16_t checksum;  // Byte sum, see save_calc_checksum()

    struct {
        uint8_t completed : 1;
        uint8_t hasReplay : 1;
        uint8_t reserved : 6;
        uint8_t bestRank;  // 0=none, 1=D ... 5=S
        uint32_t boltsCollected;  // Bitmask, one bit per bolt
        uint8_t screwgCollected;  // Bitmask
        uint8_t reserved2;
        uint16_t bestTimeSeconds;  // Seconds, 0 = no time yet
        uint16_t deathsOnLevel;
    } levels[SAVE_MAX_LEVELS];

    uint32_t deathCount;
    uint32_t playTimeSeconds;
    uint32_t totalBoltsCollected;
    uint16_t totalScrewgCollected;
    uint16_t reserved3;

    uint8_t currentLevel;  // Last played level
    uint8_t padding[3];

} SaveFile;

// Shared across all slots, lives in the first 16 bytes of EEPROM
typedef struct {
    uint32_t magic;
    uint8_t musicVolume;  // 0-10
    uint8_t sfxVolume;  // 0-10
    uint8_t reserved[6];
} GlobalSettings;

typedef struct {
    bool initialized;
    bool eepromPresent;
    int activeSaveSlot;  // -1 if nothing loaded
    SaveFile saves[SAVE_FILE_COUNT];
    GlobalSettings settings;
} SaveSystem;

extern SaveSystem g_saveSystem;

// Filled in by game code so save.c doesn't need levels.h
typedef struct {
    int totalBolts;
    int totalScrewg;
    int realLevelCount;  // Excludes placeholder levels
} SaveLevelInfo;

extern SaveLevelInfo g_saveLevelInfo;

uint16_t save_calc_checksum(SaveFile* save);

void save_init_new(SaveFile* save);
bool save_is_valid(SaveFile* save);

size_t save_get_eeprom_offset(int slot);
void save_system_init(void);
bool save_write_to_eeprom(int slot);
bool save_delete(int slot);
bool save_create_new(int slot);
bool save_load(int slot);
bool save_slot_has_data(int slot);
SaveFile* save_get_active(void);

void save_collect_bolt(int levelId, int boltIndex);
bool save_is_bolt_collected(int levelId, int boltIndex);
void save_collect_screwg(int levelId, int screwgIndex);
bool save_is_screwg_collected(int levelId, int screwgIndex);
void save_complete_level(int levelId);
void save_increment_deaths(void);
void save_add_play_time(float seconds);
void save_set_current_level(int levelId);
void save_auto_save(void);  // Throttled, at most one write per 5s of play time
void save_force_save(void);  // Bypasses the throttle
void save_flush_pending(void);

void save_set_level_info(int totalBolts, int totalScrewg, int realLevelCount);

void save_format_time(uint32_t seconds, char* buffer, size_t bufSize);
int save_count_collected_bolts(SaveFile* save);
int save_count_completed_levels(SaveFile* save);
int save_calc_percentage(SaveFile* save);
int save_get_total_bolts_collected(void);
int save_get_level_bolts_collected(int levelId);
int save_get_total_screwg_collected(void);
int save_get_level_screwg_collected(int levelId);

// Volume settings (0-10)
void save_set_music_volume(int volume);
void save_set_sfx_volume(int volume);
int save_get_music_volume(void);
int save_get_sfx_volume(void);
void save_apply_volume_settings(void);
void save_apply_volume_settings_safe(void);  // Call right before mixer_poll()
void save_write_settings(void);

void save_update_best_time(int levelId, uint16_t timeSeconds);
uint16_t save_get_best_time(int levelId);
void save_increment_level_deaths(int levelId);
uint16_t save_get_level_deaths(int levelId);

// Ranks: 0=none, 1=D ... 5=S
void save_update_best_rank(int levelId, char rankChar);
uint8_t save_get_best_rank(int levelId);
char save_rank_to_char(uint8_t rankValue);
uint8_t save_char_to_rank(char rankChar);
bool save_has_all_s_ranks(void);
int save_count_s_ranks(void);

// Bits for SaveFile.flags
#define SAVE_FLAG_CS2_WATCHED       0x01
#define SAVE_FLAG_TUTORIAL_TORSO    0x02
#define SAVE_FLAG_TUTORIAL_ARMS     0x04
#define SAVE_FLAG_TUTORIAL_FULLBODY 0x08
#define SAVE_FLAG_CS4_WATCHED       0x10

bool save_has_watched_cs2(void);
void save_mark_cs2_watched(void);
bool save_has_watched_cs4(void);
void save_mark_cs4_watched(void);

bool save_has_seen_tutorial_torso(void);
void save_mark_tutorial_torso_seen(void);
bool save_has_seen_tutorial_arms(void);
void save_mark_tutorial_arms_seen(void);
bool save_has_seen_tutorial_fullbody(void);
void save_mark_tutorial_fullbody_seen(void);

// Replay recording, RAM only

// 4 bytes per frame
typedef struct {
    int8_t stickX;
    int8_t stickY;
    uint16_t buttons;
} ReplayFrame;

typedef struct {
    uint32_t magic;
    uint8_t levelId;
    uint8_t saveSlot;
    uint16_t frameCount;
    uint16_t timeSeconds;
    uint16_t reserved;
    float startX;  // Player position when recording started
    float startY;
    float startZ;
} ReplayHeader;

// One buffer per level, allocated on demand
typedef struct {
    ReplayHeader header;
    ReplayFrame frames[REPLAY_MAX_FRAMES];
} ReplayData;

typedef struct {
    bool recording;
    bool playing;
    int currentFrame;
    int levelId;
    ReplayData* activeReplay;
} ReplayState;

extern ReplayData* g_levelReplays[SAVE_MAX_LEVELS];
extern ReplayState g_replayState;

void replay_init(void);
void replay_cleanup(void);
bool replay_start_recording(int levelId, float startX, float startY, float startZ);
void replay_stop_recording(bool saveReplay);
void replay_get_start_position(float* outX, float* outY, float* outZ);
void replay_record_frame(int8_t stickX, int8_t stickY, uint16_t buttons);
bool replay_start_playback(int levelId);
void replay_stop_playback(void);
bool replay_get_frame(int8_t* stickX, int8_t* stickY, uint16_t* buttons);
bool replay_is_recording(void);
bool replay_is_playing(void);
bool replay_has_data(int levelId);
int replay_count_available(void);
void replay_dump_as_code(int levelId);  // Prints the replay as C source for demo_data.h

#endif // SAVE_H
