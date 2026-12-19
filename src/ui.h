#ifndef UI_H
#define UI_H

#include <libdragon.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "constants.h"

// Dialogue boxes, option prompts, dialogue scripts and the level banner.

#define UI_ANIM_SPEED 0.12f

// Flush denormals to zero and mask FPU exceptions
static inline void ui_fpu_flush_denormals(void) {
    uint32_t fcr31;
    __asm__ volatile("cfc1 %0, $31" : "=r"(fcr31));
    fcr31 |= (1 << 24);     // FS: flush denormals
    fcr31 &= ~(0x1F << 7);  // exception enables
    fcr31 &= ~(0x3F << 2);  // cause bits
    fcr31 &= ~(1 << 17);    // unimplemented-op cause
    fcr31 &= ~(0x1F << 12); // sticky flags
    __asm__ volatile("ctc1 %0, $31" : : "r"(fcr31));
}

// Clamp tiny values to 0 so they never become denormals
static inline float ui_sanitize_float(float f) {
    if (f > -1e-30f && f < 1e-30f) return 0.0f;
    return f;
}

// Ease out with overshoot
static inline float ui_ease_out_back(float t) {
    ui_fpu_flush_denormals();
    const float c1 = 1.70158f;
    const float c3 = c1 + 1.0f;
    float result = 1.0f + c3 * powf(t - 1.0f, 3.0f) + c1 * powf(t - 1.0f, 2.0f);
    // Overshoots to ~1.07, clamp tiny values
    if (result < 0.001f) result = 0.0f;
    if (result > 1.5f) result = 1.5f;
    return result;
}

// Reverse for closing
static inline float ui_ease_in_back(float t) {
    ui_fpu_flush_denormals();
    const float c1 = 1.70158f;
    const float c3 = c1 + 1.0f;
    float result = c3 * t * t * t - c1 * t * t;
    // Undershoots to ~-0.07
    if (result < -0.5f) result = -0.5f;
    if (result > 1.001f) result = 1.0f;
    if (result > -0.001f && result < 0.001f) result = 0.0f;
    return result;
}

#define UI_MAX_DIALOGUE_LENGTH 256
#define UI_MAX_OPTIONS 8
#define UI_MAX_OPTION_LENGTH 32
#define UI_TYPEWRITER_SPEED 2
#define UI_BLINK_RATE 20
#define UI_MAX_QUEUE 16             // Max queued dialogue messages
#define UI_MAX_SCRIPT_NODES 32      // Max nodes in a dialogue script

// Read at runtime so other resolutions work
#define UI_SCREEN_WIDTH SCREEN_WIDTH
#define UI_SCREEN_HEIGHT SCREEN_HEIGHT

#define UI_COLOR_BG        RGBA32(0x05, 0x1A, 0x05, 0xE0)  // Terminal green
#define UI_COLOR_BORDER    RGBA32(0x80, 0x80, 0xA0, 0xFF)
#define UI_COLOR_TEXT      RGBA32(0xFF, 0xFF, 0xFF, 0xFF)
#define UI_COLOR_HIGHLIGHT RGBA32(0x40, 0x60, 0xA0, 0xFF)
#define UI_COLOR_SHADOW    RGBA32(0x00, 0x00, 0x00, 0x80)

#define UI_BORDER_SIZE 16

// 9-slice border sprites

typedef struct {
    sprite_t* topLeft;
    sprite_t* topCenter;
    sprite_t* topRight;
    sprite_t* leftCenter;
    sprite_t* rightCenter;
    sprite_t* bottomLeft;
    sprite_t* bottomCenter;
    sprite_t* bottomRight;
    bool loaded;
} UISprites;

// Storage lives in the .c file that defines UI_IMPLEMENTATION
#ifdef UI_IMPLEMENTATION
UISprites g_uiSprites = {0};
#else
extern UISprites g_uiSprites;
#endif

static inline void ui_load_sprites(void) {
    if (g_uiSprites.loaded) return;

    g_uiSprites.topLeft = sprite_load("rom:/UI_Top_Left.sprite");
    g_uiSprites.topCenter = sprite_load("rom:/UI_Top_Center.sprite");
    g_uiSprites.topRight = sprite_load("rom:/UI_Top_Right.sprite");
    g_uiSprites.leftCenter = sprite_load("rom:/UI_Left_Center.sprite");
    g_uiSprites.rightCenter = sprite_load("rom:/UI_Right_Center.sprite");
    g_uiSprites.bottomLeft = sprite_load("rom:/UI_Bottom_Left.sprite");
    g_uiSprites.bottomCenter = sprite_load("rom:/UI_Bottom_Center.sprite");
    g_uiSprites.bottomRight = sprite_load("rom:/UI_Bottom_Right.sprite");
    g_uiSprites.loaded = true;

    debugf("UI sprites loaded:\n");
    debugf("  topLeft=%p (%dx%d hsl=%d vsl=%d)\n",
           (void*)g_uiSprites.topLeft,
           g_uiSprites.topLeft ? g_uiSprites.topLeft->width : 0,
           g_uiSprites.topLeft ? g_uiSprites.topLeft->height : 0,
           g_uiSprites.topLeft ? g_uiSprites.topLeft->hslices : 0,
           g_uiSprites.topLeft ? g_uiSprites.topLeft->vslices : 0);
    debugf("  topCenter=%p topRight=%p\n",
           (void*)g_uiSprites.topCenter, (void*)g_uiSprites.topRight);
    debugf("  leftCenter=%p rightCenter=%p\n",
           (void*)g_uiSprites.leftCenter, (void*)g_uiSprites.rightCenter);
    debugf("  bottomLeft=%p bottomCenter=%p bottomRight=%p\n",
           (void*)g_uiSprites.bottomLeft, (void*)g_uiSprites.bottomCenter, (void*)g_uiSprites.bottomRight);
}

static inline void ui_free_sprites(void) {
    if (!g_uiSprites.loaded) return;

    if (g_uiSprites.topLeft) sprite_free(g_uiSprites.topLeft);
    if (g_uiSprites.topCenter) sprite_free(g_uiSprites.topCenter);
    if (g_uiSprites.topRight) sprite_free(g_uiSprites.topRight);
    if (g_uiSprites.leftCenter) sprite_free(g_uiSprites.leftCenter);
    if (g_uiSprites.rightCenter) sprite_free(g_uiSprites.rightCenter);
    if (g_uiSprites.bottomLeft) sprite_free(g_uiSprites.bottomLeft);
    if (g_uiSprites.bottomCenter) sprite_free(g_uiSprites.bottomCenter);
    if (g_uiSprites.bottomRight) sprite_free(g_uiSprites.bottomRight);

    memset(&g_uiSprites, 0, sizeof(UISprites));
}

// Key-click sounds (typewriter effect)
// Lazy-loaded: too many open wav64 files at once crashed audio. The play
// functions load on demand; call ui_free_key_sounds() when leaving a menu.

#define UI_KEY_SOUND_COUNT 5
#define UI_KEY_SOUND_CHANNEL_START 2
#define UI_KEY_SOUND_CHANNEL_COUNT 4  // Key clicks rotate over channels 2-5

