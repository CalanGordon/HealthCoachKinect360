// What the Kinect would see of someone in a room, for trying the tracker without a sensor: the figure in any of its poses,
// in other proportions than the tracker expects, before a wall and on a floor, seen by a lens of the sensor's own and in
// its own steps, with its usual troubles. What it stands in is the ground truth to hold a tracker to. No xsdk call in it.

#ifndef APP_SCENE_H
#define APP_SCENE_H

#include <stdbool.h>
#include <stdint.h>

#include "colour.h"
#include "depth.h"
#include "figure.h"
#include "vec.h"

enum { SCENE_BOXES = 12 };

// How somebody is built, against the mannequin of src/figure.h, whom all 0 leaves as it is.
typedef struct {
	// By how large a share more than its own: the size of the head, how far out the shoulders and the hips reach, and how stout the
	// arms and the legs are.
	float head, shoulders, hips, arms, legs;
	// How far the belly, the bust and the seat stand out beyond the mannequin's, and how far the chest lies behind the line from
	// the hips to the head, metres on somebody of 1.75 m: people carry their heads before their backs.
	float belly, bust, seat, back;
} SceneBuild;

typedef enum { HAIR_SHORT, HAIR_DOWN_BACK, HAIR_OVER_SHOULDERS, HAIR_TAIL, HAIR_BUN, HAIR_NONE, HAIR_CAP, HAIR_HOOD, HAIRS_WORN } SceneHair;
// What they hold in the one hand, or before them in both.
typedef enum { HELD_NOTHING, HELD_PHONE, HELD_BOTTLE, HELD_TOWEL, HELD_WEIGHTS, HELDS } SceneHeld;

// What somebody wears: cloth that lies on whatever is under it and hangs down from there by its own weight. Lengths are metres on somebody
// of 1.75 m, and all 0 is next to nothing.
typedef struct {
	// A top: how far down from the shoulders it reaches (0.35 is the waist, 0.55 the seat, 0.75 the middle of the thighs, 0.92 the knees),
	// 0 for none; how far off the skin it is about the chest, by how much farther at its hem, and how wide it stands open in front.
	float top, top_loose, top_flare, top_gap;
	// Its sleeves: how far down the arm they reach, 0 for none, 0.5 for the elbow and 1 for the wrist; and how far off the arm they are.
	float sleeve, sleeve_loose;
	// Trousers: how far down the leg they reach, 0 for none, 0.5 for the knee and 1 for the ankle; and how far off the leg they are.
	float trouser, trouser_loose;
	// A skirt, how far down from the waist it reaches (0.2 is the seat, 0.55 the knees); how far off the hips it is, and by how much
	// farther at its hem.
	float skirt, skirt_loose, skirt_flare;
	// How thick all that is, and how high the folds in it, which lie otherwise in every picture.
	float stuff, folds;
	// By how much the shoes are larger than the feet, metres.
	float shoes;
	// A hood that lies on the back.
	bool hood;
	SceneHair hair;
	// How long the hair is that hangs, and how thick it lies on the head, metres.
	float hair_long, hair_thick;
	// Of how much of each the sensor says nothing, 0 to 1, in patches: hair, and some black stuff, sends hardly any of its light back.
	float hair_silent, top_silent, below_silent, shoes_silent;
	SceneHeld held;
	int hand;
	// How far the fingers reach out beyond the hands' middle, metres: 0 for the mannequin's mittens.
	float fingers;
} SceneClothes;

// A piece of furniture from its one corner to the opposite one: metres, x to the player's right, y up from the floor and z
// away from the sensor.
typedef struct {
	Vec low, high;
} SceneBox;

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
	// What else stands in it; and somebody else, where they are in the room already (scene_place), and how tall if not as tall as
	// the player.
	SceneBox box[SCENE_BOXES];
	uint32_t boxes;
	const Skeleton *other;
	float other_tall;
	// Which places show them, if anybody wants to know.
	bool *other_shown;
	// The player holds something between their hands, as big as a controller; and wears trousers that send nothing back, or
	// boots.
	bool holds, dark_legs, dark_shins;
	// The farthest that the sensor says anything of, metres, if it isn't as far as it can.
	float reaches;
	// The sensor's troubles: noise, ragged edges, the shadow beside what stands before something else, places that send
	// nothing back, hair above all.
	bool troubles;
	uint32_t seed;
	// Whether the player is built and dressed in their own way, as these two say, rather than the mannequin in nothing loose.
	bool own;
	SceneBuild build;
	SceneClothes wears;
} Scene;

// What stands behind everything: bare, in squares, or with shelves full of books.
typedef enum { WALL_PLAIN, WALL_CHEQUERED, WALL_BOOKS, WALLS } SceneWall;
// What the player wears. To tell what is theirs from what isn't: a shirt that is red on their left side and blue on their right
// one, dark blue trousers and white shoes, while all else is green, greener than red and blue. Or what people do wear, in a room
// that is beige: a grey shirt and jeans; a white shirt and light trousers; or all in black.
typedef enum { DRESS_TOLD_APART, DRESS_GREY, DRESS_LIGHT, DRESS_BLACK, DRESSES } SceneDress;

// The sensor's other eye, which sees colours.
typedef struct {
	ColourLens lens;
	// Of the light that there usually is; how much redder than white it is, 0 for white; and how much the picture is grained, in
	// shares of the brightest.
	float light, warm, grain;
	// By how much darker it is where the player keeps the lamp's light off the room, 0 for a room that is lit from everywhere;
	// and where the lamp is, in the room's own directions.
	float shade;
	Vec lamp;
	SceneWall wall;
	SceneDress dress;
	// The greens lie on the other diagonal of each square of four, as in a picture that is read out the other way round.
	bool swapped;
	uint32_t seed;
} SceneEye;

// Someone of 1.75 m, 2.6 m off, before a wall at 3.8 m; the sensor at 0.9 m, looking down a little.
void scene_usual(Scene *scene);
// The figure as it stands in the room: metres, x to the player's right, y up from the floor, z towards the sensor, which
// stands at 0; a mirror's view, like figure.h's.
void scene_place(const Scene *scene, const Skeleton *figure, Skeleton *placed);
// The small depth picture of it (src/depth.h), and which places show the player, if `player` is given.
void scene_see(const Scene *scene, const Skeleton *placed, uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS], bool *player);
// Builds and dresses the player at random, the same for the same seed: from a bare chest to a coat. How tall they are and how long in the
// arms, the legs and the trunk stays as it is. The depth picture shows it; the
// colour picture shows the mannequin still.
void scene_dress(Scene *scene, uint32_t seed);
// The way up in the sensor's own directions (src/depth.h), as its accelerometer gives it.
Vec scene_up(const Scene *scene);

// An eye as a rule is, before a chequered wall.
void scene_eye_usual(SceneEye *eye);
// The colour picture of it (src/colour.h), each square of four places in one colour, or each four of them if it is to be quick.
void scene_colours(const Scene *scene, const Skeleton *placed, const SceneEye *eye, bool quick, uint8_t picture[COLOUR_BYTES]);

#endif
