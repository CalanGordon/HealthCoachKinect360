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
#include "touch.h"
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
	// The coach's poses that are looked at, at most.
	SHOWN_MAX = 12,
};

// The parts of a body that are told apart in a picture; those of the limbs are the left one's, too.
enum {
	PART_NONE,
	PART_HEAD,
	PART_TRUNK,
	PART_ARM,
	PART_LEG = PART_ARM + 2,
	PARTS = PART_LEG + 2,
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

// Where each row of the picture has places of the player's, or such as may be: the runs of them from `first` on, up to the next
// row's first, each from one column to another one.
typedef struct {
	uint16_t first[DEPTH_ROWS + 1];
	uint8_t from[OUTLINE_PLACES / 2], to[OUTLINE_PLACES / 2];
} FollowRuns;

// A pose as the body itself has it, wherever it stands and whichever way it faces, in metres on a person of 1.75 m, so that
// one person's can be held against another's. The heights of the hips, the chest and the head; how the chest leans, and how
// the hips; the hips' line and the head as the chest sees them; and the joints of the arms from the chest, elbows then
// hands, and of the legs from the hips, knees then ankles.
enum {
	POSTURE_HIGH,
	POSTURE_CHEST,
	POSTURE_HIPS,
	POSTURE_TWIST,
	POSTURE_HEAD,
	POSTURE_ARMS,
	POSTURE_LEGS = POSTURE_ARMS + 4,
	POSTURE_PARTS = POSTURE_LEGS + 4,
};

typedef struct {
	Vec part[POSTURE_PARTS];
	// The joints of the limbs from the one each hangs from.
	Vec hung[JOINTS];
} Posture;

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
	// For how many pictures this player's size has been read off while they stood upright and it was about what it was taken
	// for; and for how many the figure has been followed since it was last begun anew.
	uint32_t sized;
	uint32_t settled;
	// For how many pictures no size is to be read off yet, since their head was out of the picture.
	uint32_t head_out;
	// Where their ankles were last, or must have been if they can't be seen, and which way the feet point.
	Vec foot[2];
	Vec ahead;
	// The poses the coach shows, the one of them that the player's is like, if any, and how far aside a shin may stand.
	Posture shown[SHOWN_MAX];
	uint32_t shown_count;
	const Posture *like;
	float aside;
	// How badly the figure fits this player as a rule: whoever wears a coat never fits well.
	float usual;
	// Which of the other starts comes next.
	uint32_t turn;
	// The player's places in the last picture, in order; and where they and those that may be theirs lie in each row.
	uint16_t places[OUTLINE_PLACES];
	uint32_t count;
	FollowRuns runs;
	// The cone each of the player's places belongs to, by where the figure was expected to be; and whether those are the last
	// picture's, and of a figure that was followed and not begun anew.
	_Alignas(16) uint8_t label[OUTLINE_PLACES];
	bool labelled;
	// The points that the figure is pulled by, and the same by the cones they pull.
	TouchPoints points;
	TouchSorted sorted;
	// Places spread evenly over the player, for telling a good start from a bad one.
	TouchPoints sample;
} Follower;

void follow_start(Follower *follower);
// The next picture's player, `passed` seconds after the last one's; `tries` are poses, on their own floor and facing the
// sensor, that the player may be in. Returns whether the player is found.
bool follow_take(Follower *follower, const Outline *outline, const Skeleton *tries, uint32_t count, float passed);
// Whether a place of the player's in that picture belongs to their head or trunk, and not to an arm or a leg.
bool follow_is_trunk(const Follower *follower, uint32_t place);
// Whether the figure fits well enough to say where the player's limbs are; and which part of them the player's places in a row of
// that picture show, PART_NONE if that isn't known. `parts`, one for each place of the row, lies on 16 bytes.
bool follow_fits(const Follower *follower);
void follow_parts(const Follower *follower, uint32_t row, uint8_t parts[DEPTH_COLUMNS]);
// Whether they are still there, but so much of them is behind somebody or something nearer that the picture is no good look at them.
bool follow_hidden(const Follower *follower, const Outline *outline);
// Where the player's limbs were in that picture; how many, or 0 of somebody who isn't found or whom the figure fits badly.
uint32_t follow_limbs(const Follower *follower, OutlineLimb limbs[OUTLINE_LIMBS]);
// The body as src/figure.h's skeleton, where it stands in the room.
void follow_skeleton(const Body *body, Skeleton *skeleton);
// The joints of a skeleton, in the order above.
void follow_joints(const Skeleton *skeleton, Vec joint[JOINTS]);
// What a posture is made of its joints; `size` is Body's. And the joint that says how well a part of it is seen, or JOINTS
// for the trunk's, which always are.
void posture_of(const Vec joint[JOINTS], float size, Posture *posture);
uint32_t posture_joint(uint32_t part);
const char *follow_joint_name(uint32_t joint);

#endif