typedef struct {
    wav64_t sounds[UI_KEY_SOUND_COUNT];
    wav64_t pressA;          // Played on open
    wav64_t pressAReversed;  // Played on close/confirm
    wav64_t hover;           // Moving between options
    int nextChannel;
    bool loaded;
    bool pressALoaded;
    bool hoverLoaded;
} UIKeySounds;

#ifdef UI_IMPLEMENTATION
UIKeySounds g_uiKeySounds = {0};
#else
extern UIKeySounds g_uiKeySounds;
#endif

static inline void ui_load_key_sounds(void) {
    if (g_uiKeySounds.loaded) return;

    wav64_open(&g_uiKeySounds.sounds[0], "rom:/N64SingleKey1.wav64");
    wav64_open(&g_uiKeySounds.sounds[1], "rom:/N64SingleKey2.wav64");
    wav64_open(&g_uiKeySounds.sounds[2], "rom:/N64SingleKey3.wav64");
    wav64_open(&g_uiKeySounds.sounds[3], "rom:/N64SingleKey4.wav64");
    wav64_open(&g_uiKeySounds.sounds[4], "rom:/N64SingleKey5.wav64");
    g_uiKeySounds.nextChannel = 0;
    g_uiKeySounds.loaded = true;

    // Forward plays on open, reversed on close/confirm
    wav64_open(&g_uiKeySounds.pressA, "rom:/N64_Press_A_5.wav64");
    wav64_open(&g_uiKeySounds.pressAReversed, "rom:/N64_Press_A_5_reversed.wav64");
    g_uiKeySounds.pressALoaded = true;

    wav64_open(&g_uiKeySounds.hover, "rom:/N64UIHover4.wav64");
    g_uiKeySounds.hoverLoaded = true;
}

static inline void ui_free_key_sounds(void) {
    if (!g_uiKeySounds.loaded) return;

    // Key clicks use 2-5, press A uses 6, hover uses 7
    for (int ch = 2; ch < 8; ch++) {
        mixer_ch_stop(ch);
    }
    rspq_wait();  // Let the RSP finish with the buffers first

    for (int i = 0; i < UI_KEY_SOUND_COUNT; i++) {
        wav64_close(&g_uiKeySounds.sounds[i]);
    }
    if (g_uiKeySounds.pressALoaded) {
        wav64_close(&g_uiKeySounds.pressA);
        wav64_close(&g_uiKeySounds.pressAReversed);
        g_uiKeySounds.pressALoaded = false;
    }
    if (g_uiKeySounds.hoverLoaded) {
        wav64_close(&g_uiKeySounds.hover);
        g_uiKeySounds.hoverLoaded = false;
    }
    g_uiKeySounds.loaded = false;
}

// Random key click, lazy-loads on first use
static inline void ui_play_key_sound(void) {
    if (!g_uiKeySounds.loaded) {
        ui_load_key_sounds();
    }

    int soundIdx = rand() % UI_KEY_SOUND_COUNT;
    int channel = UI_KEY_SOUND_CHANNEL_START + g_uiKeySounds.nextChannel;

    wav64_play(&g_uiKeySounds.sounds[soundIdx], channel);

    g_uiKeySounds.nextChannel = (g_uiKeySounds.nextChannel + 1) % UI_KEY_SOUND_CHANNEL_COUNT;
}

static inline void ui_play_press_a_sound(void) {
    if (!g_uiKeySounds.pressALoaded) {
        ui_load_key_sounds();
    }

    wav64_play(&g_uiKeySounds.pressAReversed, 6);  // Reversed for close/confirm
}

static inline void ui_play_ui_open_sound(void) {
    if (!g_uiKeySounds.pressALoaded) {
        ui_load_key_sounds();
    }

    wav64_play(&g_uiKeySounds.pressA, 6);  // Forward for open
}

static inline void ui_play_hover_sound(void) {
    if (!g_uiKeySounds.hoverLoaded) {
        ui_load_key_sounds();
    }

    wav64_play(&g_uiKeySounds.hover, 7);
}

// Dialogue box

typedef enum {
    UI_ANIM_NONE,
    UI_ANIM_OPENING,
    UI_ANIM_IDLE,
    UI_ANIM_CLOSING,
} UIAnimState;

typedef void (*UISoundCallback)(void);

typedef struct {
    char text[UI_MAX_DIALOGUE_LENGTH];
    char speaker[32];
} DialogueQueueEntry;

typedef struct {
    char text[UI_MAX_DIALOGUE_LENGTH];
    char speaker[32];

    bool active;
    int charIndex;                  // Typewriter position
    int textLength;
    bool complete;                  // All text revealed
    int blinkTimer;                 // For the "press A" indicator

    int x, y;
    int width, height;
    int padding;
    int lineHeight;

    bool useTypewriter;
    int typewriterSpeed;

    UIAnimState animState;
    float animTime;                 // 0..1
    float scale;                    // Can overshoot past 1

    UISoundCallback onOpenSound;
    UISoundCallback onCloseSound;

    DialogueQueueEntry queue[UI_MAX_QUEUE];
    int queueHead;                  // Write slot
    int queueTail;                  // Read slot
    int queueCount;
} DialogueBox;

static inline void dialogue_init(DialogueBox* dlg) {
    memset(dlg, 0, sizeof(DialogueBox));
    dlg->x = 20;
    dlg->y = UI_SCREEN_HEIGHT - 80;
    dlg->width = UI_SCREEN_WIDTH - 40;
    dlg->height = 70;
    dlg->padding = 10;
    dlg->lineHeight = 12;
    dlg->useTypewriter = true;
    dlg->typewriterSpeed = UI_TYPEWRITER_SPEED;
    dlg->animState = UI_ANIM_NONE;
    dlg->animTime = 0.0f;
    dlg->scale = 1.0f;
}

static inline void dialogue_set_sounds(DialogueBox* dlg, UISoundCallback onOpen, UISoundCallback onClose) {
    dlg->onOpenSound = onOpen;
    dlg->onCloseSound = onClose;
}

static inline void dialogue_show(DialogueBox* dlg, const char* text, const char* speaker) {
    // Wait for the close animation to finish
    if (dlg->animState == UI_ANIM_CLOSING) {
        return;
    }

    // Fresh open vs. advancing to the next queued message
    bool freshOpen = !dlg->active;

    strncpy(dlg->text, text, UI_MAX_DIALOGUE_LENGTH - 1);
    dlg->text[UI_MAX_DIALOGUE_LENGTH - 1] = '\0';
    dlg->textLength = strlen(dlg->text);

    if (speaker) {
        strncpy(dlg->speaker, speaker, 31);
        dlg->speaker[31] = '\0';
    } else {
        dlg->speaker[0] = '\0';
    }

    dlg->active = true;
    dlg->charIndex = dlg->useTypewriter ? 0 : dlg->textLength;
    dlg->complete = !dlg->useTypewriter;
    dlg->blinkTimer = 0;

    dlg->animState = UI_ANIM_OPENING;
    dlg->animTime = 0.0f;
    dlg->scale = 0.0f;

    // Only play the open sound on a fresh open
    if (freshOpen) {
        ui_play_ui_open_sound();
    }
    if (dlg->onOpenSound) dlg->onOpenSound();
}

static inline void dialogue_show_text(DialogueBox* dlg, const char* text) {
    dialogue_show(dlg, text, NULL);
}

