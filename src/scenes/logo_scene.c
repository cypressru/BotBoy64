// Title screen: game logo and "Press Start" over looping demo playback.

#include <libdragon.h>
#include <math.h>
#include "logo_scene.h"
#include "../save.h"
#include "game.h"
#include "level_select.h"
#include "../scene.h"
#include "../demo_data.h"
#include "../constants.h"
#include "../mapData.h"

extern bool menuStartWithFadeIn;

// Demo state lives in demo_scene.c
extern bool g_demoMode;
extern DemoPlaybackState g_demoState;
extern const DemoData DEMO_LIST[];
extern DemoOverlayDrawFunc g_demoOverlayDraw;
extern DemoOverlayUpdateFunc g_demoOverlayUpdate;
extern DemoIrisDrawFunc g_demoIrisDraw;
extern bool g_demoGoalReached;
extern int g_requestedDemoIndex;
extern bool g_replayMode;

typedef enum {
    LOGO_INTRO,  // Intro sound playing, logo not up yet
    LOGO_FADE_IN,
    LOGO_WAITING,
    LOGO_FADE_OUT
} LogoState;

static LogoState logoState;
static float fadeAlpha;
static float pressStartTimer;  // Drives the flashing/bounce

static wav64_t introSound;
static bool introSoundLoaded = false;
static float introTimer = 0.0f;
static bool introSoundStarted = false;
static bool logoShown = false;
#define INTRO_SOUND_DURATION 3.0f  // Roughly how long BOTTUBOI5 runs
#define LOGO_APPEAR_TIME (INTRO_SOUND_DURATION * 0.5f)  // Logo pops in halfway through

static sprite_t* logoSprite = NULL;
static sprite_t* pressStartSprite = NULL;

static int currentDemoIndex = 0;
static float demoTimer = 0.0f;
#define DEMO_MAX_TIME 20.0f

// Deferred level switch, same idea as demo_scene.c
static bool pendingLevelSwitch = false;
static bool justSwitchedLevel = false;
static bool skipNextDraw = false;
static int levelSwitchDelayFrames = 0;

// Frames to wait so the RDP queue drains before we free the old level
#define LEVEL_SWITCH_DELAY_FRAMES 2

#define FADE_IN_TIME 0.5f
#define FADE_OUT_TIME 0.5f
#define FLASH_SPEED 2.0f  // Flash rate for "Press Start"

static void logo_draw_overlay(void);

// Random, avoiding an immediate repeat
static void logo_start_next_demo(void) {
    g_demoMode = true;
    g_replayMode = true;

    if (demo_get_count() > 1) {
        int newIndex;
        do {
            newIndex = (int)(TICKS_READ() % demo_get_count());
        } while (newIndex == currentDemoIndex && demo_get_count() > 1);
        currentDemoIndex = newIndex;
    } else {
        currentDemoIndex = 0;
    }

    const DemoData* demo = demo_get(currentDemoIndex);
    if (demo) {
        selectedLevelID = demo->levelId;
        startWithIrisOpen = true;
        demo_start_playback(demo);
        demoTimer = 0.0f;

        debugf("Logo: Starting demo %d for level %d (%d frames)\n",
               currentDemoIndex, demo->levelId, demo->frameCount);
    }
}

void init_logo_scene(void) {
    fpu_flush_denormals();

    debugf("Logo scene init\n");

    logoState = LOGO_INTRO;
    fadeAlpha = 0.0f;
    pressStartTimer = 0.0f;
    demoTimer = 0.0f;
    introTimer = 0.0f;
    introSoundStarted = false;
    logoShown = false;

    pendingLevelSwitch = false;
    justSwitchedLevel = false;
    skipNextDraw = false;
    levelSwitchDelayFrames = 0;

    g_demoGoalReached = false;

    logoSprite = sprite_load("rom:/logo.sprite");
    pressStartSprite = sprite_load("rom:/PressStart.sprite");

    wav64_open(&introSound, "rom:/BOTTUBOI5.wav64");
    introSoundLoaded = true;
    wav64_play(&introSound, 1);
    introSoundStarted = true;
    debugf("Logo: Playing intro sound BOTTUBOI5\n");

    // game.c calls this to draw the logo on top
    g_demoOverlayDraw = logo_draw_overlay;
    g_demoOverlayUpdate = NULL;
    g_demoIrisDraw = NULL;

    // Demo starts once the intro sound is done
}

