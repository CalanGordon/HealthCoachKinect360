#include "film.h"

#include <math.h>

// Going over into another move, or down onto the mat and up from it; and then behind the coach by so much, seconds.
static const double OVER_SECONDS = 1.0;
static const double DOWN_SECONDS = 2.4;
static const double LATE_SECONDS = 0.3;
static const float PI = 3.14159265f;
// Nobody stands quite still: how far they sway to the sensor and back, and to the sides, metres, and how fast, radians a second.
// Whoever didn't would be taken for a piece of furniture after half a minute (src/outline.c).
static const float SWAYS_AWAY = 0.012f;
static const float SWAYS_ASIDE = 0.008f;
static const double AWAY_FAST = 1.1;
static const double ASIDE_FAST = 0.7;

static float ease(float t)
{
	return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

static void solve_at(MoveId move, float t, int side, Skeleton *skeleton)
{
	Pose pose;
	move_pose(move, t, side, &pose);
	figure_solve(&pose, skeleton);
}

// They lie the way the coach does on the screen, which is sideways to the sensor as a rule; upright they face it.
static float turned_at(MoveId move, int side)
{
	if (move == MOVE_NONE || !move_get(move)->mat)
		return 0.0f;
	const float yaw = move_get(move)->yaw * PI / 180.0f;
	return move_get(move)->sided && side == RIGHT ? -yaw : yaw;
}

static bool lies(MoveId move)
{
	return move != MOVE_NONE && move_get(move)->mat;
}

void film_start(Film *film)
{
	*film = (Film){ .far = 1.0f, .move = MOVE_NONE, .side = LEFT, .shown = OVER_SECONDS, .over = OVER_SECONDS };
	scene_usual(&film->scene);
	film->scene.tall = 1.06f;
	film->scene.stout = 1.08f;
	film->scene.arms = 1.03f;
	film->scene.away = 2.7f;
	film->scene.aside = 0.08f;
	// Nearly level, or the head of somebody so tall and so near would be out of its sight.
	film->scene.down = 0.01f;
	solve_at(MOVE_NONE, 0.0f, LEFT, &film->now);
	film->before = film->now;
}

void film_show(Film *film, MoveId move, int side)
{
	if (film->move == move && film->side == side)
		return;
	film->before = film->now;
	film->turned_before = film->scene.turned - film->faces;
	film->over = lies(move) != lies(film->move) ? DOWN_SECONDS : OVER_SECONDS;
	film->move = move;
	film->side = side;
	film->shown = 0.0;
}

// Seconds of the move itself, as far as they are in it.
static double done(const Film *film)
{
	return fmax(film->shown - film->over - LATE_SECONDS, 0.0);
}

float film_reps(const Film *film)
{
	const Move *const move = move_get(film->move);
	return film->move == MOVE_NONE ? 0.0f : (float)(done(film) / move->seconds) * (float)move->reps;
}

void film_step(Film *film, double passed, Skeleton *placed)
{
	film->shown += passed;
	const float over = ease((float)(film->shown / film->over));
	const double rounds = film->move == MOVE_NONE ? 0.0 : done(film) / move_get(film->move)->seconds;
	Skeleton there;
	solve_at(film->move, (float)(rounds - floor(rounds)), film->side, &there);
	if (film->far < 1.0f) {
		// From how the coach begins, or from standing into what is held on the feet.
		const Skeleton coach = there;
		const Move *const move = move_get(film->move);
		Skeleton rest;
		solve_at(move->reps == 0 && !move->mat ? MOVE_NONE : film->move, 0.0f, film->side, &rest);
		figure_between(&rest, &coach, film->far, &there);
	}
	if (over < 1.0f)
		figure_between(&film->before, &there, over, &film->now);
	else
		film->now = there;
	film->scene.turned = film->faces + film->turned_before + (turned_at(film->move, film->side) - film->turned_before) * over;
	film->there += passed;
	Scene sways = film->scene;
	sways.away += SWAYS_AWAY * (float)sin(AWAY_FAST * film->there);
	sways.aside += SWAYS_ASIDE * (float)sin(ASIDE_FAST * film->there);
	scene_place(&sways, &film->now, placed);
}

void film_next(Film *film, double passed, uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS], Skeleton *placed)
{
	film_step(film, passed, placed);
	film->scene.seed = ++film->pictures;
	scene_see(&film->scene, placed, mm, NULL);
}