// Starts the close animation
static inline void dialogue_close(DialogueBox* dlg) {
    if (dlg->animState == UI_ANIM_CLOSING || !dlg->active) return;

    dlg->animState = UI_ANIM_CLOSING;
    dlg->animTime = 0.0f;
    dlg->scale = 1.0f;

    if (dlg->onCloseSound) dlg->onCloseSound();
}

static inline bool dialogue_is_active(DialogueBox* dlg) {
    return dlg->active;
}

static inline bool dialogue_is_complete(DialogueBox* dlg) {
    return dlg->complete;
}

static inline bool dialogue_has_queued(DialogueBox* dlg) {
    return dlg->queueCount > 0;
}

// Queue a message without showing it
static inline void dialogue_queue_add(DialogueBox* dlg, const char* text, const char* speaker) {
    if (dlg->queueCount >= UI_MAX_QUEUE) return;

    DialogueQueueEntry* entry = &dlg->queue[dlg->queueHead];

    int textLen = strlen(text);
    for (int i = 0; i < textLen && i < UI_MAX_DIALOGUE_LENGTH - 1; i++) {
        entry->text[i] = text[i];
    }
    entry->text[textLen < UI_MAX_DIALOGUE_LENGTH ? textLen : UI_MAX_DIALOGUE_LENGTH - 1] = '\0';

    if (speaker) {
        int speakerLen = strlen(speaker);
        for (int i = 0; i < speakerLen && i < 31; i++) {
            entry->speaker[i] = speaker[i];
        }
        entry->speaker[speakerLen < 31 ? speakerLen : 31] = '\0';
    } else {
        entry->speaker[0] = '\0';
    }

    dlg->queueHead = (dlg->queueHead + 1) % UI_MAX_QUEUE;
    dlg->queueCount++;
}

// Show the next queued message (also called on dismiss)
static inline bool dialogue_queue_next(DialogueBox* dlg) {
    if (dlg->queueCount <= 0) return false;

    DialogueQueueEntry* entry = &dlg->queue[dlg->queueTail];
    dialogue_show(dlg, entry->text, entry->speaker[0] ? entry->speaker : NULL);

    dlg->queueTail = (dlg->queueTail + 1) % UI_MAX_QUEUE;
    dlg->queueCount--;
    return true;
}

static inline void dialogue_queue_clear(DialogueBox* dlg) {
    dlg->queueHead = 0;
    dlg->queueTail = 0;
    dlg->queueCount = 0;
}

static inline void dialogue_queue_start(DialogueBox* dlg) {
    dialogue_queue_next(dlg);
}

// Returns true if the dialogue consumed input
static inline bool dialogue_update(DialogueBox* dlg, joypad_port_t port) {
    if (!dlg->active) return false;

    if (dlg->animState == UI_ANIM_OPENING) {
        dlg->animTime += UI_ANIM_SPEED;
        if (dlg->animTime >= 1.0f) {
            dlg->animTime = 1.0f;
            dlg->animState = UI_ANIM_IDLE;
        }
        dlg->scale = ui_ease_out_back(dlg->animTime);
    } else if (dlg->animState == UI_ANIM_CLOSING) {
        dlg->animTime += UI_ANIM_SPEED * 1.5f;
        if (dlg->animTime >= 1.0f) {
            dlg->animTime = 1.0f;
            dlg->animState = UI_ANIM_NONE;
            dlg->active = false;
            return false;
        }
        dlg->scale = 1.0f - ui_ease_in_back(dlg->animTime);
        if (dlg->scale < 0.0f) dlg->scale = 0.0f;
    }

    if (dlg->animState != UI_ANIM_IDLE) {
        return true;
    }

    if (!dlg->complete) {
        int oldCharIndex = dlg->charIndex;
        dlg->charIndex += dlg->typewriterSpeed;
        if (dlg->charIndex >= dlg->textLength) {
            dlg->charIndex = dlg->textLength;
            dlg->complete = true;
        }
        // Key click every 3 chars
        if (dlg->charIndex > oldCharIndex && (dlg->charIndex / 3) != (oldCharIndex / 3)) {
            ui_play_key_sound();
        }
    }

    dlg->blinkTimer++;
    if (dlg->blinkTimer >= UI_BLINK_RATE * 2) {
        dlg->blinkTimer = 0;
    }

    joypad_buttons_t pressed = joypad_get_buttons_pressed(port);

    if (pressed.a) {
        ui_play_press_a_sound();
        if (!dlg->complete) {
            // Skip to the end of the text
            dlg->charIndex = dlg->textLength;
            dlg->complete = true;
        } else {
            // Next queued message, or close
            if (!dialogue_queue_next(dlg)) {
                dialogue_close(dlg);
            }
        }
        return true;
    }

    return true;
}

// Sprite pointers as first loaded, to catch heap corruption overwriting them
static sprite_t* g_uiSpriteInitPtrs[8] = {NULL};
static bool g_uiSpritePtrsCached = false;

static inline void ui_cache_sprite_ptrs(void) {
    if (g_uiSpritePtrsCached) return;
    g_uiSpriteInitPtrs[0] = g_uiSprites.topLeft;
    g_uiSpriteInitPtrs[1] = g_uiSprites.topCenter;
    g_uiSpriteInitPtrs[2] = g_uiSprites.topRight;
    g_uiSpriteInitPtrs[3] = g_uiSprites.leftCenter;
    g_uiSpriteInitPtrs[4] = g_uiSprites.rightCenter;
    g_uiSpriteInitPtrs[5] = g_uiSprites.bottomLeft;
    g_uiSpriteInitPtrs[6] = g_uiSprites.bottomCenter;
    g_uiSpriteInitPtrs[7] = g_uiSprites.bottomRight;
    g_uiSpritePtrsCached = true;
}

// Sanity check a sprite header; NULL is fine (just not drawn)
static inline bool ui_validate_sprite(sprite_t* sp, const char* name) {
    if (!sp) return true;

    if (sp->width == 0 || sp->height == 0 || sp->width > 256 || sp->height > 256) {
        debugf("ERROR: UI sprite '%s' corrupted! ptr=%p w=%d h=%d\n",
               name, (void*)sp, sp->width, sp->height);
        return false;
    }

    // Our border sprites are 16x16, single slice
    if (sp->hslices == 0 || sp->vslices == 0 || sp->hslices > 16 || sp->vslices > 16) {
        debugf("ERROR: UI sprite '%s' slices corrupted! hsl=%d vsl=%d\n",
               name, sp->hslices, sp->vslices);
        return false;
    }

    return true;
}

// Hex dump of a sprite header
static inline void ui_dump_sprite(sprite_t* sp, const char* name) {
    if (!sp) return;
    uint32_t* raw = (uint32_t*)sp;
    debugf("Sprite '%s' at %p:\n", name, (void*)sp);
    debugf("  [0-3]: %08lx %08lx %08lx %08lx\n", raw[0], raw[1], raw[2], raw[3]);
    debugf("  [4-7]: %08lx %08lx %08lx %08lx\n", raw[4], raw[5], raw[6], raw[7]);
    debugf("  width=%d height=%d hsl=%d vsl=%d flags=%d format=%d\n",
           sp->width, sp->height, sp->hslices, sp->vslices, sp->flags, sprite_get_format(sp));
}

