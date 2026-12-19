// Attract-mode demos: runs the game scene fed from recorded input in demo_data.h.
// Any button goes to the menu. Also used for the body part tutorials.

#include <libdragon.h>
#include <math.h>
#include "demo_scene.h"
#include "game.h"
#include "level_select.h"
#include "../scene.h"
#include "../demo_data.h"
#include "../ui.h"
#include "../constants.h"
#include "../mapData.h"

// When true, game.c reads input from ROM demo data
bool g_demoMode = false;

DemoPlaybackState g_demoState = {0};

// Lives here so there's exactly one copy
const DemoData DEMO_LIST[DEMO_COUNT] = {
    // { levelId, frameCount, frames, startX, startY, startZ }
    // start 0,0,0 = level spawn
    { 1, DEMO_LEVEL_1_FRAMES, demo_level_1_frames, 167.6f, 661.7f, -16.6f },
    { 2, DEMO_LEVEL_2_FRAMES, demo_level_2_frames, -146.0f, 35.1f, -57.2f },
    { 5, DEMO_LEVEL_5_FRAMES, demo_level_5_frames, 904.7f, 593.6f, -61.7f },
};

// Called by game.c during draw/update
DemoOverlayDrawFunc g_demoOverlayDraw = NULL;
DemoOverlayUpdateFunc g_demoOverlayUpdate = NULL;
DemoIrisDrawFunc g_demoIrisDraw = NULL;

bool g_demoGoalReached = false;

int g_requestedDemoIndex = -1;

int g_demoReturnScene = -1;

TutorialType g_tutorialType = TUTORIAL_NONE;
float g_tutorialReturnX = 0.0f;
float g_tutorialReturnY = 0.0f;
float g_tutorialReturnZ = 0.0f;
int g_tutorialReturnLevel = -1;

static DialogueBox tutorialDialogue;
static bool tutorialDialogueActive = false;
static bool tutorialDialogueShown = false;

static int currentDemoIndex = 0;

// Go back to the menu after this many demos; long demo runs used to end in a crash
#define MAX_DEMO_CYCLES 5
static int demoCycleCount = 0;

// Playing one requested demo (tutorial)
static bool tutorialMode = false;

#define DEMO_MAX_TIME 20.0f
static float demoTimer = 0.0f;

static sprite_t* pressStartSprite = NULL;
static float pressStartTimer = 0.0f;

static bool exitingToMenu = false;
static bool switchingDemo = false;
static float exitIrisRadius = 336.0f;  // Set properly in init
static bool irisOpening = false;

// Level switches are deferred to the start of the next update so the previous
// frame's draw is finished before anything gets freed.
static bool pendingLevelSwitch = false;
static bool pendingTutorialLoop = false;

// Skip update_game_scene for one frame after a switch; decorations aren't fully
// set up yet and platform_get_displacement hits a NULL.
static bool justSwitchedLevel = false;

// Skip the draw on that frame too
static bool skipNextDraw = false;

static void demo_draw_iris_callback(void);

// Elastic ease-out (same as countdown)
static float press_start_ease_out_elastic(float t) {
    if (t == 0.0f) return 0.0f;
    if (t == 1.0f) return 1.0f;
    float p = 0.3f;
    return powf(2.0f, -10.0f * t) * sinf((t - p / 4.0f) * (2.0f * 3.14159f) / p) + 1.0f;
}

// Press Start overlay, called by game.c
static void demo_draw_press_start(void) {
    if (!pressStartSprite) return;

    // Decoration updates (rat anims etc.) can leave denormals that crash rdpq_sprite_blit
    fpu_flush_denormals();

    int spriteW = pressStartSprite->width;
    int spriteH = pressStartSprite->height;

    int centerX = SCREEN_CENTER_X;
    int baseY = 200;

    // Bounce every 1.5 s
    float bouncePhase = fmodf(pressStartTimer, 1.5f);
    float scale = 1.0f;

    if (bouncePhase < 0.4f) {
        float popProgress = bouncePhase / 0.4f;
        scale = press_start_ease_out_elastic(popProgress) * 1.2f;
    } else if (bouncePhase < 0.8f) {
        scale = 1.2f;
    } else {
        float easeProgress = (bouncePhase - 0.8f) / 0.7f;
        scale = 1.2f - (0.2f * easeProgress);
    }

    float wobble = sinf(pressStartTimer * 15.0f) * 0.02f * scale;
    scale += wobble;

    // Scale <= 0 divides by zero in the blit's texture coord math
    if (scale < 0.1f) scale = 0.1f;
    if (scale > 3.0f) scale = 3.0f;

    // Sync T3D triangles before switching to rdpq 2D or the command stream gets corrupted
    t3d_tri_sync();
    rdpq_sync_pipe();
    rdpq_set_mode_standard();
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(RGBA32(255, 255, 255, 255));
    rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, 0), (TEX0, 0, PRIM, 0)));

    rdpq_blitparms_t parms = {
        .scale_x = scale,
        .scale_y = scale,
        .cx = spriteW / 2,
        .cy = spriteH / 2
    };
    rdpq_sprite_blit(pressStartSprite, centerX, baseY, &parms);
}

