// Somebody drawn who does whatever the coach shows, a little behind them, for trying out everything that comes after the
// Kinect's camera without one: on GitHub's machine, and on the console, where the live link asks for it
// (src/player_watch.h). No xsdk call in it.

#ifndef APP_FILM_H
#define APP_FILM_H

#include <stdbool.h>
#include <stdint.h>

#include "depth.h"
#include "figure.h"
#include "moves.h"
#include "scene.h"

typedef struct {
	// The room and who is in it, which may be changed at any time.
	Scene scene;
	// How far they go of the coach's way, 1 for all of it.
	float far;
	MoveId move;
	int side;
	// Seconds since they were shown the move, and how many they take to go over to it; how they stood before it, and stand
	// now, on their own floor; and how far they had turned.
	double shown, over;
	Skeleton before, now;
	float turned_before;
	// How far they stand turned to their own right from where the coach would have them, radians; may be changed at any time.
	float faces;
	// Since how many seconds they have been there.
	double there;
	uint32_t pictures;
} Film;

// Somebody of 1.86 m, 2.7 m off, who stands there, and sways a little as everybody does.
void film_start(Film *film);
// Has them do a move, or stand if it is MOVE_NONE; nothing if that is what they do.
void film_show(Film *film, MoveId move, int side);
// The picture `passed` seconds after the last one, and the figure as it stands in the room (src/scene.h); or only that.
void film_next(Film *film, double passed, uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS], Skeleton *placed);
void film_step(Film *film, double passed, Skeleton *placed);
// How many repetitions of the move they have done, those begun as fractions.
float film_reps(const Film *film);

#endif