// Box with a 9-slice sprite border
static inline void ui_draw_box(int x, int y, int w, int h, color_t bg, color_t border) {
    (void)border;

    // Old crash-isolation switch, left off
    #if 0
    (void)x; (void)y; (void)w; (void)h; (void)bg;
    return;
    #endif

    rdpq_sync_pipe();

    // Inset so the fill doesn't poke past the rounded corners
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(bg);
    rdpq_fill_rectangle(x + 2, y + 2, x + w - 4, y + h - 4);

    // No sprites loaded, plain border
    if (!g_uiSprites.loaded) {
        rdpq_set_prim_color(RGBA32(0x80, 0x80, 0xA0, 0xFF));
        rdpq_fill_rectangle(x, y, x + w, y + 2);
        rdpq_fill_rectangle(x, y + h - 2, x + w, y + h);
        rdpq_fill_rectangle(x, y, x + 2, y + h);
        rdpq_fill_rectangle(x + w - 2, y, x + w, y + h);
        return;
    }

    ui_cache_sprite_ptrs();

    static bool firstDraw = true;
    if (firstDraw) {
        debugf("=== FIRST UI DRAW - Sprite dump ===\n");
        ui_dump_sprite(g_uiSprites.topLeft, "topLeft");
        if (g_uiSprites.topLeft != g_uiSpriteInitPtrs[0]) {
            debugf("WARNING: topLeft pointer changed! was=%p now=%p\n",
                   (void*)g_uiSpriteInitPtrs[0], (void*)g_uiSprites.topLeft);
        }
        firstDraw = false;
    }

    // Validate all of them before drawing any
    bool anyCorrupted = false;
    if (!ui_validate_sprite(g_uiSprites.topLeft, "topLeft")) anyCorrupted = true;
    if (!ui_validate_sprite(g_uiSprites.topRight, "topRight")) anyCorrupted = true;
    if (!ui_validate_sprite(g_uiSprites.bottomLeft, "bottomLeft")) anyCorrupted = true;
    if (!ui_validate_sprite(g_uiSprites.bottomRight, "bottomRight")) anyCorrupted = true;
    if (!ui_validate_sprite(g_uiSprites.topCenter, "topCenter")) anyCorrupted = true;
    if (!ui_validate_sprite(g_uiSprites.bottomCenter, "bottomCenter")) anyCorrupted = true;
    if (!ui_validate_sprite(g_uiSprites.leftCenter, "leftCenter")) anyCorrupted = true;
    if (!ui_validate_sprite(g_uiSprites.rightCenter, "rightCenter")) anyCorrupted = true;

    if (anyCorrupted) {
        debugf("ERROR: UI sprites corrupted, aborting draw\n");
        debugf("  topLeft=%p topRight=%p\n", (void*)g_uiSprites.topLeft, (void*)g_uiSprites.topRight);
        debugf("  bottomLeft=%p bottomRight=%p\n", (void*)g_uiSprites.bottomLeft, (void*)g_uiSprites.bottomRight);
        return;
    }

    rdpq_sync_pipe();
    rdpq_set_mode_standard();
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

    // Corners, except bottom-right which goes last
    if (g_uiSprites.topLeft) rdpq_sprite_blit(g_uiSprites.topLeft, x, y, NULL);
    if (g_uiSprites.topRight) rdpq_sprite_blit(g_uiSprites.topRight, x + w - UI_BORDER_SIZE, y, NULL);
    if (g_uiSprites.bottomLeft) rdpq_sprite_blit(g_uiSprites.bottomLeft, x, y + h - UI_BORDER_SIZE, NULL);

    if (g_uiSprites.topCenter) {
        for (int tx = x + UI_BORDER_SIZE; tx < x + w - UI_BORDER_SIZE; tx += UI_BORDER_SIZE) {
            rdpq_sprite_blit(g_uiSprites.topCenter, tx, y, NULL);
        }
    }

    if (g_uiSprites.bottomCenter) {
        for (int tx = x + UI_BORDER_SIZE; tx < x + w - UI_BORDER_SIZE; tx += UI_BORDER_SIZE) {
            rdpq_sprite_blit(g_uiSprites.bottomCenter, tx, y + h - UI_BORDER_SIZE, NULL);
        }
    }

    if (g_uiSprites.leftCenter) {
        for (int ty = y + UI_BORDER_SIZE; ty < y + h - UI_BORDER_SIZE; ty += UI_BORDER_SIZE) {
            rdpq_sprite_blit(g_uiSprites.leftCenter, x, ty, NULL);
        }
    }

    if (g_uiSprites.rightCenter) {
        for (int ty = y + UI_BORDER_SIZE; ty < y + h - UI_BORDER_SIZE; ty += UI_BORDER_SIZE) {
            rdpq_sprite_blit(g_uiSprites.rightCenter, x + w - UI_BORDER_SIZE, ty, NULL);
        }
    }

    // Bottom-right last so it covers overlapping edge tiles
    if (g_uiSprites.bottomRight) rdpq_sprite_blit(g_uiSprites.bottomRight, x + w - UI_BORDER_SIZE, y + h - UI_BORDER_SIZE, NULL);
}

// Basic word wrap, returns lines drawn
static inline int ui_draw_text_wrapped(const char* text, int maxChars, int x, int y, int maxWidth, int lineHeight) {
    char buffer[UI_MAX_DIALOGUE_LENGTH];
    int textLen = (int)strlen(text);
    int len = maxChars < textLen ? maxChars : textLen;

    for (int i = 0; i < len && i < UI_MAX_DIALOGUE_LENGTH - 1; i++) {
        buffer[i] = text[i];
    }
    buffer[len] = '\0';

    // Debug font is ~8 px per char
    int charsPerLine = maxWidth / 8;
    if (charsPerLine < 1) charsPerLine = 1;

    int line = 0;
    int pos = 0;
    char lineBuffer[128];

    while (pos < len) {
        int lineLen = 0;
        int lastSpace = -1;

        while (pos + lineLen < len && lineLen < charsPerLine) {
            if (buffer[pos + lineLen] == ' ') {
                lastSpace = lineLen;
            }
            if (buffer[pos + lineLen] == '\n') {
                break;
            }
            lineLen++;
        }

        // Break at a space if we can
        if (pos + lineLen < len && buffer[pos + lineLen] != '\n' && lastSpace > 0) {
            lineLen = lastSpace;
        }

        strncpy(lineBuffer, buffer + pos, lineLen);
        lineBuffer[lineLen] = '\0';

        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, x, y + line * lineHeight, "%s", lineBuffer);

        pos += lineLen;
        if (pos < len && (buffer[pos] == ' ' || buffer[pos] == '\n')) {
            pos++;
        }
        line++;
    }

    return line;
}