// Tutorials draw the dialogue instead of Press Start
static void demo_draw_tutorial_dialogue(void) {
    if (tutorialDialogueActive) {
        dialogue_draw(&tutorialDialogue);
    }
}

// Called from game.c when a body part pickup is collected
void demo_start_tutorial(TutorialType type, float returnX, float returnY, float returnZ, int returnLevel) {
    debugf("Starting tutorial type %d, return to (%.1f, %.1f, %.1f) level %d\n",
           type, returnX, returnY, returnZ, returnLevel);

    g_tutorialType = type;
    g_tutorialReturnX = returnX;
    g_tutorialReturnY = returnY;
    g_tutorialReturnZ = returnZ;
    g_tutorialReturnLevel = returnLevel;

    // Tutorials always use the first demo
    g_requestedDemoIndex = 0;
    g_demoReturnScene = GAME;

    change_scene(DEMO_SCENE);
}

static void demo_start_specific(int demoIndex) {
    if (demoIndex < 0 || demoIndex >= demo_get_count()) {
        debugf("Demo: Invalid demo index %d, falling back to 0\n", demoIndex);
        demoIndex = 0;
    }
    currentDemoIndex = demoIndex;

    const DemoData* demo = demo_get(currentDemoIndex);
    if (demo) {
        selectedLevelID = demo->levelId;
        startWithIrisOpen = true;
        g_demoMode = true;
        extern bool g_replayMode;
        g_replayMode = true;  // Skips animation updates that can crash

        demo_start_playback(demo);

        demoTimer = 0.0f;

        debugf("Demo: Starting demo %d for level %d (%d frames)\n",
               currentDemoIndex, demo->levelId, demo->frameCount);
    }
}

// Random demo, or the requested one if set
static void demo_start_next(void) {
    // init_game_scene depends on these being set
    g_demoMode = true;
    extern bool g_replayMode;
    g_replayMode = true;  // Skips animation updates that can crash

    if (g_requestedDemoIndex >= 0) {
        tutorialMode = true;
        demo_start_specific(g_requestedDemoIndex);
        g_requestedDemoIndex = -1;
        return;
    }

    tutorialMode = false;

    if (demo_get_count() > 1) {
        // Don't repeat the same demo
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

        debugf("Demo: Starting demo %d for level %d (%d frames)\n",
               currentDemoIndex, demo->levelId, demo->frameCount);
    }
}

void init_demo_scene(void) {
    fpu_flush_denormals();

    debugf("Demo scene init\n");

    pressStartSprite = sprite_load("rom:/PressStart.sprite");
    pressStartTimer = 0.0f;
    demoTimer = 0.0f;

    exitingToMenu = false;
    switchingDemo = false;
    exitIrisRadius = (float)SCREEN_WIDTH + 80.0f;
    irisOpening = false;

    pendingLevelSwitch = false;
    pendingTutorialLoop = false;
    justSwitchedLevel = false;
    skipNextDraw = false;

    demoCycleCount = 0;

    g_demoGoalReached = false;

    // Zeroed first to avoid garbage floats during init
    memset(&tutorialDialogue, 0, sizeof(tutorialDialogue));
    dialogue_init(&tutorialDialogue);
    tutorialDialogueActive = false;
    tutorialDialogueShown = false;

    if (g_tutorialType != TUTORIAL_NONE) {
        debugf("Demo scene: Setting up tutorial mode for type %d\n", g_tutorialType);
        g_demoOverlayDraw = demo_draw_tutorial_dialogue;

        dialogue_queue_clear(&tutorialDialogue);
        if (g_tutorialType == TUTORIAL_TORSO) {
            dialogue_queue_add(&tutorialDialogue, "You found your TORSO!", "SYSTEM");
            dialogue_queue_add(&tutorialDialogue, "Hold A to CHARGE your jump. The longer you charge, the farther you'll go!", "TORSO");
            dialogue_queue_add(&tutorialDialogue, "Use the analog stick while charging to AIM your jump direction.", "TORSO");
            dialogue_queue_add(&tutorialDialogue, "Release A to LAUNCH! Watch the demo to see how it works.", "TORSO");
        } else if (g_tutorialType == TUTORIAL_ARMS) {
            dialogue_queue_add(&tutorialDialogue, "You found your ARMS!", "SYSTEM");
            dialogue_queue_add(&tutorialDialogue, "Press B to SPIN ATTACK! Great for defeating enemies.", "ARMS");
            dialogue_queue_add(&tutorialDialogue, "Hold A in the air to GLIDE. You can also DOUBLE JUMP!", "ARMS");
        }
        dialogue_queue_start(&tutorialDialogue);
        tutorialDialogueActive = true;
        tutorialDialogueShown = true;
    } else {
        g_demoOverlayDraw = demo_draw_press_start;
    }

    g_demoIrisDraw = demo_draw_iris_callback;

    demo_start_next();

    init_game_scene();
}

