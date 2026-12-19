#ifndef QR_DISPLAY_H
#define QR_DISPLAY_H

#include <stdbool.h>

// Builds the QR code for QR_REWARD_URL
void qr_display_init(void);

void qr_display_free(void);

// x, y: top-left. pixelSize: screen pixels per module, 2-4 looks fine.
void qr_display_draw(int x, int y, int pixelSize);

bool qr_display_is_valid(void);

// Modules per side
int qr_display_get_size(void);

#define QR_REWARD_URL "https://psyops.studio/games/botboy64/reward/"

#endif // QR_DISPLAY_H