static inline void dialogue_draw(DialogueBox* dlg) {
    if (!dlg->active) return;
    if (dlg->scale <= 0.01f) return;

    float scale = ui_sanitize_float(dlg->scale);

    // Scale from the center
    int scaledW = (int)(dlg->width * scale);
    int scaledH = (int)(dlg->height * scale);
    int centerX = dlg->x + dlg->width / 2;
    int centerY = dlg->y + dlg->height / 2;
    int drawX = centerX - scaledW / 2;
    int drawY = centerY - scaledH / 2;

    int speakerBoxHeight = (int)(48 * scale);
    int speakerBoxWidth = 120;
    int speakerGap = (int)(4 * scale);

    if (dlg->speaker[0] != '\0') {
        // ~8 px per char plus a bit of padding
        int nameLen = strlen(dlg->speaker);
        speakerBoxWidth = (int)(((nameLen * 8) + UI_BORDER_SIZE * 2) * scale);
        int minWidth = (int)(64 * scale);
        if (speakerBoxWidth < minWidth) speakerBoxWidth = minWidth;

        int speakerBoxX = drawX;
        int speakerBoxY = drawY - speakerBoxHeight - speakerGap;

        ui_draw_box(speakerBoxX, speakerBoxY, speakerBoxWidth, speakerBoxHeight, UI_COLOR_BG, UI_COLOR_BORDER);

        // Too small to read, skip the text
        if (scale >= 0.5f) {
            rdpq_sync_pipe();
            rdpq_set_mode_standard();
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_set_prim_color(UI_COLOR_TEXT);

            int scaledBorder = (int)(UI_BORDER_SIZE * scale);
            int textAreaX = speakerBoxX + scaledBorder;
            int textAreaW = speakerBoxWidth - scaledBorder * 2;
            int nameX = textAreaX + (textAreaW - nameLen * 8) / 2;
            int nameY = speakerBoxY + (speakerBoxHeight / 2) + 2;
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, nameX, nameY, "%s", dlg->speaker);
        }
    }

    ui_draw_box(drawX, drawY, scaledW, scaledH, UI_COLOR_BG, UI_COLOR_BORDER);

    // Too small to read, skip the text
    if (scale < 0.5f) return;

    int scaledPadding = (int)(dlg->padding * scale);
    int textX = drawX + scaledPadding + (int)(9 * scale);
    int textY = drawY + scaledPadding + (int)(13 * scale);
    int textWidth = scaledW - scaledPadding * 2 - (int)(4 * scale);

    rdpq_set_prim_color(UI_COLOR_TEXT);
    ui_draw_text_wrapped(dlg->text, dlg->charIndex, textX, textY, textWidth, dlg->lineHeight);

    // "press A" indicator, drawn with the button font
    if (dlg->complete && dlg->blinkTimer < UI_BLINK_RATE) {
        int indicatorX = drawX + scaledW - (int)(27 * scale);
        int indicatorY = drawY + scaledH - (int)(18 * scale);
        rdpq_text_printf(NULL, 2, indicatorX, indicatorY, "a");  // 'a' = A button icon
    }
}

// Option prompt

typedef void (*OptionCallback)(int selectedIndex);

typedef struct {
    char title[64];
    char options[UI_MAX_OPTIONS][UI_MAX_OPTION_LENGTH];
    int optionCount;

    bool active;
    int selectedIndex;
    int blinkTimer;

    int x, y;
    int width, height;
    int padding;
    int itemSpacing;
    bool centered;

    UIAnimState animState;
    float animTime;                 // 0..1
    float scale;                    // Can overshoot past 1

    UISoundCallback onOpenSound;
    UISoundCallback onCloseSound;
    UISoundCallback onSelectSound;
    UISoundCallback onMoveSound;

    OptionCallback onSelect;
    OptionCallback onCancel;        // B pressed (optional)

    // Called with (selectedIndex * 100) + (right ? 1 : 0), see option_decode_leftright()
    OptionCallback onLeftRight;

    bool stayOpenOnSelect;          // A calls onSelect without closing
    bool suppressSelectSound;       // Don't play the default select sound on A

    // Run after the close animation finishes
    OptionCallback pendingCallback;
    int pendingSelection;

    bool stickHeldUp;
    bool stickHeldDown;
    bool stickHeldLeft;
    bool stickHeldRight;
} OptionPrompt;

// Returns the index and sets direction to -1 (left) or +1 (right)
static inline int option_decode_leftright(int value, int* direction) {
    int index = value / 100;
    *direction = (value % 100) ? 1 : -1;
    return index;
}

static inline void option_init(OptionPrompt* opt) {
    memset(opt, 0, sizeof(OptionPrompt));
    opt->x = 80;
    opt->y = 80;
    opt->width = 160;
    opt->padding = 15;
    opt->itemSpacing = 20;
    opt->centered = true;
    opt->animState = UI_ANIM_NONE;
    opt->animTime = 0.0f;
    opt->scale = 1.0f;
    opt->onMoveSound = ui_play_hover_sound;
}

static inline void option_set_sounds(OptionPrompt* opt,
    UISoundCallback onOpen, UISoundCallback onClose,
    UISoundCallback onSelect, UISoundCallback onMove) {
    opt->onOpenSound = onOpen;
    opt->onCloseSound = onClose;
    opt->onSelectSound = onSelect;
    opt->onMoveSound = onMove;
}

// Starts a new menu: clears options and the left/right callback
static inline void option_set_title(OptionPrompt* opt, const char* title) {
    // Reset anim state so stale (denormal) values don't carry over
    opt->animState = UI_ANIM_NONE;
    opt->animTime = 0.0f;
    opt->scale = 1.0f;

    int titleLen = strlen(title);
    for (int i = 0; i < titleLen && i < 63; i++) {
        opt->title[i] = title[i];
    }
    opt->title[titleLen < 63 ? titleLen : 63] = '\0';
    opt->optionCount = 0;
    opt->onLeftRight = NULL;
}

static inline void option_add(OptionPrompt* opt, const char* label) {
    if (opt->optionCount >= UI_MAX_OPTIONS) return;
    int labelLen = strlen(label);
    for (int i = 0; i < labelLen && i < UI_MAX_OPTION_LENGTH - 1; i++) {
        opt->options[opt->optionCount][i] = label[i];
    }
    opt->options[opt->optionCount][labelLen < UI_MAX_OPTION_LENGTH - 1 ? labelLen : UI_MAX_OPTION_LENGTH - 1] = '\0';
    opt->optionCount++;
}

// Call before option_show
static inline void option_set_leftright(OptionPrompt* opt, OptionCallback onLeftRight) {
    opt->onLeftRight = onLeftRight;
}

static inline void option_show(OptionPrompt* opt, OptionCallback onSelect, OptionCallback onCancel) {
    // Wait for the close animation to finish
    if (opt->animState == UI_ANIM_CLOSING) {
        return;
    }

    opt->active = true;
    opt->selectedIndex = 0;
    opt->blinkTimer = 0;
    opt->onSelect = onSelect;
    opt->onCancel = onCancel;
    opt->pendingCallback = NULL;
    // onLeftRight is kept from option_set_leftright()

    opt->animState = UI_ANIM_OPENING;
    opt->animTime = 0.0f;
    opt->scale = 0.0f;

    ui_play_ui_open_sound();
    if (opt->onOpenSound) opt->onOpenSound();

    int titleHeight = opt->title[0] ? 25 : 0;
    opt->height = opt->padding * 2 + titleHeight + opt->optionCount * opt->itemSpacing;

    if (opt->centered) {
        opt->x = (UI_SCREEN_WIDTH - opt->width) / 2;
        opt->y = (UI_SCREEN_HEIGHT - opt->height) / 2;
    }
}