void deinit_logo_scene(void) {
    debugf("Logo scene deinit\n");

    demo_stop_playback();
    g_demoMode = false;
    g_replayMode = false;

    // Clear the callbacks before freeing the sprites they use
    g_demoOverlayDraw = NULL;
    g_demoOverlayUpdate = NULL;
    g_demoIrisDraw = NULL;

    // The overlay may have just drawn these sprites, let the RDP finish
    rspq_wait();

    if (logoSprite) {
        sprite_free(logoSprite);
        logoSprite = NULL;
    }
    if (pressStartSprite) {
        sprite_free(pressStartSprite);
        pressStartSprite = NULL;
    }

    if (introSoundLoaded) {
        wav64_close(&introSound);
        introSoundLoaded = false;
    }

    // deinit_game_scene() does its own rspq_wait
    deinit_game_scene();
}

void update_logo_scene(void) {
    fpu_flush_denormals();

    // Handle the pending switch at the start of the frame, and wait a couple
    // of frames so the RDP is done with the old level before freeing it.
    if (pendingLevelSwitch) {
        if (levelSwitchDelayFrames < LEVEL_SWITCH_DELAY_FRAMES) {
            // Don't touch the game scene while waiting
            levelSwitchDelayFrames++;
            debugf("Logo: Level switch delay frame %d/%d\n", levelSwitchDelayFrames, LEVEL_SWITCH_DELAY_FRAMES);
            return;
        }

        pendingLevelSwitch = false;
        levelSwitchDelayFrames = 0;

        debugf("Logo: Processing pending level switch\n");
        fpu_flush_denormals();

        for (int ch = 0; ch < 8; ch++) {
            mixer_ch_stop(ch);
        }
        rspq_highpri_sync();

        // Everything queued must finish before the old level's textures and
        // models go away.
        rspq_wait();

        deinit_game_scene();
        logo_start_next_demo();
        fpu_flush_denormals();
        init_game_scene();

        rspq_wait();
        rdpq_sync_full(NULL, NULL);

        justSwitchedLevel = true;
        debugf("Logo: New demo loaded\n");
    }

    float dt = 1.0f / 30.0f;

    // Poll audio unless the game scene is running (it polls itself), and skip
    // it on level switch frames when the RDP may still be busy.
    if (!is_game_scene_initialized() && audio_can_write() && !justSwitchedLevel) {
        short *buf = audio_write_begin();
        rspq_wait();  // Leaves highpri mode before mixer_poll (matters with rdpq_debug)
        save_apply_volume_settings_safe();
        mixer_poll(buf, audio_get_buffer_length());
        audio_write_end();
    }

    pressStartTimer += dt * FLASH_SPEED;

    joypad_poll();
    joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);

    switch (logoState) {
        case LOGO_INTRO:
            introTimer += dt;

            if (!logoShown && introTimer >= LOGO_APPEAR_TIME) {
                logoShown = true;
                fadeAlpha = 1.0f;  // No fade, it just appears
                debugf("Logo: Showing logo at %.2f seconds\n", introTimer);
            }

            if (introTimer >= INTRO_SOUND_DURATION) {
                debugf("Logo: Intro sound finished, starting demo\n");
                logoState = LOGO_WAITING;

                logo_start_next_demo();
                init_game_scene();
                demoTimer = 0.0f;
            }
            // No skipping the intro
            break;

        case LOGO_FADE_IN:
            fadeAlpha += dt / FADE_IN_TIME;
            if (fadeAlpha >= 1.0f) {
                fadeAlpha = 1.0f;
                logoState = LOGO_WAITING;
            }
            break;

        case LOGO_WAITING:
            demoTimer += dt;

            if (pressed.start) {
                logoState = LOGO_FADE_OUT;
            }
            break;

        case LOGO_FADE_OUT:
            fadeAlpha -= dt / FADE_OUT_TIME;
            if (fadeAlpha <= 0.0f) {
                fadeAlpha = 0.0f;
                menuStartWithFadeIn = true;
                change_scene(MENU_SCENE);
                return;
            }
            break;
    }

    // Next demo when this one ends or times out (only once demos are running)
    if (logoState != LOGO_INTRO && (!demo_is_playing() || demoTimer >= DEMO_MAX_TIME || g_demoGoalReached)) {
        g_demoGoalReached = false;
        debugf("Logo: Demo finished, deferring switch to next frame\n");
        pendingLevelSwitch = true;
    }

    // The game scene is driven by the demo inputs
    if (is_game_scene_initialized()) {
        if (justSwitchedLevel) {
            justSwitchedLevel = false;
            skipNextDraw = true;
            debugf("Logo: Skipping update on level switch frame\n");
        } else {
            update_game_scene();
        }
    }
}

