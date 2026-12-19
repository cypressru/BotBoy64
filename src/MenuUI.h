#ifndef MENU_UI_H
#define MENU_UI_H

#include <libdragon.h>
#include <stdbool.h>

#define MAX_MENU_ITEMS 16

typedef void (*MenuCallback)(void);

typedef struct {
    const char* label;
    MenuCallback callback;
} MenuItem;

typedef struct {
    const char* title;
    MenuItem items[MAX_MENU_ITEMS];
    int itemCount;
    int selectedIndex;
    bool isActive;
    int x, y;
    int itemSpacing;    // Pixels between items
    bool stickHeldUp;
    bool stickHeldDown;
} MenuUI;

static inline void menu_init(MenuUI* menu, const char* title, int x, int y) {
    menu->title = title;
    menu->itemCount = 0;
    menu->selectedIndex = 0;
    menu->isActive = false;
    menu->x = x;
    menu->y = y;
    menu->itemSpacing = 20;
}

static inline void menu_add_item(MenuUI* menu, const char* label, MenuCallback callback) {
    if (menu->itemCount >= MAX_MENU_ITEMS) return;
    menu->items[menu->itemCount].label = label;
    menu->items[menu->itemCount].callback = callback;
    menu->itemCount++;
}

static inline void menu_open(MenuUI* menu) {
    menu->isActive = true;
    menu->selectedIndex = 0;
}

static inline void menu_close(MenuUI* menu) {
    menu->isActive = false;
}

static inline bool menu_is_open(MenuUI* menu) {
    return menu->isActive;
}

// Returns true if the menu consumed input
static inline bool menu_update(MenuUI* menu, joypad_port_t port) {
    if (!menu->isActive) return false;

    joypad_buttons_t pressed = joypad_get_buttons_pressed(port);
    joypad_inputs_t inputs = joypad_get_inputs(port);

    bool stickUp = inputs.stick_y > 50;
    bool stickDown = inputs.stick_y < -50;

    if (pressed.d_up || (stickUp && !menu->stickHeldUp)) {
        menu->selectedIndex--;
        if (menu->selectedIndex < 0) {
            menu->selectedIndex = menu->itemCount - 1;
        }
    }
    menu->stickHeldUp = stickUp;

    if (pressed.d_down || (stickDown && !menu->stickHeldDown)) {
        menu->selectedIndex++;
        if (menu->selectedIndex >= menu->itemCount) {
            menu->selectedIndex = 0;
        }
    }
    menu->stickHeldDown = stickDown;

    if (pressed.a) {
        if (menu->items[menu->selectedIndex].callback) {
            menu->items[menu->selectedIndex].callback();
        }
        return true;
    }

    if (pressed.b) {
        menu_close(menu);
        return true;
    }

    return false;
}

static inline void menu_draw(MenuUI* menu) {
    if (!menu->isActive) return;

    int x = menu->x;
    int y = menu->y;

    if (menu->title) {
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, x, y, "%s", menu->title);
        y += 30;
    }

    for (int i = 0; i < menu->itemCount; i++) {
        const char* prefix = (i == menu->selectedIndex) ? "> " : "  ";
        rdpq_text_printf(NULL, FONT_BUILTIN_DEBUG_MONO, x, y + i * menu->itemSpacing,
            "%s%s", prefix, menu->items[i].label);
    }
}

#endif // MENU_UI_H
