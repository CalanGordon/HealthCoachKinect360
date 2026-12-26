// Stands in for the net (src/think.c) where a test wants it: a glance made of where the joints truly are, off by as much as a small net's
// is, or none at all. So what goes by the glance can be tried without a net, and a fault of its own be told from one of the net's.
// Whoever links this has the linker put it before glance_think (-Wl,--wrap=glance_think).

#ifndef TESTS_PRETEND_H
#define TESTS_PRETEND_H

#include "../src/glance.h"
#include "../src/scene.h"

typedef enum { GLANCE_NONE, GLANCE_PRETENDED, GLANCE_NET, GLANCE_KINDS } GlanceKind;

const char *glance_kind_name(GlanceKind kind);
// Which one the environment asks for: GLANCE=none, pretended or net, or else `otherwise`.
GlanceKind glance_kind(GlanceKind otherwise);
// From now on, and for somebody else: `seed` is where it errs.
void pretend_start(GlanceKind kind, uint32_t seed);
// Where the joints of whoever is in the next picture truly are, in the room, and how big they are.
void pretend_see(const Vec joint[JOINTS], float size);

// Dresses somebody in what the tracker lost its way in at a home: a wide top that reaches down to the middle of the thighs, and wide
// trousers.
void dress_wide(Scene *scene);

#endif