// Starts the close animation
static inline void option_close(OptionPrompt* opt) {
    opt->animState = UI_ANIM_CLOSING;
    opt->animTime = 0.0f;
    opt->scale = 1.0f;
    if (opt->onCloseSound) opt->onCloseSound();
}

// Stays true until the close animation finishes
static inline bool option_is_active(OptionPrompt* opt) {
    return opt->active;
}

static inline int option_get_selected(OptionPrompt* opt) {
    return opt->selectedIndex;
}

// Returns true if the prompt consumed input
static inline bool option_update(OptionPrompt* opt, joypad_port_t port) {
    if (!opt->active) return false;

    opt->blinkTimer++;
    if (opt->blinkTimer >= UI_BLINK_RATE * 2) {
        opt->blinkTimer = 0;
    }

    if (opt->animState == UI_ANIM_OPENING) {
        opt->animTime += UI_ANIM_SPEED;
        if (opt->animTime >= 1.0f) {
            opt->animTime = 1.0f;
            opt->animState = UI_ANIM_IDLE;
        }
        opt->scale = ui_ease_out_back(opt->animTime);
    } else if (opt->animState == UI_ANIM_CLOSING) {
        opt->animTime += UI_ANIM_SPEED * 1.5f;
        if (opt->animTime >= 1.0f) {
            opt->animTime = 1.0f;
            opt->animState = UI_ANIM_NONE;
            opt->active = false;
            if (opt->pendingCallback) {
                OptionCallback cb = opt->pendingCallback;
                int sel = opt->pendingSelection;
                opt->pendingCallback = NULL;
                cb(sel);
            }
            return false;
        }
        opt->scale = 1.0f - ui_ease_in_back(opt->animTime);
        if (opt->scale < 0.0f) opt->scale = 0.0f;
    }

    if (opt->animState != UI_ANIM_IDLE) {
        return true;
    }

    joypad_buttons_t pressed = joypad_get_buttons_pressed(port);
    joypad_inputs_t inputs = joypad_get_inputs(port);

    bool stickUp = inputs.stick_y > 50;
    bool stickDown = inputs.stick_y < -50;
    bool stickLeft = inputs.stick_x < -50;
    bool stickRight = inputs.stick_x > 50;

    if (pressed.d_up || (stickUp && !opt->stickHeldUp)) {
        opt->selectedIndex--;
        if (opt->selectedIndex < 0) {
            opt->selectedIndex = opt->optionCount - 1;
        }
        if (opt->onMoveSound) opt->onMoveSound();
    }
    opt->stickHeldUp = stickUp;

    if (pressed.d_down || (stickDown && !opt->stickHeldDown)) {
        opt->selectedIndex++;
        if (opt->selectedIndex >= opt->optionCount) {
            opt->selectedIndex = 0;
        }
        if (opt->onMoveSound) opt->onMoveSound();
    }
    opt->stickHeldDown = stickDown;

    if (opt->onLeftRight) {
        if (pressed.d_left || (stickLeft && !opt->stickHeldLeft)) {
            int encoded = opt->selectedIndex * 100 + 0;
            opt->onLeftRight(encoded);
            if (opt->onMoveSound) opt->onMoveSound();
        }
        opt->stickHeldLeft = stickLeft;

        if (pressed.d_right || (stickRight && !opt->stickHeldRight)) {
            int encoded = opt->selectedIndex * 100 + 1;
            opt->onLeftRight(encoded);
            if (opt->onMoveSound) opt->onMoveSound();
        }
        opt->stickHeldRight = stickRight;
    }

    // A only, Start opens/closes the menus
    if (pressed.a) {
        if (!opt->suppressSelectSound) {
            ui_play_press_a_sound();
            if (opt->onSelectSound) opt->onSelectSound();
        }

        if (opt->stayOpenOnSelect) {
            if (opt->onSelect) {
                opt->onSelect(opt->selectedIndex);
            }
        } else {
            opt->pendingCallback = opt->onSelect;
            opt->pendingSelection = opt->selectedIndex;
            option_close(opt);
        }
        return true;
    }

    if (pressed.b) {
        ui_play_press_a_sound();
        if (opt->onSelectSound) opt->onSelectSound();
        opt->pendingCallback = opt->onCancel;
        opt->pendingSelection = opt->selectedIndex;
        option_close(opt);
        return true;
    }

    return true;
}

static inline void option_draw(OptionPrompt* opt) {
    if (!opt->active) return;
    if (opt->scale <= 0.01f) return;

    static bool firstOptionDraw = true;
    if (firstOptionDraw) {
        debugf("First option_draw: active=%d w=%d h=%d x=%d y=%d scale=%.2f cnt=%d\n",
               opt->active, opt->width, opt->height, opt->x, opt->y, opt->scale, opt->optionCount);
        firstOptionDraw = false;
    }

    // Catch garbage values (seen when the struct wasn't initialized) instead of crashing
    if (opt->width <= 0 || opt->width > 1000 ||
        opt->height < 0 || opt->height > 1000 ||
        opt->scale < 0.0f || opt->scale > 10.0f ||
        opt->optionCount < 0 || opt->optionCount > 20) {
        debugf("ERROR: OptionPrompt has garbage values!\n");
        debugf("  active=%d width=%d height=%d x=%d y=%d scale=%.2f\n",
               opt->active, opt->width, opt->height, opt->x, opt->y, opt->scale);
        debugf("  optionCount=%d padding=%d itemSpacing=%d\n",
               opt->optionCount, opt->padding, opt->itemSpacing);
        opt->active = false;
        return;
    }

    // Scale from the center
    float scale = ui_sanitize_float(opt->scale);
    int scaledW = (int)(opt->width * scale);
    int scaledH = (int)(opt->height * scale);
    int centerX = opt->x + opt->width / 2;
    int centerY = opt->y + opt->height / 2;
    int drawX = centerX - scaledW / 2;
    int drawY = centerY - scaledH / 2;

    ui_draw_box(drawX, drawY, scaledW, scaledH, UI_COLOR_BG, UI_COLOR_BORDER);

    // Too small to read, skip the text
    if (scale < 0.5f) return;

    // Keep positions on screen, libdragon text rendering overflows otherwise
    if (drawX < -500 || drawX > 500 || drawY < -500 || drawY > 500 ||
        scaledW < 0 || scaledW > 500 || scaledH < 0 || scaledH > 500) {
        debugf("ERROR: option_draw bad positions: drawX=%d drawY=%d scaledW=%d scaledH=%d\n",
               drawX, drawY, scaledW, scaledH);
        return;
    }

    int textY = drawY + (int)(opt->padding * scale) + (int)(10 * scale);

    // Nudge right so the text looks centered
    int centerOffset = 12;

    if (opt->title[0] != '\0') {
        rdpq_set_prim_color(UI_COLOR_TEXT);
        int titleLen = strlen(opt->title);
        int titleX = drawX + (scaledW - titleLen * 8) / 2 + centerOffset;
        if (titleX < -100) titleX = -100;
        if (titleX > 400) titleX = 400;
        if (textY < -100) textY = -100;
        if (textY > 300) textY = 300;
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, titleX, textY, "%s", opt->title);
        textY += (int)(25 * scale);
    }

    int scaledSpacing = (int)(opt->itemSpacing * scale);
    for (int i = 0; i < opt->optionCount; i++) {
        int itemY = textY + i * scaledSpacing;

        if (i == opt->selectedIndex) {
            rdpq_set_prim_color(UI_COLOR_HIGHLIGHT);
            rdpq_fill_rectangle(drawX + 4, itemY - 2,
                               drawX + scaledW - 4, itemY + 12);
        }

        rdpq_set_prim_color(UI_COLOR_TEXT);
        const char* prefix = (i == opt->selectedIndex) ? "> " : "  ";
        int optLen = strlen(prefix) + strlen(opt->options[i]);
        int optX = drawX + (scaledW - optLen * 8) / 2 + centerOffset;
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, optX, itemY, "%s%s", prefix, opt->options[i]);
    }
}

