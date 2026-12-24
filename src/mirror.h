// The player as a mirror would show them: the skin that the Kinect's depth picture has of them, lit from the upper left like
// the coach's figure, and their joints over it. The tracker's thread makes it of a picture, and the coach's screens draw it
// as often as they like. No xsdk call in it.

#ifndef APP_MIRROR_H
#define APP_MIRROR_H

#include <stdbool.h>
#include <stdint.h>

#include "draw.h"
#include "follow.h"
#include "outline.h"
#include "vec.h"

// A place of the skin in the room (src/outline.h); how bright the light makes it; and how surely it is the player's, which
// falls off about the edges. 255 is all of it.
typedef struct {
	Vec at;
	uint8_t light;
	uint8_t solid;
} MirrorPoint;

typedef struct {
	// The part of the depth picture that has the player in it, places across and down, and a point for each, row by row.
	uint32_t columns, rows;
	// Which of its places looks the way the view does. Drawn from there outwards, nothing is painted over by what is behind it.
	uint32_t column, row;
	// How far apart neighbours are, metres, and how many places show. Both stay as they were until they have changed by more
	// than a little, so that the skin isn't drawn now finer and now coarser.
	float apart, shown;
	MirrorPoint points[OUTLINE_PLACES];
} Mirror;

typedef struct {
	// Of each place of the picture: how surely it is the player's, 0 to 1, and how far off, millimetres, both smoothed over
	// their neighbours and a little over time.
	float solid[OUTLINE_PLACES];
	float far[OUTLINE_PLACES];
	// What of it the last picture had in use: columns and rows from the first up to the last, and not beyond.
	uint32_t first_column, last_column, first_row, last_row;
	// Mirror's, as the last one had them.
	float apart, shown;
	// Room to work in.
	float share[OUTLINE_PLACES];
	float sum[OUTLINE_PLACES];
} MirrorMaker;

void mirror_start(MirrorMaker *maker);
// From the picture that `outline` has just taken.
void mirror_make(MirrorMaker *maker, const Outline *outline, Mirror *mirror);

// Where it is drawn: the place on the screen of a place on the room's floor, and the pixels to a metre. The room is looked
// at as the coach's figure is, a little from above.
typedef struct {
	float x, y, scale;
	Vec centre;
} MirrorView;

void mirror_place(const MirrorView *view, Vec at, float *x, float *y);
// The skin in a colour. It is drawn in coarser pieces where it would take more than about `triangles_most`.
void mirror_draw(DrawList *list, const Mirror *mirror, const MirrorView *view, uint32_t argb, uint32_t triangles_most);
// The bones and joints, `width` wide: in `argb` those that the sensor sees, faintly those that are only supposed.
void mirror_draw_bones(DrawList *list, const Body *body, const MirrorView *view, float width, uint32_t argb);
// The shadow that somebody casts on the floor.
void mirror_draw_shadow(DrawList *list, const Body *body, const MirrorView *view);

#endif
