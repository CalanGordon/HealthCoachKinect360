// The coach's figure: a mannequin with a spine, a head and jointed limbs, posed in metres and drawn as shaded shapes.
// The room's x runs to the viewer's right, y up from the floor and z towards the viewer, whom the figure faces, as a
// mirror would: its RIGHT is the viewer's right. No xsdk call in it.

#ifndef APP_FIGURE_H
#define APP_FIGURE_H

#include <stdbool.h>
#include <stdint.h>

#include "draw.h"
#include "vec.h"

enum { LEFT, RIGHT };

typedef struct {
	// Planted: `a` is where its end, a wrist or an ankle, is in the room, and `b` the way its elbow or knee points.
	// Free: `a` and `b` are the ways its upper and lower half point, as the chest or the hips see them.
	bool planted;
	Vec a;
	Vec b;
} Limb;

typedef struct {
	// Flat on the floor with the heel up by `pitch`, or, hung, square to the shin with the toes pointed by `pitch`, 0 to
	// 1; and the toes turned out by `out`, radians.
	bool hung;
	float pitch;
	float out;
} Foot;

typedef struct {
	Vec hips;
	// Radians: leaning forward, to the right, and turned to the right; the chest's own on top of the hips'; the head's
	// own on top of the chest's.
	float pitch, roll, yaw;
	float bend, side, twist;
	float nod, tilt, look;
	// How full the lungs are, 0 to 1.
	float breath;
	Limb arm[2];
	Limb leg[2];
	Foot foot[2];
	// The way each hand points, in the room; none, as its forearm does.
	Vec palm[2];
} Pose;

typedef struct {
	Vec right, up, forward;
} Basis;

typedef struct {
	Basis hips, chest, head;
	Vec hips_at, waist, chest_at, neck, skull;
	Vec shoulder[2], elbow[2], wrist[2], hand[2];
	Vec hip[2], knee[2], ankle[2], heel[2], toe[2];
	// How full the lungs are, 0 to 1.
	float breath;
	// How far the worst planted limb fell short of its place.
	float short_by;
} Skeleton;

// How the room is looked at: where on the screen the floor's middle is, the pixels to a metre, the way the figure is
// seen from, 0 from the front and a quarter turn from the side with its front to the right, and from how far above.
typedef struct {
	float x, y;
	float scale;
	float yaw;
	float pitch;
} View;

typedef struct {
	uint32_t skin, shirt, shorts, shoes, hair;
} Look;

// Upright, arms hanging.
void pose_stand(Pose *pose);
void figure_solve(const Pose *pose, Skeleton *skeleton);
// `share` of the way from one to the other, its bones as long as ever.
void figure_between(const Skeleton *from, const Skeleton *to, float share, Skeleton *made);
// The shadow on the floor, then the figure.
void figure_draw(DrawList *list, const Pose *pose, const View *view, const Look *look);
void figure_draw_solved(DrawList *list, const Skeleton *skeleton, const View *view, const Look *look);
// A place in the room on the screen.
void view_place(const View *view, Vec at, float *x, float *y);
// Where a leg hangs from.
Vec figure_hip(const Pose *pose, int side);
// The lowest any part of the figure reaches, metres above the floor.
float figure_lowest(const Skeleton *skeleton);

#endif