void deinit_demo_scene(void) {
    debugf("Demo scene deinit\n");

    // Lazy-loaded UI sounds; free them to keep the open wav64 count down
    ui_free_key_sounds();

    demo_stop_playback();
    g_demoMode = false;
    extern bool g_replayMode;
    g_replayMode = false;

    // Clear callbacks before freeing the sprite
    g_demoOverlayDraw = NULL;
    g_demoOverlayUpdate = NULL;
    g_demoIrisDraw = NULL;

    // The overlay may have just drawn the sprite, wait for the RDP
    rspq_wait();

    if (pressStartSprite) {
        sprite_free(pressStartSprite);
        pressStartSprite = NULL;
    }

    // Also does its own rspq_wait
    deinit_game_scene();
}

void update_demo_scene(void) {
    fpu_flush_denormals();

    // Pending level switch runs at the start of the frame, after the previous
    // frame's draw, so nothing in flight gets freed.
    if (pendingLevelSwitch) {
        pendingLevelSwitch = false;

        // Reset iris first so nothing draws mid-transition
        switchingDemo = false;
        exitIrisRadius = (float)SCREEN_WIDTH + 80.0f;  // Fully open

        debugf("Demo: Processing pending level switch (deferred from last frame)\n");

        fpu_flush_denormals();

        for (int ch = 0; ch < 8; ch++) {
            mixer_ch_stop(ch);
        }
        rspq_highpri_sync();  // Audio uses the highpri queue

        // deinit_game_scene() waits too, but drain the queue before any callbacks run
        rspq_wait();

        deinit_game_scene();

        // Sets selectedLevelID and starts playback
        demo_start_next();

        fpu_flush_denormals();

        init_game_scene();

        rspq_wait();
        rdpq_sync_full(NULL, NULL);

        irisOpening = true;
        justSwitchedLevel = true;
        debugf("Demo: New level loaded, opening iris\n");
    }

    if (pendingTutorialLoop) {
        pendingTutorialLoop = false;
        debugf("Demo: Processing pending tutorial loop (deferred from last frame)\n");

        const DemoData* demo = demo_get(currentDemoIndex);
        if (demo) {
            fpu_flush_denormals();
            rspq_wait();
            deinit_game_scene();
            demo_start_playback(demo);
            demoTimer = 0.0f;
            fpu_flush_denormals();
            init_game_scene();

            rspq_wait();
            rdpq_sync_full(NULL, NULL);

            justSwitchedLevel = true;
        }
    }

    // No mixer_poll here: update_game_scene() already does it, and polling twice
    // overflowed the RDP buffer on heavy levels (level 3).

    float dt = 1.0f / 30.0f;

    // Iris for exiting to the menu or switching demos
    if (exitingToMenu || switchingDemo) {
        float maxIrisRadius = (float)SCREEN_WIDTH + 80.0f;
        if (irisOpening) {
            float expandSpeed = (maxIrisRadius - exitIrisRadius) * 0.12f;
            if (expandSpeed < 20.0f) expandSpeed = 20.0f;
            exitIrisRadius += expandSpeed;

            if (exitIrisRadius >= maxIrisRadius) {
                exitIrisRadius = maxIrisRadius;
                irisOpening = false;
                switchingDemo = false;
                debugf("Demo: Iris fully open, demo playing\n");
            }
        } else {
            // Linear close looks smoother
            float shrinkSpeed = 30.0f;
            exitIrisRadius -= shrinkSpeed;

            if (exitIrisRadius <= 0.0f) {
                exitIrisRadius = 0.0f;

                if (exitingToMenu) {
                    debugf("Demo: Iris closed, going to menu\n");
                    demo_stop_playback();
                    g_demoMode = false;
                    menuStartWithIrisOpen = true;
                    change_scene(MENU_SCENE);
                    return;
                } else if (switchingDemo) {
                    // Tutorial: go back to the requested scene
                    if (tutorialMode && g_demoReturnScene >= 0) {
                        debugf("Demo: Tutorial finished, returning to scene %d\n", g_demoReturnScene);
                        demo_stop_playback();
                        g_demoMode = false;

                        if (g_tutorialType != TUTORIAL_NONE && g_tutorialReturnLevel >= 0) {
                            selectedLevelID = g_tutorialReturnLevel;
                            debugf("Tutorial return: level %d, pos (%.1f, %.1f, %.1f)\n",
                                   g_tutorialReturnLevel, g_tutorialReturnX, g_tutorialReturnY, g_tutorialReturnZ);
                        }

                        int returnScene = g_demoReturnScene;
                        g_demoReturnScene = -1;
                        tutorialMode = false;
                        // g_tutorialType and the return position are kept for init_game_scene
                        change_scene(returnScene);
                        return;
                    }

                    // Don't deinit/init here, draw_game_scene() hasn't run yet this frame.
                    // Defer the switch to the start of the next update.
                    debugf("Demo: Iris closed, deferring level switch to next frame\n");
                    pendingLevelSwitch = true;
                }
            }
        }

        // Keep the game updating behind the iris, except on the switch frame (see justSwitchedLevel)
        if (is_game_scene_initialized() && (!irisOpening || exitIrisRadius > 0.0f)) {
            if (justSwitchedLevel) {
                justSwitchedLevel = false;
                skipNextDraw = true;
                debugf("Demo: Skipping update_game_scene on level switch frame\n");
            } else {
                update_game_scene();
            }
        }
        return;
    }

    // Wrap to keep the float small
    pressStartTimer += dt;
    if (pressStartTimer > 1000.0f) {
        pressStartTimer -= 1000.0f;
    }

    demoTimer += dt;

    joypad_poll();

    if (g_tutorialType != TUTORIAL_NONE && tutorialDialogueActive) {
        // Returns false once the dialogue has finished closing
        bool dialogueStillActive = dialogue_update(&tutorialDialogue, JOYPAD_PORT_1);

        if (!dialogueStillActive) {
            tutorialDialogueActive = false;
            debugf("Tutorial dialogue finished!\n");
            debugf("  g_tutorialReturnLevel = %d\n", g_tutorialReturnLevel);
            debugf("  g_demoReturnScene = %d\n", g_demoReturnScene);
            debugf("  selectedLevelID before = %d\n", selectedLevelID);

            demo_stop_playback();
            g_demoMode = false;

            if (g_tutorialType != TUTORIAL_NONE && g_tutorialReturnLevel >= 0) {
                selectedLevelID = g_tutorialReturnLevel;
                debugf("  selectedLevelID after = %d\n", selectedLevelID);
            }

            tutorialMode = false;
            int returnScene = g_demoReturnScene;
            g_demoReturnScene = -1;
            debugf("  Calling change_scene(%d)\n", returnScene);
            change_scene(returnScene);
            return;
        }

        // Loop the demo while the dialogue is still up (deferred, see pendingLevelSwitch)
        if (!demo_is_playing() || demoTimer >= DEMO_MAX_TIME) {
            debugf("Demo: Tutorial demo finished, deferring loop to next frame\n");
            pendingTutorialLoop = true;
            return;
        }

        if (is_game_scene_initialized()) {
            update_game_scene();
        }
        return;
    }

    joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    if (!tutorialMode && g_tutorialType == TUTORIAL_NONE) {
        if (pressed.start || pressed.a || pressed.b || pressed.z ||
            pressed.l || pressed.r || pressed.c_up || pressed.c_down ||
            pressed.c_left || pressed.c_right || pressed.d_up ||
            pressed.d_down || pressed.d_left || pressed.d_right) {
            debugf("Demo: Button pressed, starting iris close to menu\n");
            exitingToMenu = true;
            irisOpening = false;
            exitIrisRadius = 399.0f;  // Just under max so the iris draw kicks in this frame
            return;
        }
    }

    // Tutorial done, back to the game
    if (tutorialMode && !tutorialDialogueActive) {
        debugf("Demo: Tutorial dialogue complete, returning to game scene %d, level %d\n",
               g_demoReturnScene, g_tutorialReturnLevel);

        demo_stop_playback();
        g_demoMode = false;

        if (g_tutorialType != TUTORIAL_NONE && g_tutorialReturnLevel >= 0) {
            selectedLevelID = g_tutorialReturnLevel;
        }

        tutorialMode = false;
        int returnScene = g_demoReturnScene;
        g_demoReturnScene = -1;
        // g_tutorialType and the return position are kept for init_game_scene

        change_scene(returnScene);
        return;
    }

    // Demo ended, goal reached, or timed out
    if (!demo_is_playing() || demoTimer >= DEMO_MAX_TIME || g_demoGoalReached) {
        // Tutorial: loop the demo until the dialogue is done (deferred)
        if (tutorialMode && tutorialDialogueActive) {
            debugf("Demo: Tutorial demo finished, deferring loop to next frame\n");
            pendingTutorialLoop = true;
            return;
        }

        demoCycleCount++;
        debugf("Demo: Cycle %d/%d completed\n", demoCycleCount, MAX_DEMO_CYCLES);

        // Cycle limit reached, back to the menu (long runs hit NaN crashes)
        if (demoCycleCount >= MAX_DEMO_CYCLES) {
            debugf("Demo: Max cycles reached (%d), returning to menu\n", MAX_DEMO_CYCLES);
            exitingToMenu = true;
            irisOpening = false;
            exitIrisRadius = 399.0f;
            pressStartTimer = 0.0f;
            return;
        }

        if (g_demoGoalReached) {
            debugf("Demo: Goal reached, starting iris close for next demo\n");
            g_demoGoalReached = false;
        } else if (demoTimer >= DEMO_MAX_TIME) {
            debugf("Demo: 20-second timeout, starting iris close for next demo\n");
        } else {
            debugf("Demo: Playback finished, starting iris close for next demo\n");
        }

        // Close the iris, then switch demos
        debugf("Demo: Setting switchingDemo=true, exitIrisRadius=399\n");
        switchingDemo = true;
        irisOpening = false;
        exitIrisRadius = 399.0f;  // Just under max so the iris draw kicks in this frame

        pressStartTimer = 0.0f;
        return;
    }

    if (is_game_scene_initialized()) {
        update_game_scene();
    }
}

