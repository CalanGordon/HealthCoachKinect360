// The player's joints, followed from picture to picture: a figure of fifteen cones is pulled onto the depth points it is
// nearest to, its bones are held to their lengths, and it is kept out of the space that the sensor has looked through.
// That is the method of Ganapathi, Plagemann, Koller and Thrun, "Real-Time Human Pose Tracking from Range Data", ECCV
// 2012. A figure like that can lose its way, so poses the player may be in are tried beside it: arms held in several
// ways, and whatever the coach has on the screen. They are only tried; the picture decides. No xsdk call in it.

#ifndef APP_FOLLOW_H
#define APP_FOLLOW_H

#include <stdbool.h>
#include <stdint.h>

#include "figure.h"
#include "outline.h"
#include "vec.h"

// Those of the limbs are the left one's; add RIGHT for the other. Left and right are as a mirror shows them (src/figure.h).
enum {
	JOINT_HIPS,
	JOINT_WAIST,
	JOINT_CHEST,
	JOINT_HEAD,
	JOINT_SHOULDER,
	JOINT_ELBOW = JOINT_SHOULDER + 2,
	JOINT_HAND = JOINT_ELBOW + 2,
	JOINT_HIP = JOINT_HAND + 2,
	JOINT_KNEE = JOINT_HIP + 2,
	JOINT_ANKLE = JOINT_KNEE + 2,
	JOINT_TOE = JOINT_ANKLE + 2,
	JOINTS = JOINT_TOE + 2,
	// Cells of the picture the figure is pulled by, at most.
	POINTS_MAX = 320,
	// The coach's poses that are looked at, at most.
	SHOWN_MAX = 12,
};

typedef struct {
	// Whether the player is found; and how badly the figure fits what is seen, 0 for perfectly to about 1.
	bool found;
	float off;
	// Against src/figure.h's person of 1.75 m.
	float size;
	// In the room (src/outline.h), and how much the sensor sees of what is there, 0 to 1.
	Vec joint[JOINTS];
	float seen[JOINTS];
} Body;

typedef struct {
	float x[POINTS_MAX], y[POINTS_MAX], z[POINTS_MAX];
	// The way from the lens to it, 1 long.
	Vec way[POINTS_MAX];
	uint8_t cone[POINTS_MAX];
	uint32_t count;
} Points;

// A pose of the coach's as its own chest sees the arms and the hips, and its hips the legs, on a person of 1.75 m: from the
// left hip to the right one; how high the hips, the chest and the head are; and to each joint of a limb from the chest or
// the hips, and from the joint it hangs from.
typedef struct {
	Vec hips;
	Vec high;
	Vec at[JOINTS];
	Vec hung[JOINTS];
} Shown;

typedef struct {
	// What the coach gets, its shaking taken out.
	Body body;
	// As the last picture left the joints, and their speed, metres a second.
	Vec joint[JOINTS];
	Vec speed[JOINTS];
	Vec smooth_speed[JOINTS];
	// How well each was held by what was seen.
	float held[JOINTS];
	uint32_t pictures;
	uint32_t lost;
	// The poses the coach shows, the one of them that the player's is like, if any, and how far aside a shin may stand.
	Shown shown[SHOWN_MAX];
	uint32_t shown_count;
	const Shown *like;
	float aside;
	// How badly the figure fits this player as a rule: whoever wears a coat never fits well.
	float usual;
	// Which of the other starts comes next.
	uint32_t turn;
	// For each place of the picture the nearest that is the player's, and the cone each of the player's belongs to.
	uint16_t nearest[OUTLINE_PLACES];
	uint8_t label[OUTLINE_PLACES];
	Points points;
	// Places spread evenly over the player, for telling a good start from a bad one.
	Points sample;
} Follower;

void follow_start(Follower *follower);
// The next picture's player, `passed` seconds after the last one's; `tries` are poses, on their own floor and facing the
// sensor, that the player may be in. Returns whether the player is found.
bool follow_take(Follower *follower, const Outline *outline, const Skeleton *tries, uint32_t count, float passed);
// The body as src/figure.h's skeleton, where it stands in the room.
void follow_skeleton(const Body *body, Skeleton *skeleton);
// The joints of a skeleton, in the order above.
void follow_joints(const Skeleton *skeleton, Vec joint[JOINTS]);
const char *follow_joint_name(uint32_t joint);

#endif