// Dialogue scripts: dialogue/option nodes with branching

typedef struct DialogueScript DialogueScript;
typedef struct DialogueScriptNode DialogueScriptNode;

typedef enum {
    SCRIPT_NODE_DIALOGUE,
    SCRIPT_NODE_OPTIONS,
    SCRIPT_NODE_END,
} ScriptNodeType;

typedef struct {
    char label[UI_MAX_OPTION_LENGTH];
    int nextNode;               // -1 = end
} ScriptOption;

struct DialogueScriptNode {
    ScriptNodeType type;

    char text[UI_MAX_DIALOGUE_LENGTH];
    char speaker[32];
    int nextNode;               // -1 = end

    char optionTitle[64];
    ScriptOption options[UI_MAX_OPTIONS];
    int optionCount;
};

struct DialogueScript {
    DialogueScriptNode nodes[UI_MAX_SCRIPT_NODES];
    int nodeCount;
    int currentNode;
    bool active;
    bool waitingForOption;
    int triggerId;
};

static inline void script_init(DialogueScript* script) {
    memset(script, 0, sizeof(DialogueScript));
    script->currentNode = -1;
}

// Returns the node index
static inline int script_add_dialogue(DialogueScript* script, const char* text, const char* speaker, int nextNode) {
    if (script->nodeCount >= UI_MAX_SCRIPT_NODES) return -1;

    int idx = script->nodeCount++;
    DialogueScriptNode* node = &script->nodes[idx];
    node->type = SCRIPT_NODE_DIALOGUE;
    node->nextNode = nextNode;

    int textLen = strlen(text);
    for (int i = 0; i < textLen && i < UI_MAX_DIALOGUE_LENGTH - 1; i++) {
        node->text[i] = text[i];
    }
    node->text[textLen < UI_MAX_DIALOGUE_LENGTH ? textLen : UI_MAX_DIALOGUE_LENGTH - 1] = '\0';

    if (speaker) {
        int speakerLen = strlen(speaker);
        for (int i = 0; i < speakerLen && i < 31; i++) {
            node->speaker[i] = speaker[i];
        }
        node->speaker[speakerLen < 31 ? speakerLen : 31] = '\0';
    } else {
        node->speaker[0] = '\0';
    }

    return idx;
}

// Returns the node index
static inline int script_add_options(DialogueScript* script, const char* title) {
    if (script->nodeCount >= UI_MAX_SCRIPT_NODES) return -1;

    int idx = script->nodeCount++;
    DialogueScriptNode* node = &script->nodes[idx];
    node->type = SCRIPT_NODE_OPTIONS;
    node->optionCount = 0;

    if (title) {
        int titleLen = strlen(title);
        for (int i = 0; i < titleLen && i < 63; i++) {
            node->optionTitle[i] = title[i];
        }
        node->optionTitle[titleLen < 63 ? titleLen : 63] = '\0';
    } else {
        node->optionTitle[0] = '\0';
    }

    return idx;
}

static inline void script_node_add_option(DialogueScript* script, int nodeIdx, const char* label, int nextNode) {
    if (nodeIdx < 0 || nodeIdx >= script->nodeCount) return;
    DialogueScriptNode* node = &script->nodes[nodeIdx];
    if (node->type != SCRIPT_NODE_OPTIONS) return;
    if (node->optionCount >= UI_MAX_OPTIONS) return;

    ScriptOption* opt = &node->options[node->optionCount++];
    int labelLen = strlen(label);
    for (int i = 0; i < labelLen && i < UI_MAX_OPTION_LENGTH - 1; i++) {
        opt->label[i] = label[i];
    }
    opt->label[labelLen < UI_MAX_OPTION_LENGTH ? labelLen : UI_MAX_OPTION_LENGTH - 1] = '\0';
    opt->nextNode = nextNode;
}

static inline int script_add_end(DialogueScript* script) {
    if (script->nodeCount >= UI_MAX_SCRIPT_NODES) return -1;
    int idx = script->nodeCount++;
    script->nodes[idx].type = SCRIPT_NODE_END;
    return idx;
}

static inline void script_start(DialogueScript* script, DialogueBox* dlg, OptionPrompt* opt) {
    script->active = true;
    script->currentNode = 0;
    script->waitingForOption = false;

    if (script->nodeCount > 0) {
        DialogueScriptNode* node = &script->nodes[0];
        if (node->type == SCRIPT_NODE_DIALOGUE) {
            dialogue_show(dlg, node->text, node->speaker[0] ? node->speaker : NULL);
        } else if (node->type == SCRIPT_NODE_OPTIONS) {
            option_set_title(opt, node->optionTitle);
            for (int i = 0; i < node->optionCount; i++) {
                option_add(opt, node->options[i].label);
            }
            option_show(opt, NULL, NULL);
            script->waitingForOption = true;
        } else if (node->type == SCRIPT_NODE_END) {
            script->active = false;
        }
    }
}

// Call when a dialogue is dismissed or an option picked
static inline void script_advance(DialogueScript* script, DialogueBox* dlg, OptionPrompt* opt, int optionSelected) {
    if (!script->active || script->currentNode < 0) return;

    DialogueScriptNode* current = &script->nodes[script->currentNode];
    int nextIdx = -1;

    if (current->type == SCRIPT_NODE_DIALOGUE) {
        nextIdx = current->nextNode;
    } else if (current->type == SCRIPT_NODE_OPTIONS) {
        if (optionSelected >= 0 && optionSelected < current->optionCount) {
            nextIdx = current->options[optionSelected].nextNode;
        }
        script->waitingForOption = false;
    }

    if (nextIdx < 0 || nextIdx >= script->nodeCount) {
        script->active = false;
        script->currentNode = -1;
        return;
    }

    script->currentNode = nextIdx;
    DialogueScriptNode* next = &script->nodes[nextIdx];

    if (next->type == SCRIPT_NODE_DIALOGUE) {
        dialogue_show(dlg, next->text, next->speaker[0] ? next->speaker : NULL);
    } else if (next->type == SCRIPT_NODE_OPTIONS) {
        option_set_title(opt, next->optionTitle);
        for (int i = 0; i < next->optionCount; i++) {
            option_add(opt, next->options[i].label);
        }
        option_show(opt, NULL, NULL);
        script->waitingForOption = true;
    } else if (next->type == SCRIPT_NODE_END) {
        script->active = false;
        script->currentNode = -1;
    }
}

static inline bool script_is_active(DialogueScript* script) {
    return script->active;
}

static inline bool script_is_waiting_for_option(DialogueScript* script) {
    return script->active && script->waitingForOption;
}

