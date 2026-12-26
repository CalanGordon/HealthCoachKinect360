// Who stands before the Kinect: the floor, the room without anyone in it, and which places of a depth picture show the
// player, with what can be measured of a player without telling one limb from another. No xsdk call in it.
//
// All of it is in the room's own directions: metres, x to the player's right, y up from the floor and z towards the
// sensor, which stands at 0. That is a mirror's view, as src/figure.h draws it.

#ifndef APP_OUTLINE_H
#define APP_OUTLINE_H

#include <stdbool.h>
#include <stdint.h>

#include "depth.h"
#include "heads.h"
#include "vec.h"

enum {
	OUTLINE_PLACES = DEPTH_ROWS * DEPTH_COLUMNS,
	OUTLINE_SILENT = UINT16_MAX,
	OUTLINE_LIMBS = 15,
	// The groups of places that are something that has come to stand before the room, or looks like a person and has been there from
	// the first; and those of somebody else who has come.
	OUTLINE_THING = UINT16_MAX - 2,
	OUTLINE_SOMEBODY = UINT16_MAX - 1,
};

// A limb, or a part of the trunk: the line through it, and how far the skin is from that.
typedef struct {
	Vec from, to;
	float thick;
} OutlineLimb;

// How it is known where the floor is: it is only supposed; it is as far under the player's head as somebody of middling
// height is tall; it is under their feet; it is as far below the lens as it was seen to be while the sensor stood where it stands, before
// that was tilted; or it is seen.
typedef enum {
	FLOOR_SUPPOSED,
	FLOOR_BY_HEAD,
	FLOOR_BY_FEET,
	FLOOR_KEPT,
	FLOOR_SEEN,
} FloorKnown;

// What is known of the place where somebody sits: nobody has sat there; they do, as far as is known; or they have got up.
typedef enum {
	SEAT_NONE,
	SEAT_TAKEN,
	SEAT_LEFT,
} SeatKnown;

typedef struct {
	// The room's directions as the sensor has them (src/depth.h), each 1 long: the player's right, up, and away from the
	// sensor. The lens above the floor, metres, and how that is known; and for how many pictures on end the player has been seen to
	// reach below it, or to float.
	Vec right, up, away;
	float high;
	FloorKnown floor;
	uint32_t under;
	// How far below the lens the lowest is that much of the room has been seen at, metres, or 0: the floor is no higher. And how far above it
	// the player reaches as a rule; and whether they go on beyond the picture's edge there, 0 for no, or in how many more pictures their top has
	// to be seen up there until they don't.
	float lowest;
	float reached;
	float reached_late;
	uint32_t over_for;
	// How far below the lens the soles of whoever stands there are by the figure that is followed, metres; in how many pictures on end it has
	// told so; and whether they are much smaller by it than their head supposes.
	float soles;
	uint32_t soles_for;
	bool small;
	// How high the lens was seen to be while the sensor stood still for long, metres, or 0 if that isn't known, or it has been carried since;
	// and for how many pictures it has, up to as many as that takes.
	float stood_at;
	uint32_t stood_for;
	// Whether the sensor is just being turned, or shaken, which whoever hands the pictures on tells: whatever stands in the room seems
	// to sway then.
	bool turns;

	// The last picture, millimetres; where each of its places is, for those that say something; and 1 for the player's.
	_Alignas(16) uint16_t mm[OUTLINE_PLACES];
	_Alignas(16) float x[OUTLINE_PLACES], y[OUTLINE_PLACES], z[OUTLINE_PLACES];
	_Alignas(16) uint8_t player[OUTLINE_PLACES];
	uint32_t count;
	// What each place has shown lately, millimetres, and for how many pictures, but for a few in which it said something else.
	_Alignas(16) uint16_t kept[OUTLINE_PLACES];
	_Alignas(16) uint8_t stays[OUTLINE_PLACES];

	// Whether somebody is there, and since how many pictures nobody has been; since how many whoever it is has been the player,
	// and has shown no sign of life; by how much they have swayed since they moved last, millimetres nearer, and had when they
	// last swayed another way; and whether they ever moved or swayed, which a piece of furniture never does.
	bool seen;
	uint32_t unseen;
	uint32_t since, still;
	float sways, swayed;
	bool alive;
	// Whether nothing but a head tells of them: a bear has one too, and seems to stir when somebody nudges the sensor, and so does the
	// back of a chair that turns. Only an arm shows that such a one lives, or that much of them moves.
	bool by_head;
	// Whether they came into the room on their feet, rather than were there when it was first seen, as its furniture is, or were
	// put there; whether they have been on their feet since they became the player; and for how many pictures, less those without,
	// somebody else has been there who is more likely to be the player than they are.
	bool came;
	bool upright;
	uint32_t rival;
	// Whether they sit, as far as is known; whether whoever didn't come in has been looked at for that, and is on their feet; and whether they
	// sat there while somebody else was the player. In how many looks for heads on end there has been no more of them above a table than
	// there is of whoever sits.
	bool sits, on_feet, sat_there;
	// Whether the coach is low down, at a wall or on the mat, and whoever goes down behind a table does the same: that is for whoever looks to
	// say, before each picture.
	bool coach_low;
	uint32_t sank;
	// And in how many on end so much of them has been seen as of nobody who sits, though no face.
	uint32_t towers;
	// Of whoever sits: the head, in the picture, and the skin of it in the room; and which share of their limbs is hidden as a rule, if
	// they do or their legs are. Where the skin of the head is as a rule of whoever sits or sat there last, and whether they still do.
	Head head;
	Vec face;
	float hides;
	Vec seat;
	SeatKnown seat_known;
	// How high the player's top was a moment ago, metres; and whether it has come down at once since they got up from a seat, as when what
	// was seen of them is parted from that, and hasn't been up again.
	float topped;
	bool fell;
	// Of the player: the skin that shows, square metres; its middle; the box around it; the highest and the lowest of it, but
	// for a stray place or two; and whether that is where the picture's upper edge or its lower one cuts them off.
	float area;
	Vec middle;
	Vec least, most;
	float top, low;
	bool top_cut, low_cut;
	// The picture's columns they are in, from the first to the last. Whether what begins right below them is what they stand on. If it is
	// something else, as a table is that they stand behind, they don't end there, and it tells nothing of where the floor is: for how many
	// pictures, less those without, that has been so. And for how many of these it has been furniture nearer than they are, and nobody who only
	// passes; and whether their legs are behind it, as it has for a while, and is as high as that.
	uint32_t first, last;
	bool stands;
	uint32_t legs_hidden_for;
	uint32_t behind_for;
	bool legs_hidden;
	// The skin that shows of them as a rule, square metres.
	float usual;

	// Where their limbs were in the last picture, if that is known; and which share of those is hidden by somebody or something that
	// has come before them, 0 to 1, or by furniture if hardly any of them is left to see; and for how many pictures on end much of them
	// has been.
	OutlineLimb limb[OUTLINE_LIMBS];
	uint32_t limbs;
	float hidden;
	uint32_t hidden_for;

	// The room without anyone, millimetres, 0 where it isn't known yet and OUTLINE_SILENT where the sensor says nothing of
	// it; what may take its place, and since how many pictures it has stood there; and for how many on end nothing has been
	// said. Of the player's places `next` is what they were when the player was last seen to move.
	_Alignas(16) uint16_t room[OUTLINE_PLACES];
	_Alignas(16) uint16_t next[OUTLINE_PLACES];
	_Alignas(16) uint16_t stood[OUTLINE_PLACES];
	_Alignas(16) uint8_t silent[OUTLINE_PLACES];
	uint32_t pictures;

	// 1 for the places of others who sit there and were found by their heads, how many there are, and for how many pictures on end
	// none of them has been seen; and the heads that are watched, as long as the player isn't somebody on their feet.
	_Alignas(16) uint8_t other[OUTLINE_PLACES];
	uint32_t others;
	uint32_t others_unseen;
	Heads heads;

	// Which group of neighbouring places each belongs to, 0 for none, and room to find them.
	_Alignas(16) uint16_t group[OUTLINE_PLACES];
	_Alignas(16) uint16_t queue[OUTLINE_PLACES];
	// Whether the last picture said next to nothing, as when something covers the lens. It was passed over then: `mm`, `player` and
	// `group` are those of one before.
	bool dark;
} Outline;

