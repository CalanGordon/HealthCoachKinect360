// What the Kinect sees and what the coach makes of it, as a picture to look at: everything by how far off it is, and whoever
// stands there with each part of them that is told apart in a colour of its own, a box around them and their joints. The
// tracker's thread makes it of the picture it has just been through (src/outline.h, src/follow.h), and the coach's screens draw
// it. It claims no more than the tracker knows: what is only supposed is marked as that. It is made of distances alone, never of
// the colour camera's picture. No xsdk call in it.

#ifndef APP_SIGHT_H
#define APP_SIGHT_H

#include <stdbool.h>
#include <stdint.h>

#include "draw.h"
#include "follow.h"
#include "mirror.h"
#include "outline.h"

// What is known of whoever is there.
typedef enum {
	// No picture was made of it, as nobody wanted one, or it hasn't been settled yet.
	SIGHT_OFF,
	// It sees next to nothing: something covers it, or it is only beginning.
	SIGHT_DARK,
	// Nobody, in a room that is still being learnt; and in one that is known.
	SIGHT_LEARNING,
	SIGHT_NOBODY,
	// Something or somebody has come before the player.
	SIGHT_HIDDEN,
	// What has a person's shape, but hasn't moved yet; whoever has, but whose limbs aren't made out; and a person, limbs and all.
	SIGHT_SOMETHING,
	SIGHT_SOMEBODY,
	SIGHT_PERSON,
	SIGHT_FOUNDS,
} SightFound;

// How well it is known where something is: not at all; supposed, as the sensor doesn't see it; or seen.
typedef enum { SURE_NOT, SURE_GUESSED, SURE_SEEN } SightSure;

// What a place of the picture shows; from SPOT_PLAYER on it is the player's, and what is over that is which part of them
// (src/follow.h).
enum {
	SPOT_SILENT,
	SPOT_ROOM,
	SPOT_FLOOR,
	// Somebody else.
	SPOT_OTHER,
	SPOT_PLAYER,
	SPOTS = SPOT_PLAYER + PARTS,
	// The steps of the colours' tables: of 16 mm from the lens on, and of as much nearer and farther than the player's middle.
	SIGHT_FARS = 512,
	SIGHT_NEARS = 64,
	SIGHT_COLOURS = SPOT_PLAYER * SIGHT_FARS + PARTS * SIGHT_NEARS,
};

// What one picture comes to. Its dots lie as a mirror would have them, one for each place of the small depth picture
// (src/depth.h), and what is measured in dots counts from its upper left corner.
typedef struct {
	SightFound found;
	// Whether somebody else is there, too; and how far off the player is, metres, in steps of 10 cm, 0 if there is none.
	bool other;
	float away;
	// How well each part of the player is known; [PART_NONE] is of no use.
	SightSure part[PARTS];
	// Where their joints are, which may be beyond the picture's edges.
	SightSure joint[JOINTS];
	float x[JOINTS], y[JOINTS];
	// The box around what is seen of them: left, top, right and bottom, all 0 if there is nothing.
	float box[4];
	// 0x00RRGGBB each, in rows as src/draw.h's small picture has them.
	uint32_t dots[DRAW_SMALL_DOTS];
} Sight;

typedef struct {
	// Of each place: what it is taken for, and what it seemed to be in the last picture that said something of it; how far off it
	// was then, millimetres; and for how many pictures on end it has said nothing.
	_Alignas(16) uint8_t spot[OUTLINE_PLACES];
	_Alignas(16) uint8_t seems[OUTLINE_PLACES];
	_Alignas(16) uint16_t mm[OUTLINE_PLACES];
	_Alignas(16) uint8_t quiet[OUTLINE_PLACES];
	// How surely each joint is seen, 0 to 1, smoothed, and whether it counts as seen; and how much of each limb shows, 1 for as
	// much as it takes, smoothed as well, and whether that is enough.
	float sure[JOINTS];
	bool shown[JOINTS];
	float shows[PARTS];
	bool enough[PARTS];
	// The follower's pictures up to the last one; how well the figure has fitted lately, by pictures in which it did; and whether
	// whoever is there has shown that they are no piece of furniture.
	uint32_t followed;
	uint32_t fitted;
	bool person;
	// What is told, and in how many pictures on end it has been otherwise; and the same of somebody else.
	SightFound found;
	uint32_t otherwise;
	bool other;
	uint32_t other_for;
	float away;
	float box[4];
	// The colours: of what isn't the player's by how far off it is, and of the player's parts by how much nearer than their middle.
	// And the same as one list, in which all of them come once more after that, as dark as at an edge.
	union {
		struct {
			uint32_t far[SPOT_PLAYER][SIGHT_FARS];
			uint32_t near[PARTS][SIGHT_NEARS];
		};
		uint32_t colours[2 * SIGHT_COLOURS];
	};
} SightMaker;

void sight_start(SightMaker *maker);
// `mm` is the picture that `outline` has just taken and `follower` has followed.
void sight_make(SightMaker *maker, const uint16_t mm[OUTLINE_PLACES], const Outline *outline, const Follower *follower, Sight *sight);

// The colour of the room so far off, millimetres, and of a part of the player, 0xFFRRGGBB.
uint32_t sight_far(float mm);
uint32_t sight_colour(uint32_t part);
// "Left arm", for the screen; "person", for the state and the log.
const char *sight_part_name(uint32_t part);
const char *sight_found_name(SightFound found);

// Where one of src/mirror.h's bones begins and ends in the picture, x and y of each, cut off at the picture's edges; false if
// nothing of it is to be drawn.
bool sight_bone(const Sight *sight, uint32_t bone, float line[4], SightSure *sure);
// The picture with its upper left corner at x, y, and over it the box, in a colour, and the bones, `thick` wide: whole where they
// are seen, dotted where they are only supposed.
void sight_draw(DrawList *list, const Sight *sight, float x, float y, float width, float thick, uint32_t box_argb);
// The colours from near to far as a bar, with a mark at `away` metres, if that isn't 0.
void sight_draw_bar(DrawList *list, float x, float y, float width, float height, float away);
// Where on that bar so many metres are, 0 to 1.
float sight_along(float metres);

#endif
