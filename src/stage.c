#include "stage.h"

#include <math.h>

static const float PI = 3.14159265f;
static const double OVER_SECONDS = 0.55;

static float ease(float t)
{
	return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

void stage_show(Stage *stage, MoveId move, int side)
{
	if (stage->started && stage->move == move && stage->side == side)
		return;
	stage->before = stage->now;
	stage->yaw_before = stage->yaw;
	stage->zoom_before = stage->zoom;
	stage->move = move;
	stage->side = side;
	// The first one is simply there.
	stage->shown = stage->started ? 0.0 : OVER_SECONDS;
	stage->started = true;
	stage_pass(stage, 0.0);
}

void stage_aim(Stage *stage, float x, float y, float scale, uint32_t shirt, bool now)
{
	stage->to_x = x;
	stage->to_y = y;
	stage->to_scale = scale;
	stage->to_shirt = shirt;
	if (stage->scale > 0.0f && !now)
		return;
	stage->x = x;
	stage->y = y;
	stage->scale = scale;
	stage->shirt = shirt;
}

void stage_pass(Stage *stage, double seconds)
{
	if (!stage->started)
		return;
	stage->shown += seconds;
	const Move *const move = move_get(stage->move);
	Pose pose;
	Skeleton there;
	move_pose(stage->move, (float)(fmod(stage->shown, move->seconds) / move->seconds), stage->side, &pose);
	figure_solve(&pose, &there);
	const float yaw = (move->sided && stage->side == RIGHT ? -move->yaw : move->yaw) * PI / 180.0f;
	const float share = ease((float)(stage->shown / OVER_SECONDS));
	if (share < 1.0f) {
		figure_between(&stage->before, &there, share, &stage->now);
		stage->yaw = stage->yaw_before + (yaw - stage->yaw_before) * share;
		stage->zoom = stage->zoom_before + (move->zoom - stage->zoom_before) * share;
	} else {
		stage->now = there;
		stage->yaw = yaw;
		stage->zoom = move->zoom;
	}
	// Most of the way in a third of a second.
	const float glide = 1.0f - expf(-9.0f * (float)seconds);
	stage->x += (stage->to_x - stage->x) * glide;
	stage->y += (stage->to_y - stage->y) * glide;
	stage->scale += (stage->to_scale - stage->scale) * glide;
	stage->shirt = argb_mix(stage->shirt, stage->to_shirt, glide);
	if (glide > 0.0f && stage->shirt == argb_mix(stage->shirt, stage->to_shirt, glide))
		stage->shirt = stage->to_shirt;
	const bool wanted = move->mat || stage->move == MOVE_WALL_SIT;
	if (wanted && (stage->scene == MOVE_NONE || stage->scene_share <= 0.0f || (move->mat && move_get(stage->scene)->mat)))
		stage->scene = stage->move;
	const float to = wanted && stage->scene == stage->move ? 1.0f : 0.0f;
	const float step = (float)seconds / 0.3f;
	stage->scene_share = to > stage->scene_share ? fminf(stage->scene_share + step, to) : fmaxf(stage->scene_share - step, to);
}

void stage_draw(const Stage *stage, DrawList *list)
{
	if (!stage->started)
		return;
	const View view = { .x = stage->x, .y = stage->y, .scale = stage->scale * stage->zoom, .yaw = stage->yaw, .pitch = 0.17f };
	if (stage->scene != MOVE_NONE && stage->scene_share > 0.0f)
		move_scene(list, stage->scene, &view, argb_fade(stage->shirt, stage->scene_share));
	const Look look = { .skin = 0xFFE8B793, .shirt = stage->shirt, .shorts = 0xFF33415C, .shoes = 0xFFF2F5F9,
		.hair = 0xFF3A2A25 };
	figure_draw_solved(list, &stage->now, &view, &look);
}
