// The player's joints, followed from picture to picture: a figure of fifteen cones is pulled onto the depth points it is
// nearest to, its bones are held to their lengths, and it is kept out of the space that the sensor has looked through.
// That is the method of Ganapathi, Plagemann, Koller and Thrun, "Real-Time Human Pose Tracking from Range Data", ECCV
// 2012. A figure like that can lose its way, or take a wide shirt for an arm. So it goes by a glance (src/glance.h), if there is one:
// that says of each picture by itself where the joints are, though only roughly, and the points say so more finely where they show a
// limb at all. Without one, poses the player may be in are tried beside the figure: arms held in several ways, and whatever the
// coach has on the screen. They are only tried; the picture decides. No xsdk call in it.

#ifndef APP_FOLLOW_H
#define APP_FOLLOW_H

#include <stdbool.h>
#include <stdint.h>

#include "figure.h"
#include "glance.h"
#include "joints.h"
#include "outline.h"
#include "touch.h"
#include "vec.h"

enum {
	// The coach's poses that are looked at, at most.
	SHOWN_MAX = 12,
	// The glances that are held against each other.
	TOLD_KEPT = 3,
};

typedef struct {
	// Whether the player is found; and how badly the figure fits what is seen, 0 for perfectly to about 1.
	bool found;
	float off;
	// Against src/figure.h's person of 1.75 m.
	float size;
	// In the room (src/outline.h); how much the sensor sees of what is there, 0 to 1, by which it is judged or not; and how sure it is
	// that it is there, 0 to 1, by which it is shown.
	Vec joint[JOINTS];
	float seen[JOINTS];
	float sure[JOINTS];
	// Which way they face, radians to their own right from 0 to the sensor, -pi to pi, and how likely that is, 0 if nobody knows
	// (src/glance.h).
	float turned, turned_sure;
	// How high the net has each knee, metres, or 0 where it isn't sure: with furniture right behind them the figure's may be led astray by that.
	float knee[2];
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

// What the glances have said of late, next to where the figure was.
typedef struct {
	// How far each joint was from the figure's by each of the last ones, the newest first, metres; how many there are; and for how
	// many pictures there has been none.
	Vec from[TOLD_KEPT][JOINTS];
	uint32_t count;
	uint32_t age;
	// What that comes to when what one of them alone has said is left out; how far off each may be, metres; how hard each pulls, as many
	// points would; and where to, in this picture.
	Vec by[JOINTS];
	float off[JOINTS];
	float pull[JOINTS];
	Vec to[JOINTS];
	// How far the figure is from them all together, in times of what they may be off; and for how many pictures on end that has been
	// too far.
	float apart;
	uint32_t apart_for;
} FollowTold;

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
	// Whether they sat in the last picture; and whether nothing is known of their legs, as they sit or something hides those.
	bool sat;
	bool legless;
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
	FollowTold told;
	// By how much what they wear makes each cone thicker at its one end and at the other, metres.
	float cloth[TOUCH_CONES][2];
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
// Whether that picture's player is somebody else than whom the figure follows: somewhere else, and only now taken for the player.
bool follow_other(const Follower *follower, const Outline *outline);
// The next picture's player, `passed` seconds after the last one's, by what a glance at it says and which way they face, or NULL if there
// is none; `tries` are poses, on their own floor and facing the sensor, that the player may be in. Returns whether the player is found.
bool follow_take(Follower *follower, const Outline *outline, const Glance *glance, const Facing *facing, const Skeleton *tries,
	uint32_t count, float passed);
// Whether a place of the player's in that picture belongs to their head or trunk, and not to an arm or a leg.
bool follow_is_trunk(const Follower *follower, uint32_t place);
// Whether the figure fits well enough to say where the player's limbs are; and which part of them the player's places in a row of
// that picture show, PART_NONE if that isn't known. `parts`, one for each place of the row, lies on 16 bytes.
bool follow_fits(const Follower *follower);
void follow_parts(const Follower *follower, uint32_t row, uint8_t parts[DEPTH_COLUMNS]);
// Whether they are still there, but so much of them is behind somebody or something nearer that the picture is no good look at them.
bool follow_hidden(const Follower *follower, const Outline *outline);
// How far the soles of whoever stands on straight legs were below the lens in that picture, metres, whether their feet are in it or
// not; or 0 if they don't stand so, or the figure isn't sure enough to tell.
float follow_over_soles(const Follower *follower, const Outline *outline);
// Where the player's limbs were in that picture, the legs last if anything is known of them; how many, or 0 of somebody who isn't
// found or whom the figure fits badly.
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