void outline_start(Outline *outline);
// Where the player's limbs were in the last picture, before the next is taken: `count` of them, 0 if nobody knows.
void outline_expect(Outline *outline, const OutlineLimb *limbs, uint32_t count);
// Before the next picture: how far below the lens their soles were in the last one by the figure that is followed, metres, or 0 if it can't
// tell. The floor is there where the room, their head and their feet say nothing of it.
void outline_stands(Outline *outline, float soles);
// Takes the next picture (src/depth.h), with the way up in the sensor's own directions, as its accelerometer has it.
// Returns whether a player is seen.
bool outline_take(Outline *outline, const uint16_t mm[OUTLINE_PLACES], Vec up);
// The sensor has been tilted: the room and the floor are to be learnt again, but the player is who they were, and the lens as high as it
// stood.
void outline_forget_room(Outline *outline);
// One picture all by itself, of which it is known how high the lens stands and which places show the player: for pictures that no others
// came before (tools/).
void outline_given(Outline *outline, const uint16_t mm[OUTLINE_PLACES], Vec up, float high, FloorKnown floor,
	const bool player[OUTLINE_PLACES]);
// It has been carried, and may stand higher or lower now: how high tells only what is seen from now on.
void outline_carried(Outline *outline);

// The way from the lens through a place of the picture, metres in the room for every millimetre that the place is off: what all
// places of its column have in common and what those of its row have, added. That many times this way, and up by the lens's height,
// is where the place is.
typedef struct {
	_Alignas(16) float x[DEPTH_COLUMNS], y[DEPTH_COLUMNS], z[DEPTH_COLUMNS];
} OutlineColumns;

void outline_columns(const Outline *outline, OutlineColumns *columns);
Vec outline_row(const Outline *outline, uint32_t row);
// Where a place of the picture would be in the room if it were so far off, millimetres.
Vec outline_place(const Outline *outline, uint32_t column, uint32_t row, float mm);
// A place in the room as the sensor has it, and as its picture shows it: false if the picture doesn't.
Vec outline_to_lens(const Outline *outline, Vec at);
bool outline_seen_at(const Outline *outline, Vec at, float *column, float *row, float *far);

#endif