static float logo_ease_out_elastic(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    float p = 0.3f;
    return powf(2.0f, -10.0f * t) * fm_sinf((t - p / 4.0f) * (2.0f * 3.14159f) / p) + 1.0f;
}

// Called by game.c during its draw
static void logo_draw_overlay(void) {
    if (!logoSprite || fadeAlpha < 0.01f) return;

    fpu_flush_denormals();

    int screenW = display_get_width();
    int screenH = display_get_height();

    // Finish T3D triangles before switching to 2D
    t3d_tri_sync();
    rdpq_sync_pipe();
    rdpq_set_mode_standard();
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);

    uint8_t alpha = (uint8_t)(fadeAlpha * 255.0f);

    // Logo with a slow breathing scale
    if (logoSprite) {
        int logoW = logoSprite->width;
        int logoH = logoSprite->height;

        // 0.98 - 1.02
        float breathePhase = fm_sinf(pressStartTimer * 1.5f);
        float logoScale = 1.0f + breathePhase * 0.02f;

        if (logoScale < 0.5f) logoScale = 0.5f;
        if (logoScale > 1.5f) logoScale = 1.5f;

        int logoCenterX = screenW / 2;
        int logoCenterY = screenH / 2 - 20;

        rdpq_set_prim_color(RGBA32(255, 255, 255, alpha));
        rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, 0), (TEX0, 0, PRIM, 0)));

        rdpq_blitparms_t logoParms = {
            .scale_x = logoScale,
            .scale_y = logoScale,
            .cx = logoW / 2,
            .cy = logoH / 2
        };
        rdpq_sprite_blit(logoSprite, logoCenterX, logoCenterY, &logoParms);
    }

    // "Press Start" with a cartoony bounce
    if (pressStartSprite && logoState == LOGO_WAITING) {
        int pressW = pressStartSprite->width;
        int pressH = pressStartSprite->height;

        // Looping squash / pop / settle / hold cycle
        float bouncePhase = fmodf(pressStartTimer, 1.8f);
        float pressScale = 1.0f;

        if (bouncePhase < 0.3f) {
            // Squash (anticipation)
            float squashProgress = bouncePhase / 0.3f;
            pressScale = 1.0f - 0.15f * fm_sinf(squashProgress * 3.14159f * 0.5f);
        } else if (bouncePhase < 0.7f) {
            // Pop with elastic overshoot
            float popProgress = (bouncePhase - 0.3f) / 0.4f;
            pressScale = logo_ease_out_elastic(popProgress) * 1.15f;
        } else if (bouncePhase < 1.0f) {
            // Settle back
            float settleProgress = (bouncePhase - 0.7f) / 0.3f;
            pressScale = 1.15f - 0.15f * settleProgress + 0.05f * fm_sinf(settleProgress * 3.14159f);
        } else {
            // Hold with a tiny wobble
            float wobbleProgress = (bouncePhase - 1.0f) / 0.8f;
            pressScale = 1.0f + 0.02f * fm_sinf(wobbleProgress * 3.14159f * 4.0f);
        }

        // Constant subtle squish
        float squishX = 1.0f + fm_sinf(pressStartTimer * 8.0f) * 0.015f;
        float squishY = 1.0f - fm_sinf(pressStartTimer * 8.0f) * 0.015f;

        // Vertical offset synced with the scale
        float bounceY = 0.0f;
        if (bouncePhase < 0.3f) {
            bounceY = 3.0f * fm_sinf((bouncePhase / 0.3f) * 3.14159f * 0.5f);
        } else if (bouncePhase < 0.7f) {
            float popProgress = (bouncePhase - 0.3f) / 0.4f;
            bounceY = -8.0f * logo_ease_out_elastic(popProgress) + 8.0f * popProgress;
        }

        // Brighter at the peak of the bounce
        float flash = 0.7f + 0.3f * fm_sinf(pressStartTimer * 2.5f);
        if (bouncePhase > 0.3f && bouncePhase < 0.7f) {
            flash = 1.0f;
        }
        uint8_t pressAlpha = (uint8_t)(fadeAlpha * flash * 255.0f);

        float finalScaleX = pressScale * squishX;
        float finalScaleY = pressScale * squishY;
        if (finalScaleX < 0.1f) finalScaleX = 0.1f;
        if (finalScaleX > 2.0f) finalScaleX = 2.0f;
        if (finalScaleY < 0.1f) finalScaleY = 0.1f;
        if (finalScaleY > 2.0f) finalScaleY = 2.0f;

        int pressCenterX = screenW / 2;
        int pressCenterY = screenH / 2 + 55 + (int)bounceY;

        rdpq_set_prim_color(RGBA32(255, 255, 255, pressAlpha));

        rdpq_blitparms_t pressParms = {
            .scale_x = finalScaleX,
            .scale_y = finalScaleY,
            .cx = pressW / 2,
            .cy = pressH / 2
        };
        rdpq_sprite_blit(pressStartSprite, pressCenterX, pressCenterY, &pressParms);
    }

    // Sync after the 2D blits so T3D starts from a clean TMEM/RDP state
    rdpq_sync_pipe();
}

