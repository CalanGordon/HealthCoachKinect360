// Draws a frame's list into a picture on GitHub's machine, by the GPU's rules: a pixel takes a triangle that covers its
// middle, an edge two triangles share belongs to one of them, and colours blend by their alpha.

#ifndef TESTS_PICTURE_H
#define TESTS_PICTURE_H

#include <stdint.h>

#include "../src/draw.h"

typedef struct {
	uint8_t pixels[DRAW_HEIGHT][DRAW_WIDTH][3];
} Picture;

void picture_clear(Picture *picture, uint32_t argb);
void picture_draw(Picture *picture, const DrawList *list);

#endif
