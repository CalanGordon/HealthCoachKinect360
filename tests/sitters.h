// Somebody drawn who sits (src/scene.h), for several of the tests: on a chair or a sofa, or two of them behind a low table.

#ifndef TESTS_SITTERS_H
#define TESTS_SITTERS_H

#include "../src/figure.h"
#include "../src/scene.h"

// From which second to which somebody waves.
typedef struct {
	float from, to;
} Waves;

// On a seat so high, metres, somebody so tall: leaning back a little, the thighs level, the shins upright and the hands on the
// thighs.
void sitters_pose(float seat, float tall, Pose *pose);
// They raise an arm beside their head and wave with it; the rest of them leans a little the other way meanwhile, as it does.
void sitters_wave(float seconds, Waves waves, int side, Pose *pose);

// The room of two on a sofa behind a low table with bottles and boxes on it, which hide the most of them. The sensor stands low
// and looks up a little, so that no floor is to be seen.
void sitters_room(Scene *scene);
// The two of them there: the player on the picture's left, whose pose is given, and somebody a little taller on its right. Both
// lean from one side to the other by so much, radians, as whoever sits for long does.
void sitters_two(Scene *scene, float seconds, Waves player, Waves other, float leans, Pose *pose);

#endif
