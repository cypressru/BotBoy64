#include "qr_display.h"
#include "qrcodegen.h"
#include <libdragon.h>
#include <rdpq.h>

// Cap at version 6 to keep the buffers small (134 chars at medium ECC)
#define QR_MAX_VERSION 6
#define QR_BUFFER_SIZE qrcodegen_BUFFER_LEN_FOR_VERSION(QR_MAX_VERSION)

static uint8_t qrTempBuffer[QR_BUFFER_SIZE];
static uint8_t qrCodeBuffer[QR_BUFFER_SIZE];
static bool qrValid = false;
static int qrSize = 0;

void qr_display_init(void) {
    qrValid = qrcodegen_encodeText(
        QR_REWARD_URL,
        qrTempBuffer,
        qrCodeBuffer,
        qrcodegen_Ecc_MEDIUM,  // ~15% error correction
        1,  // min version
        QR_MAX_VERSION,  // max version
        qrcodegen_Mask_AUTO,
        true  // boost ECC if it still fits
    );

    if (qrValid) {
        qrSize = qrcodegen_getSize(qrCodeBuffer);
        debugf("QR code generated: %dx%d modules\n", qrSize, qrSize);
    } else {
        debugf("ERROR: Failed to generate QR code for reward URL\n");
    }
}

void qr_display_free(void) {
    qrValid = false;
    qrSize = 0;
}

bool qr_display_is_valid(void) {
    return qrValid;
}

int qr_display_get_size(void) {
    return qrSize;
}

void qr_display_draw(int x, int y, int pixelSize) {
    if (!qrValid || qrSize == 0) return;

    // Includes a 1-module quiet zone
    int totalSize = (qrSize + 2) * pixelSize;

    // Quiet zone
    rdpq_set_mode_fill(RGBA32(255, 255, 255, 255));
    rdpq_fill_rectangle(x, y, x + totalSize, y + totalSize);

    rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));

    for (int qy = 0; qy < qrSize; qy++) {
        for (int qx = 0; qx < qrSize; qx++) {
            if (qrcodegen_getModule(qrCodeBuffer, qx, qy)) {
                // +1 for the quiet zone
                int px = x + (qx + 1) * pixelSize;
                int py = y + (qy + 1) * pixelSize;
                rdpq_fill_rectangle(px, py, px + pixelSize, py + pixelSize);
            }
        }
    }
}
