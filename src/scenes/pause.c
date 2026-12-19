#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include <t3d/tpx.h>
#include "pause.h"
#include "game.h"
#include "../scene.h"
#include "../save.h"

typedef enum {
    PAUSE_RESUME,
    PAUSE_RESTART,
    PAUSE_QUIT,
    PAUSE_OPTION_COUNT
} PauseOption;

static int selectedOption = 0;
static float cursorBob = 0.0f;

void init_pause_scene(void) {
    selectedOption = 0;
    cursorBob = 0.0f;
}

void deinit_pause_scene(void) {
}

void update_pause_scene(void) {
    // Poll audio first so it doesn't crackle
    if (audio_can_write()) {
        short *buf = audio_write_begin();
        rspq_wait();  // Leaves highpri mode before mixer_poll (matters with rdpq_debug)
        save_apply_volume_settings_safe();
        mixer_poll(buf, audio_get_buffer_length());
        audio_write_end();
    }

    joypad_poll();
    joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    joypad_inputs_t inputs = joypad_get_inputs(JOYPAD_PORT_1);

    static bool stickHeldUp = false;
    static bool stickHeldDown = false;
    bool stickUp = inputs.stick_y > 50;
    bool stickDown = inputs.stick_y < -50;

    if (pressed.d_up || (stickUp && !stickHeldUp)) {
        selectedOption--;
        if (selectedOption < 0) selectedOption = PAUSE_OPTION_COUNT - 1;
    }
    stickHeldUp = stickUp;

    if (pressed.d_down || (stickDown && !stickHeldDown)) {
        selectedOption++;
        if (selectedOption >= PAUSE_OPTION_COUNT) selectedOption = 0;
    }
    stickHeldDown = stickDown;

    if (pressed.a || pressed.start) {
        switch (selectedOption) {
            case PAUSE_RESUME:
                change_scene(GAME);
                break;
            case PAUSE_RESTART:
                game_restart_level();
                change_scene(GAME);
                break;
            case PAUSE_QUIT:
                save_force_save();  // Skip the throttle, we're leaving
                change_scene(TITLE);
                break;
        }
    }

    // B resumes too
    if (pressed.b) {
        change_scene(GAME);
    }

    cursorBob += 0.15f;
}

void draw_pause_scene(void) {
    surface_t *disp = display_get();
    rdpq_attach(disp, NULL);

    // Solid dark gray standing in for a translucent overlay
    rdpq_clear(RGBA32(0x20, 0x20, 0x30, 0xFF));

    rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 130, 60, "PAUSED");

    const char* options[] = {
        "Resume",
        "Restart Level",
        "Quit to Title"
    };

    int startY = 110;
    int spacing = 25;

    for (int i = 0; i < PAUSE_OPTION_COUNT; i++) {
        int y = startY + i * spacing;

        if (i == selectedOption) {
            int bobOffset = (int)(sinf(cursorBob) * 2.0f);
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 90 + bobOffset, y, ">");
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 105, y, "%s", options[i]);
        } else {
            rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 105, y, "%s", options[i]);
        }
    }

    rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, 70, 210, "A/Start:Select  B:Resume");

    rdpq_sync_full(NULL, NULL);
    rdpq_detach_show();
}
