// Frame time graph for debugging. Toggle with C-Left.

#ifndef PERF_GRAPH_H
#define PERF_GRAPH_H

#include <libdragon.h>
#include <stdbool.h>
#include <stdint.h>

#define PERF_GRAPH_WIDTH 64  // Samples shown
#define PERF_GRAPH_HEIGHT 40  // Pixels
#define PERF_GRAPH_TARGET_US 33333  // 30 FPS

void perf_graph_init(void);

// Call once per frame with the get_ticks() delta
void perf_graph_record(uint32_t frameTimeUs);

void perf_graph_toggle(void);

bool perf_graph_enabled(void);

// graphX, graphY: bottom-left corner (default 10, 234)
void perf_graph_draw(int graphX, int graphY);

// Toggle + record in one call
void perf_graph_update(bool cLeftHeld, uint32_t frameTimeUs);

#endif // PERF_GRAPH_H
