// What the coach's screens have in common: their colours, buttons, chips and signs. No xsdk call in it.

#ifndef APP_UI_H
#define APP_UI_H

#include <stdbool.h>
#include <stdint.h>

#include "draw.h"

#define UI_TEXT 0xFFF4F7FBu
#define UI_SOFT 0xFFBAC5D6u
#define UI_DIM 0xFF8896ADu
#define UI_INK 0xFF0D1320u
#define UI_PANEL 0xFF1E2940u
#define UI_LINE 0xFF33415Eu
#define UI_REST 0xFF7DB2FFu
#define UI_GOOD 0xFF4FD8A0u
#define UI_WARN 0xFFFFC46Bu
#define UI_BAD 0xFFFF7A6Bu

// Televisions cut a little off each side: all that matters stays inside these.
enum {
	UI_LEFT = 64,
	UI_RIGHT = 1216,
	UI_TOP = 40,
	UI_HINTS_Y = 668,
};

typedef enum { UI_A, UI_B, UI_X, UI_Y, UI_START, UI_ACROSS, UI_UPRIGHT } UiButton;

typedef struct {
	UiButton button;
	const char *label;
} UiHint;

// The room behind it all, with a glow of a colour about a place.
void ui_background(DrawList *list, uint32_t accent, float x, float y);
// What the buttons do, along the bottom; returns where they end.
float ui_hints(DrawList *list, const UiHint *hints, uint32_t count);
// The same with their middle at x, on the line y.
void ui_hints_middle(DrawList *list, float x, float y, const UiHint *hints, uint32_t count);
// A word on a coloured ground, its left end at x, its baseline at y; returns its width.
float ui_pill(DrawList *list, float x, float y, uint32_t ground, uint32_t ink, const char *text);
// One line in the largest face, from the title's down, that is no wider than `width`.
void ui_fit(DrawList *list, float x, float y, float width, DrawAlign align, uint32_t argb, const char *text);
// A number and what it counts, on a panel.
void ui_tile(DrawList *list, float x, float y, float width, uint32_t accent, const char *number, const char *label);
// A small triangle pointing left, -1, or right, 1.
void ui_arrow(DrawList *list, float x, float y, float size, float way, uint32_t argb);
void ui_heart(DrawList *list, float x, float y, float size, uint32_t argb);
// The sensor's outline, `width` wide, about its middle.
void ui_kinect(DrawList *list, float x, float y, float width, uint32_t argb);
// A tick being drawn, 0 to 1 of it.
void ui_tick(DrawList *list, float x, float y, float size, float share, uint32_t argb);

// 0 to 1, gently at both ends.
float ui_ease(float t);

#endif
