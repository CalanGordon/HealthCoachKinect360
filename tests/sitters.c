#include "sitters.h"

#include <math.h>
#include <string.h>

// Of the two behind the table: how high they sit, metres, and how tall they are.
static const float SEAT = 0.40f;
static const float TALL = 0.78f;
static const float OTHER_TALL = 0.87f;

static float ease(float t)
{
	return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

void sitters_pose(float seat, float tall, Pose *pose)
{
	const float hips = seat / tall + 0.095f;
	pose_stand(pose);
	pose->hips = vec(0.0f, hips, 0.0f);
	pose->pitch = -0.10f;
	for (int side = LEFT; side <= RIGHT; side++) {
		const float out = side == LEFT ? -1.0f : 1.0f;
		pose->leg[side] = (Limb){ .planted = true, .a = vec(0.12f * out, fmaxf(hips - 0.45f, 0.085f), 0.43f),
			.b = vec(0.1f * out, 1.0f, 1.0f) };
		pose->arm[side] = (Limb){ .planted = true, .a = vec(0.13f * out, hips + 0.065f, 0.24f), .b = vec(0.8f * out, -0.5f, -0.3f) };
	}
}

void sitters_wave(float seconds, Waves waves, int side, Pose *pose)
{
	const float out = side == LEFT ? -1.0f : 1.0f;
	const float share = ease((seconds - waves.from) / 0.6f) * ease((waves.to - seconds) / 0.6f);
	const float swing = sinf((seconds - waves.from) * 8.5f);
	const Vec up = vec(0.285f * out + 0.15f * swing, pose->hips.y + 0.91f, 0.0f);
	pose->arm[side].a = vec_mix(pose->arm[side].a, up, share);
	pose->arm[side].b = vec_mix(pose->arm[side].b, vec(out, -0.3f, 0.0f), share);
	pose->roll -= share * (0.05f * out - 0.012f * swing);
}

void sitters_room(Scene *scene)
{
	// The sofa and its back, the table and what is under it, and what stands on it.
	static const SceneBox things[] = {
		{ { -1.20f, 0.00f, 1.70f }, { 1.20f, 0.40f, 2.50f } }, { { -1.20f, 0.00f, 2.20f }, { 1.20f, 0.80f, 2.50f } },
		{ { -0.75f, 0.44f, 0.72f }, { 0.75f, 0.48f, 1.20f } }, { { -0.65f, 0.00f, 0.95f }, { 0.65f, 0.42f, 1.10f } },
		{ { 0.20f, 0.48f, 0.80f }, { 0.27f, 0.70f, 0.87f } }, { { -0.03f, 0.48f, 0.90f }, { 0.11f, 0.66f, 1.00f } },
		{ { -0.30f, 0.48f, 1.02f }, { -0.08f, 0.65f, 1.10f } }, { { -0.38f, 0.48f, 0.84f }, { -0.31f, 0.58f, 0.91f } },
	};
	scene->high = 0.60f;
	scene->down = -0.09f;
	scene->wall = 2.60f;
	scene->tall = TALL;
	scene->boxes = sizeof things / sizeof things[0];
	memcpy(scene->box, things, sizeof things);
}

void sitters_two(Scene *scene, float seconds, Waves player, Waves other, float leans, Pose *pose)
{
	static Skeleton beside;
	Pose at;
	Skeleton figure;
	Scene there = *scene;
	sitters_pose(SEAT, OTHER_TALL, &at);
	sitters_wave(seconds, other, LEFT, &at);
	at.roll += leans * sinf(seconds * 0.43f);
	figure_solve(&at, &figure);
	there.tall = OTHER_TALL;
	there.away = 1.92f + 0.003f * sinf(seconds * 1.3f);
	there.aside = -0.45f;
	scene_place(&there, &figure, &beside);
	scene->other = &beside;
	scene->other_tall = OTHER_TALL;
	scene->aside = 0.42f;
	scene->away = 1.98f + 0.003f * sinf(seconds * 1.1f);
	sitters_pose(SEAT, TALL, pose);
	sitters_wave(seconds, player, RIGHT, pose);
	pose->roll += leans * sinf(seconds * 0.5f);
}
