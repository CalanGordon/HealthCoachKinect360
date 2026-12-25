// What a frame is made of: a list of flat shapes and lettering, in pixels of a 1280 by 720 screen, that
// src/draw_console.c gives the GPU and tests/preview.c draws into a picture on GitHub's machine. A shape's edge fades
// out over one pixel, which is what smooths it. No xsdk call in it.

#ifndef APP_DRAW_H
#define APP_DRAW_H

#include <stdbool.h>
#include <stdint.h>

#include "font.h"

enum {
	DRAW_WIDTH = 1280,
	DRAW_HEIGHT = 720,
	DRAW_CORNERS_MAX = 60000,
	DRAW_LETTERS_MAX = 16000,
	DRAW_COMMANDS_MAX = 512,
	// A list may have one picture of so many dots.
	DRAW_PICTURE_WIDTH = 320,
	DRAW_PICTURE_HEIGHT = 240,
	// And a small one besides, whose rows begin so many dots apart, as the GPU wants them to.
	DRAW_SMALL_WIDTH = 160,
	DRAW_SMALL_HEIGHT = 120,
	DRAW_SMALL_PITCH = 192,
	DRAW_SMALL_DOTS = DRAW_SMALL_HEIGHT * DRAW_SMALL_PITCH,
	// The corners a hull may have.
	DRAW_HULL_MAX = 128,
};

// A triangle's corner: pixels from the top left, and a colour, 0xAARRGGBB.
typedef struct {
	float x, y;
	uint32_t argb;
} DrawCorner;

// A letter's, or one of what the picture lies on: pixels, and where that is in the lettering or the picture, 0 to 1 each way.
typedef struct {
	float x, y;
	float u, v;
} DrawLetter;

// So many corners of triangles, three to each: of shapes, every corner in its own colour; of a colour's letters; or, in the
// list's letters too, of what the picture lies on. Of that a draw has the one part of its colours alone, red, green or blue, as
// the letters' shaders give the GPU one number a pixel; it is as opaque as `argb` is. The small picture is drawn likewise.
typedef enum {
	DRAW_SHAPES,
	DRAW_LETTERS,
	DRAW_RED,
	DRAW_GREEN,
	DRAW_BLUE,
	DRAW_SMALL_RED,
	DRAW_SMALL_GREEN,
	DRAW_SMALL_BLUE,
} DrawKind;

typedef struct {
	DrawKind kind;
	uint32_t first;
	uint32_t count;
	uint32_t argb;
} DrawCommand;

typedef struct {
	DrawCorner corners[DRAW_CORNERS_MAX];
	DrawLetter letters[DRAW_LETTERS_MAX];
	DrawCommand commands[DRAW_COMMANDS_MAX];
	uint32_t corner_count;
	uint32_t letter_count;
	uint32_t command_count;
	// The picture, 0x00RRGGBB a dot, or NULL; and its rows that are in use, from the first up to the one before the last. It
	// stays whoever's it is, and as it is until the list is drawn.
	const uint32_t *picture;
	uint32_t picture_first, picture_last;
	// The small one likewise, DRAW_SMALL_DOTS of them.
	const uint32_t *small;
	// Triangles that found no room.
	uint32_t dropped;
	// What everything added from here on is faded by, 0 to 1, and moved by, pixels.
	float alpha;
	float dx, dy;
} DrawList;

typedef struct {
	float x, y, r;
} DrawDisc;

typedef enum { DRAW_LEFT, DRAW_CENTRE, DRAW_RIGHT } DrawAlign;

void draw_start(DrawList *list);

uint32_t argb_mix(uint32_t from, uint32_t to, float share);
// The same colour, `share` as opaque.
uint32_t argb_fade(uint32_t argb, float share);
// Lighter above 1, darker below.
uint32_t argb_light(uint32_t argb, float light);

// Crisp where its sides are on whole pixels. `top` and `bottom` are the colours there.
void draw_rect(DrawList *list, float x, float y, float width, float height, uint32_t top, uint32_t bottom);
void draw_panel(DrawList *list, float x, float y, float width, float height, float radius, uint32_t top, uint32_t bottom);
void draw_outline(DrawList *list, float x, float y, float width, float height, float radius, float thickness,
	uint32_t argb);
void draw_disc(DrawList *list, float x, float y, float radius, uint32_t argb);
// Full in the middle, gone at the radius; squashed to `flat` of its height.
void draw_glow(DrawList *list, float x, float y, float radius, float flat, uint32_t argb);
// Part of a ring, clockwise from `from` to `to`, in turns from the top, with round ends.
void draw_arc(DrawList *list, float x, float y, float radius, float thickness, float from, float to, uint32_t argb);
void draw_line(DrawList *list, float x0, float y0, float x1, float y1, float width, uint32_t argb);
// The shape a rubber band around the discs makes, `argb` in its middle, lit from the upper left by `relief`, 0 for flat.
void draw_hull(DrawList *list, const DrawDisc *discs, uint32_t count, uint32_t argb, float relief);
// What lies between two lines of as many corners each, every corner in its own colour. Where all are clear nothing is drawn.
void draw_strip(DrawList *list, const DrawCorner *above, const DrawCorner *below, uint32_t count);
// A convex shape by its corners, in order.
void draw_shape(DrawList *list, const float (*points)[2], uint32_t count, uint32_t argb);
// Lays the picture over what lies between two lines of as many corners each; then, once all of it lies, draws it, `share` as
// opaque. Nothing else may be drawn in between.
void draw_picture_strip(DrawList *list, const DrawLetter *above, const DrawLetter *below, uint32_t count);
void draw_picture(DrawList *list, const uint32_t *picture, uint32_t first, uint32_t last, float share);
// The whole small picture over a rectangle, `share` as opaque. Not between those two either.
void draw_small(DrawList *list, const uint32_t *small, float x, float y, float width, float height, float share);

// One line, its baseline at y; returns its width.
float draw_text(DrawList *list, FontFace face, float x, float y, DrawAlign align, uint32_t argb, const char *utf8);
// The same, `scale` times the size, about its middle on the baseline.
void draw_text_scaled(DrawList *list, FontFace face, float x, float y, float scale, uint32_t argb, const char *utf8);
// Lines no wider than `width`, broken between words, each set to x as `align` says, the first baseline at y; returns the
// last one's. And how many lines that makes.
float draw_text_box(DrawList *list, FontFace face, float x, float y, float width, DrawAlign align, uint32_t argb,
	const char *utf8);
uint32_t draw_text_lines(FontFace face, float width, const char *utf8);

#endif
