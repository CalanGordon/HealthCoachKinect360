// learn_first <file> <how many> <seed>: people to learn from until tools/crowd.c is there, in nothing loose: src/scene.c's, at any
// point of any exercise or between two of them, turned any way, before a sensor at any height.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../src/figure.h"
#include "../src/follow.h"
#include "../src/glance.h"
#include "../src/moves.h"
#include "../src/scene.h"
#include "sample.h"

static uint32_t state;

static float between(float low, float high)
{
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return low + (high - low) * (float)(state >> 8) / 16777216.0f;
}

static void somehow(MoveId *move, Skeleton *figure)
{
	Pose pose;
	*move = (MoveId)between(0.0f, (float)MOVES - 0.01f);
	if (*move == MOVE_NONE || between(0.0f, 1.0f) < 0.15f)
		pose_stand(&pose);
	else
		move_pose(*move, between(0.0f, 1.0f), between(0.0f, 1.0f) < 0.5f ? LEFT : RIGHT, &pose);
	figure_solve(&pose, figure);
}

int main(int count, char **words)
{
	if (count != 4)
		return 2;
	FILE *const file = fopen(words[1], "wb");
	const uint32_t wanted = (uint32_t)atoi(words[2]);
	const uint32_t first = (uint32_t)atoi(words[3]) * 10000019u;
	static Outline outline;
	static GlanceView view;
	static Sample sample;
	static uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS];
	static bool player[DEPTH_ROWS * DEPTH_COLUMNS];
	uint32_t made = 0;
	for (uint32_t who = first; file && made < wanted; who++) {
		state = (who + 1) * 2654435761u | 1;
		for (int i = 0; i < 4; i++)
			between(0.0f, 1.0f);
		MoveId move;
		Skeleton one;
		Skeleton other;
		Skeleton figure;
		Skeleton placed;
		somehow(&move, &one);
		figure = one;
		if (between(0.0f, 1.0f) < 0.4f) {
			MoveId unused;
			somehow(&unused, &other);
			figure_between(&one, &other, between(0.0f, 0.6f), &figure);
		}
		Scene scene;
		scene_usual(&scene);
		scene.tall = between(0.70f, 1.12f);
		scene.trunk = between(0.92f, 1.08f);
		scene.arms = between(0.92f, 1.08f);
		scene.legs = between(0.90f, 1.08f);
		scene.stout = between(0.85f, 1.50f);
		scene.high = between(0.4f, 1.6f);
		scene.away = between(1.1f, 3.6f);
		scene.aside = between(-0.5f, 0.5f);
		// It looks at about the middle of them, as whoever sets it up sees to.
		scene.down = atanf((scene.high - between(0.4f, 1.1f)) / scene.away) * between(0.3f, 1.1f);
		scene.turned = between(0.0f, 1.0f) < 0.4f ? between(-0.5f, 0.5f) : between(-3.14159f, 3.14159f);
		scene.wall = scene.away + between(0.7f, 2.5f);
		scene.seed = who;
		scene_place(&scene, &figure, &placed);
		scene_see(&scene, &placed, mm, player);
		outline_given(&outline, mm, scene_up(&scene), scene.high, FLOOR_SEEN, player);
		if (outline.count < 250 || !glance_look(&outline, &view))
			continue;
		Vec joint[JOINTS];
		follow_joints(&placed, joint);
		sample_look(&view, &sample);
		sample_tell(&view, joint, NULL, &sample);
		sample.size = scene.tall;
		sample.source = SAMPLE_DRAWN;
		sample.who = who;
		sample.what = (uint32_t)move;
		made += (uint32_t)fwrite(&sample, sizeof sample, 1, file);
	}
	return file && fclose(file) == 0 && made == wanted ? 0 : 1;
}
