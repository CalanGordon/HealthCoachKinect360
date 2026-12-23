// Draws a frame's list on the console, with two shader pairs of xsdk's own (third_party/xsdk).

#ifndef APP_DRAW_CONSOLE_H
#define APP_DRAW_CONSOLE_H

#include <stdbool.h>

#include "draw.h"

// After xsdk_gpu_open. False, and said in the log, if something it needs couldn't be had.
bool draw_open(void);
// Between a frame's xsdk_gpu_set_target and its resolve, once a frame.
void draw_play(const DrawList *list, uint32_t width, uint32_t height);
void draw_close(void);

#endif
