// Where the Kinect's head is to look, up and down, and how often its motor may be asked to turn it: its maker wants no more
// than one move a second, 20 s of rest after 15 of them, and angles from -27 to 27 degrees (learn.microsoft.com,
// "NuiCameraElevationSetAngle"). No xsdk call in it.

#ifndef APP_AIM_H
#define APP_AIM_H

#include <stdbool.h>
#include <stdint.h>

enum { AIM_LEAST = -27, AIM_MOST = 27 };

// All zeros to begin with.
typedef struct {
	// The angle wished for, degrees above level, and whether the motor hasn't been asked for it yet.
	int32_t wish;
	bool open;
	// The moves asked for without a rest, and when the last of them was, seconds.
	uint32_t moves;
	double moved_at;
} Aim;

// Wishes for an angle, or the nearest to it there is, in place of any wish still open.
void aim_at(Aim *aim, int32_t degrees);
// Whether the motor is to be asked now, and for which angle: true once for each wish, as soon as it may be.
bool aim_due(Aim *aim, double now, int32_t *degrees);

#endif