void draw_logo_scene(void) {
    // Don't draw on or right before a level switch, the models may be stale
    if (skipNextDraw || pendingLevelSwitch) {
        if (skipNextDraw) skipNextDraw = false;
        debugf("Logo: Skipping draw on level switch frame\n");
        return;
    }

    // During the intro it's just the logo on black
    if (logoState == LOGO_INTRO) {
        surface_t *disp = display_get();
        rdpq_attach(disp, NULL);
        rdpq_clear(RGBA32(0, 0, 0, 255));

        if (logoShown && logoSprite) {
            int screenW = display_get_width();
            int screenH = display_get_height();
            int logoW = logoSprite->width;
            int logoH = logoSprite->height;

            // Same breathing as the overlay
            float breathePhase = fm_sinf(pressStartTimer * 1.5f);
            float logoScale = 1.0f + breathePhase * 0.02f;
            if (logoScale < 0.5f) logoScale = 0.5f;
            if (logoScale > 1.5f) logoScale = 1.5f;

            rdpq_set_mode_standard();
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_set_prim_color(RGBA32(255, 255, 255, 255));
            rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, 0), (TEX0, 0, PRIM, 0)));

            rdpq_blitparms_t logoParms = {
                .scale_x = logoScale,
                .scale_y = logoScale,
                .cx = logoW / 2,
                .cy = logoH / 2
            };
            rdpq_sprite_blit(logoSprite, screenW / 2, screenH / 2 - 20, &logoParms);
        }

        rdpq_detach_show();
        return;
    }

    // Draws the level and calls back into logo_draw_overlay()
    if (is_game_scene_initialized()) {
        draw_game_scene();
    }
}
