#include <libdragon.h>
#include <t3d/t3d.h>
#include "scene.h"
#include "constants.h"
#include "save.h"
#include "levels_generated.h"
#define UI_IMPLEMENTATION
#include "ui.h"

// Set once at boot; the game needs the 8MB Expansion Pak
static bool hasExpansionPak = false;

static void show_expansion_pak_error(void) {
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 2, GAMMA_NONE, FILTERS_RESAMPLE);
    rdpq_init();

    rdpq_text_register_font(FONT_BUILTIN_DEBUG_MONO, rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_MONO));

    while (1) {
        surface_t *disp = display_get();
        rdpq_attach_clear(disp, NULL);

        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_set_prim_color(RGBA32(0xFF, 0x40, 0x40, 0xFF));

        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 60, 100,
            "EXPANSION PAK REQUIRED");
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 40, 130,
            "This game requires the N64");
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 40, 145,
            "Expansion Pak to run.");
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 40, 175,
            "Please insert an Expansion");
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 40, 190,
            "Pak and restart the game.");

        rdpq_detach_show();
    }
}

static void init_game(void) {
    // Flush denormals before any float math runs
    // (defined in mapData.h, pulled in via levels_generated.h)
    fpu_flush_denormals();

    // Logging first
    debug_init_isviewer();  // emulators
    debug_init_usblog();    // SummerCart64 on hardware

    // Check before any big allocations
    hasExpansionPak = is_memory_expanded();
    debugf("Expansion Pak: %s\n", hasExpansionPak ? "detected" : "not detected");
    if (!hasExpansionPak) {
        show_expansion_pak_error();
        return;  // never actually returns
    }

    dfs_init(DFS_DEFAULT_LOCATION);
    asset_init_compression(2);
    // 256x240 for speed; widths < 320 need a resample filter
    // was 320x240 with FILTERS_RESAMPLE_ANTIALIAS
    display_init(RESOLUTION_256x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
    rdpq_init();
    // rdpq_debug_start() left off: memory pressure + timer corruption
    joypad_init();

    display_set_fps_limit(TARGET_FPS);

    rdpq_text_register_font(FONT_BUILTIN_DEBUG_MONO, rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_MONO));

    // f3dforever maps lowercase letters to N64 button icons
    rdpq_text_register_font(2, rdpq_font_load("rom:/f3dforever.font64"));

    // Audio is polled manually (interrupt-driven audio fought with the RSP/RDP pipeline).
    // 12 buffers instead of 8 so level transitions don't starve it.
    audio_init(48000, 12);
    mixer_init(8);  // ch 0 music, 1-7 sfx
    wav64_init_compression(1);  // VADPCM

    t3d_init((T3DInitParams){});

    // Sprites only. UI sounds are lazy-loaded (see ui.h) to keep the open wav64 count down.
    ui_load_sprites();

    // Saves need to be up before the attract demo so volume settings apply
    save_system_init();
    save_set_level_info(TOTAL_BOLTS_IN_GAME, TOTAL_SCREWG_IN_GAME, REAL_LEVEL_COUNT);

    change_scene_(SPLASH);
}

static void update_game(void) {
    update_current_scene();

    if (should_change_scene) {
        change_scene_(next_scene);
    }
}

static void draw_game(void) {
    draw_current_scene();
}

int main(void) {
    init_game();

    while (1) {
        update_game();
        draw_game();
    }

    return 0;
}
