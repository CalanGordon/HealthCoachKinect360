// The joints that are found of a player, and the parts of a body that are told apart.

#ifndef APP_JOINTS_H
#define APP_JOINTS_H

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

#endif