// Full-screen fade used in place of a real iris: rdpq triangles for the
// circle crashed the RDP on hardware.
static void draw_iris_overlay(float radius) {
    float maxIrisRadius = (float)SCREEN_WIDTH + 80.0f;
    if (radius >= maxIrisRadius) return;

    // game.c already synced the RSP before calling this; syncing again caused display timing issues

    fpu_flush_denormals();

    float r = radius;

    t3d_tri_sync();

    if (isnan(r) || isinf(r) || r < 0.0f) {
        r = 0.0f;
    }

    float maxRadius = (float)SCREEN_WIDTH + 80.0f;
    if (r > maxRadius) {
        r = maxRadius;
    }

    // Smaller radius = darker
    int alpha = (int)((1.0f - (r / maxRadius)) * 255.0f);
    if (alpha < 0) alpha = 0;
    if (alpha > 255) alpha = 255;

    if (alpha > 0) {
        rdpq_sync_pipe();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_set_prim_color(RGBA32(0, 0, 0, (uint8_t)alpha));
        rdpq_fill_rectangle(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    }
}

// Called by game.c right before rdpq_detach_show
static void demo_draw_iris_callback(void) {
    float maxIrisRadius = (float)SCREEN_WIDTH + 80.0f;
    if ((exitingToMenu || switchingDemo) && exitIrisRadius < maxIrisRadius) {
        if (isnan(exitIrisRadius) || isinf(exitIrisRadius) || exitIrisRadius < 0.0f) {
            debugf("ERROR: demo_draw_iris_callback: invalid radius %f\n", exitIrisRadius);
            return;
        }
        draw_iris_overlay(exitIrisRadius);
    }
}

void draw_demo_scene(void) {
    if (skipNextDraw || pendingLevelSwitch) {
        if (skipNextDraw) skipNextDraw = false;
        debugf("Demo: Skipping draw_game_scene on level switch frame\n");
        return;
    }

    // Calls g_demoOverlayDraw and g_demoIrisDraw from inside
    if (is_game_scene_initialized()) {
        draw_game_scene();
    }
}
