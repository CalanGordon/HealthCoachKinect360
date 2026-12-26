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

enum {
	// Two dots each way for each place of the depth picture.
	MIRROR_DOTS_ACROSS = 2 * DEPTH_COLUMNS,
	MIRROR_DOTS_DOWN = 2 * DEPTH_ROWS,
};

typedef struct {
	// The part of the depth picture that has the player in it: where it begins, places across and down, and a point for each,
	// row by row.
	uint32_t first_column, first_row;
	uint32_t columns, rows;
	// Which of its places looks the way the view does. Drawn from there outwards, nothing is painted over by what is behind it.
	uint32_t column, row;
	// How far apart neighbours are, metres, and how many places show. Both stay as they were until they have changed by more
	// than a little, so that the skin isn't drawn now finer and now coarser.
	float apart, shown;
	_Alignas(16) MirrorPoint points[OUTLINE_PLACES];
	// The player's own colours, which src/skin.c puts there. How much of them shows, 0 to 1, comes and goes slowly, even while a
	// single picture is without. Where it is `coloured` there is one for each point, 0x00RRGGBB, and a finer picture of them to
	// be laid over the skin, by the places of the whole depth picture.
	float own;
	bool coloured;
	uint32_t rgb[OUTLINE_PLACES];
	uint32_t dots[MIRROR_DOTS_DOWN * MIRROR_DOTS_ACROSS];
} Mirror;

typedef struct {
	// Of each place of the picture: how surely it is the player's, 0 to 1, and how far off, millimetres, both smoothed over
	// their neighbours and a little over time.
	_Alignas(16) float solid[OUTLINE_PLACES];
	_Alignas(16) float far[OUTLINE_PLACES];
	// What of it the last picture had in use: columns and rows from the first up to the last, and not beyond.
	uint32_t first_column, last_column, first_row, last_row;
	// Mirror's, as the last one had them.
	float apart, shown;
	// Room to work in: for the picture and two more rows above it and below, which stay empty.
	_Alignas(16) float share[OUTLINE_PLACES + 4 * DEPTH_COLUMNS];
	_Alignas(16) float sum[OUTLINE_PLACES + 4 * DEPTH_COLUMNS];
} MirrorMaker;

void mirror_start(MirrorMaker *maker);
// From the picture that `outline` has just taken.
void mirror_make(MirrorMaker *maker, const Outline *outline, Mirror *mirror);

// Where it is drawn: the place on the screen of a place on the room's floor, and the pixels to a metre. The room is looked
// at as the coach's figure is, a little from above. `pale` leaves the player's own colours out.
typedef struct {
	float x, y, scale;
	Vec centre;
	bool pale;
} MirrorView;

// The bones between the joints: the two joints of each (src/follow.h).
enum { MIRROR_BONES = 17 };
extern const uint8_t mirror_bones[MIRROR_BONES][2];

void mirror_place(const MirrorView *view, Vec at, float *x, float *y);
// The skin in a colour, or in the player's own. It is drawn in coarser pieces where it would take more than about
// `triangles_most`.
void mirror_draw(DrawList *list, const Mirror *mirror, const MirrorView *view, uint32_t argb, uint32_t triangles_most);
// The bones and joints, `width` wide: in `argb` those that the sensor sees, faintly those that are only supposed.
void mirror_draw_bones(DrawList *list, const Body *body, const MirrorView *view, float width, uint32_t argb);
// The shadow that somebody casts on the floor.
void mirror_draw_shadow(DrawList *list, const Body *body, const MirrorView *view);

#endif
