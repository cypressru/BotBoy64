#ifndef SPLASH_H
#define SPLASH_H

#include <stdbool.h>

// Menu fades in from black when set
extern bool menuStartWithFadeIn;

void init_splash_scene(void);
void update_splash_scene(void);
void draw_splash_scene(void);
void deinit_splash_scene(void);

#endif