static inline void ui_show_message(DialogueBox* dlg, const char* message) {
    dialogue_show_text(dlg, message);
}

static inline void ui_show_yes_no(OptionPrompt* opt, const char* question,
                                   OptionCallback onSelect, OptionCallback onCancel) {
    option_set_title(opt, question);
    option_add(opt, "Yes");
    option_add(opt, "No");
    option_show(opt, onSelect, onCancel);
}

static inline void ui_show_confirm(OptionPrompt* opt, const char* message,
                                    OptionCallback onConfirm) {
    option_set_title(opt, message);
    option_add(opt, "OK");
    option_show(opt, onConfirm, NULL);
}

// Level name banner shown on level entry

#define LEVEL_BANNER_MAX_LENGTH 32
#define LEVEL_BANNER_DISPLAY_TIME 3.0f
#define LEVEL_BANNER_ANIM_TIME 0.4f
#define LEVEL_BANNER_PADDING 6
#define LEVEL_BANNER_HEIGHT 14
#define LEVEL_BANNER_BOTTOM_MARGIN 4     // Gap above the bottom of the screen

typedef enum {
    BANNER_STATE_HIDDEN,
    BANNER_STATE_SLIDING_IN,
    BANNER_STATE_VISIBLE,
    BANNER_STATE_SLIDING_OUT,
    BANNER_STATE_PAUSED,         // Raised while paused
} LevelBannerState;

typedef struct {
    char text[LEVEL_BANNER_MAX_LENGTH];
    LevelBannerState state;
    float animTime;              // 0..1
    float displayTimer;
    float bannerY;
    int width;
    int height;
} LevelBanner;

static inline void level_banner_init(LevelBanner* banner) {
    memset(banner, 0, sizeof(LevelBanner));
    banner->state = BANNER_STATE_HIDDEN;
    banner->height = LEVEL_BANNER_HEIGHT + LEVEL_BANNER_PADDING * 2;
    banner->bannerY = UI_SCREEN_HEIGHT + 10;  // Start just below the screen
}

static inline void level_banner_show(LevelBanner* banner, const char* levelName) {
    ui_fpu_flush_denormals();
    strncpy(banner->text, levelName, LEVEL_BANNER_MAX_LENGTH - 1);
    banner->text[LEVEL_BANNER_MAX_LENGTH - 1] = '\0';

    // Debug font is 8 px wide
    int textLen = strlen(banner->text);
    banner->width = textLen * 8 + LEVEL_BANNER_PADDING * 4;
    if (banner->width < 60) banner->width = 60;

    banner->height = LEVEL_BANNER_HEIGHT + LEVEL_BANNER_PADDING * 2;
    banner->state = BANNER_STATE_SLIDING_IN;
    banner->animTime = 0.0f;
    banner->displayTimer = LEVEL_BANNER_DISPLAY_TIME;
    banner->bannerY = UI_SCREEN_HEIGHT + 10;  // Start just below the screen
}

static inline void level_banner_hide(LevelBanner* banner) {
    if (banner->state == BANNER_STATE_VISIBLE ||
        banner->state == BANNER_STATE_SLIDING_IN ||
        banner->state == BANNER_STATE_PAUSED) {
        banner->state = BANNER_STATE_SLIDING_OUT;
        banner->animTime = 0.0f;
    }
}

// Always shown while paused, even if it had already hidden
static inline void level_banner_pause(LevelBanner* banner) {
    if (banner->text[0] != '\0') {
        banner->state = BANNER_STATE_PAUSED;
        banner->animTime = 0.0f;
        banner->bannerY = UI_SCREEN_HEIGHT + 10;
    }
}

static inline void level_banner_unpause(LevelBanner* banner) {
    if (banner->state == BANNER_STATE_PAUSED || banner->state == BANNER_STATE_VISIBLE) {
        banner->state = BANNER_STATE_SLIDING_OUT;
        banner->animTime = 0.0f;
    }
}

static inline void level_banner_update(LevelBanner* banner, float deltaTime) {
    ui_fpu_flush_denormals();
    float visibleY = UI_SCREEN_HEIGHT - banner->height - LEVEL_BANNER_BOTTOM_MARGIN;
    float hiddenY = UI_SCREEN_HEIGHT + 10;

    switch (banner->state) {
        case BANNER_STATE_HIDDEN:
            banner->bannerY = hiddenY;
            break;

        case BANNER_STATE_SLIDING_IN: {
            banner->animTime += deltaTime / LEVEL_BANNER_ANIM_TIME;
            if (banner->animTime >= 1.0f) {
                banner->animTime = 1.0f;
                banner->state = BANNER_STATE_VISIBLE;
            }
            // Ease out while sliding up
            float t = ui_ease_out_back(banner->animTime);
            banner->bannerY = hiddenY + (visibleY - hiddenY) * t;
            banner->bannerY = ui_sanitize_float(banner->bannerY);
            break;
        }

        case BANNER_STATE_VISIBLE:
            banner->bannerY = ui_sanitize_float(visibleY);
            banner->displayTimer -= deltaTime;
            if (banner->displayTimer <= 0.0f) {
                banner->state = BANNER_STATE_SLIDING_OUT;
                banner->animTime = 0.0f;
            }
            break;

        case BANNER_STATE_SLIDING_OUT: {
            banner->animTime += deltaTime / LEVEL_BANNER_ANIM_TIME;
            if (banner->animTime >= 1.0f) {
                banner->animTime = 1.0f;
                banner->state = BANNER_STATE_HIDDEN;
            }
            // Ease in while sliding off
            float t = ui_ease_in_back(banner->animTime);
            banner->bannerY = visibleY + (hiddenY - visibleY) * t;
            banner->bannerY = ui_sanitize_float(banner->bannerY);
            break;
        }

        case BANNER_STATE_PAUSED:
            banner->animTime += deltaTime / LEVEL_BANNER_ANIM_TIME;
            if (banner->animTime >= 1.0f) {
                banner->animTime = 1.0f;
            }
            float t = ui_ease_out_back(banner->animTime);
            float startY = hiddenY;
            banner->bannerY = startY + (visibleY - startY) * t;
            banner->bannerY = ui_sanitize_float(banner->bannerY);
            break;
    }
}

static inline void level_banner_draw(LevelBanner* banner) {
    ui_fpu_flush_denormals();
    if (banner->state == BANNER_STATE_HIDDEN) return;

    // Sanitize before the int cast, a denormal here traps
    float safeY = ui_sanitize_float(banner->bannerY);
    int bannerY = (int)safeY;
    int bannerX = (UI_SCREEN_WIDTH - banner->width) / 2;

    if (bannerY >= UI_SCREEN_HEIGHT) return;

    ui_draw_box(bannerX, bannerY, banner->width, banner->height, UI_COLOR_BG, UI_COLOR_BORDER);

    rdpq_sync_pipe();
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(UI_COLOR_TEXT);

    int textLen = strlen(banner->text);
    int textWidth = textLen * 8;
    int textX = bannerX + (banner->width - textWidth) / 2;
    int textY = bannerY + banner->height / 2 + 4;

    rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, textX, textY, "%s", banner->text);
}

// Visible or animating
static inline bool level_banner_is_active(LevelBanner* banner) {
    return banner->state != BANNER_STATE_HIDDEN;
}

#endif // UI_H
