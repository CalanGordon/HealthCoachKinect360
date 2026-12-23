// The figure on the screen, showing one move and then another: it goes over from pose to pose and glides to where each
// screen wants it, so it is the same one person all along. No xsdk call in it.

#ifndef APP_STAGE_H
#define APP_STAGE_H

#include <stdbool.h>
#include <stdint.h>

#include "draw.h"
#include "figure.h"
#include "moves.h"

typedef struct {
	bool started;
	// The move it shows, and for how long it has, seconds.
	MoveId move;
	int side;
	double shown;
	// How it stands and is looked at now, and as the move before was left.
	Skeleton now, before;
	float yaw, zoom;
	float yaw_before, zoom_before;
	// Where the middle of the floor under it is on the screen, and the pixels to a metre; and where they're going.
	float x, y, scale;
	float to_x, to_y, to_scale;
	uint32_t shirt, to_shirt;
	// What lies around it, and how much of that is there, 0 to 1.
	MoveId scene;
	float scene_share;
} Stage;

// Shows a move, going over to it from the one before; nothing if it is that one already.
void stage_show(Stage *stage, MoveId move, int side);
// Where to be, and in which shirt: at once if it was nowhere yet or `now`.
void stage_aim(Stage *stage, float x, float y, float scale, uint32_t shirt, bool now);
void stage_pass(Stage *stage, double seconds);
void stage_draw(const Stage *stage, DrawList *list);

#endif
