// One picture of somebody whose joints are known, for tools/learn.py to learn from: what src/glance.c looks at, by that very code, and
// what it should say. They lie one after another in a file, as GitHub's machine has them in its memory: its lowest byte first.

#ifndef TOOLS_SAMPLE_H
#define TOOLS_SAMPLE_H

#include <stdbool.h>
#include <stdint.h>

#include "../src/glance.h"

typedef enum { SAMPLE_DRAWN, SAMPLE_REAL } SampleSource;

typedef struct {
	// GlanceView's planes: the first times 255, the second times 127, the third times 255.
	uint8_t seen[GLANCE_CELLS];
	int8_t nearer[GLANCE_CELLS];
	uint8_t unsaid[GLANCE_CELLS];
	float extra[GLANCE_EXTRAS];
	// Where each joint is from the middle, metres, and 1 where that is known, else 0.
	float joint[JOINTS][3];
	float known[JOINTS];
	// Which way they face by their joints (glance_facing), radians to their own right from -pi to pi, and 1 if that is known, else 0; and how
	// big they are against somebody of 1.75 m, 0 if that isn't known.
	float turned, turned_known;
	float size;
	// Drawn or real; who it is, so that nobody is both learnt from and tried on; and what they do, for whoever makes the samples to say.
	uint32_t source, who, what;
} Sample;

_Static_assert(sizeof(Sample) == 3 * GLANCE_CELLS + 4 * (GLANCE_EXTRAS + 4 * JOINTS + 6), "no gaps in it");

// Takes down what is looked at.
void sample_look(const GlanceView *view, Sample *sample);
// And what is known of them, their joints as the room has them, and which way they face by those; `known` is NULL if all are.
void sample_tell(const GlanceView *view, const Vec joint[JOINTS], const bool *known, Sample *sample);

#endif
