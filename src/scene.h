// What the Kinect would see of someone in a room, for trying the tracker without a sensor: the figure in any of its poses,
// in other proportions than the tracker expects, before a wall and on a floor, seen by a lens of the sensor's own and in
// its own steps, with its usual troubles. What it stands in is the ground truth to hold a tracker to. No xsdk call in it.

#ifndef APP_SCENE_H
#define APP_SCENE_H

#include <stdbool.h>
#include <stdint.h>

#include "depth.h"
#include "figure.h"
#include "vec.h"

typedef struct {
	// The lens: metres above the floor, and radians it looks down.
	float high, down;
	// Where the figure's own middle of the floor is: metres before the sensor, metres to the player's right; and how far
	// the player has turned to their right, radians.
	float away, aside, turned;
	// Against figure.c's person of 1.75 m: the whole, then the trunk's, the arms' and the legs' length; and how stout.
	float tall, trunk, arms, legs, stout;
	// The wall behind, metres from the sensor, and whether a sofa stands before it.
	float wall;
	bool sofa;
	// The room alone.
	bool nobody;
	// The sensor's troubles: noise, ragged edges, the shadow beside what stands before something else, places that send
	// nothing back, hair above all.
	bool troubles;
	uint32_t seed;
} Scene;

// Someone of 1.75 m, 2.6 m off, before a wall at 3.8 m; the sensor at 0.9 m, looking down a little.
void scene_usual(Scene *scene);
// The figure as it stands in the room: metres, x to the player's right, y up from the floor, z towards the sensor, which
// stands at 0; a mirror's view, like figure.h's.
void scene_place(const Scene *scene, const Skeleton *figure, Skeleton *placed);
// The small depth picture of it (src/depth.h), and which places show the player, if `player` is given.
void scene_see(const Scene *scene, const Skeleton *placed, uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS], bool *player);
// The way up in the sensor's own directions (src/depth.h), as its accelerometer gives it.
Vec scene_up(const Scene *scene);

#endif
