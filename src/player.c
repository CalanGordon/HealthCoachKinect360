#include "player.h"

#include <math.h>
#include <string.h>

enum {
	// The player's places within so many of the picture's edge count as cut off by it, if there are at least so many; the
	// sensor says nothing at all in a band along one side of its picture.
	EDGE_SIDE = 4,
	EDGE_END = 1,
	EDGE_LEAST = 4,
	// How they stand is told once it has been so for this many pictures.
	SEEMS_LEAST = 10,
};

// Nearer than this a grown-up doesn't fit the picture, however the sensor is tilted; farther off than this it says little of
// arms and legs. Metres.
static const float NEAR_MOST = 1.6f;
static const float FAR_LEAST = 3.9f;
// How far the way up may turn before the sensor has been moved: 2 degrees.
static const float MOVED = 0.035f;
// A sensor that looks up by more than this sees little of the floor: 2 degrees.
static const float HIGH_MOST = 0.035f;

const char *player_stand_name(PlayerStand stand)
{
	static const char *const names[PLAYER_STANDS] = { "nobody", "near", "far", "aside", "head-out", "feet-out", "looks-high",
		"well" };
	return stand < PLAYER_STANDS ? names[stand] : "none";
}

void player_start(Player *player)
{
	memset(player, 0, sizeof *player);
	outline_start(&player->outline);
	follow_start(&player->follower);
	mirror_start(&player->maker);
	reps_start(&player->reps, MOVE_NONE, LEFT);
}

void player_set(Player *player, const PlayerTask *task)
{
	const PlayerTask before = player->task;
	player->task = *task;
	if (task->move != before.move || task->side != before.side) {
		player->try_count = task->move == MOVE_NONE ? 0 : PLAYER_TRIES;
		for (uint32_t i = 0; i < player->try_count; i++) {
			Pose pose;
			move_pose(task->move, (float)i / PLAYER_TRIES, task->side, &pose);
			figure_solve(&pose, &player->tries[i]);
		}
	}
	// What was counted before stays until the next turn, whatever the player is shown meanwhile.
	const bool other = task->move != player->reps.move || task->side != player->reps.side;
	if (task->turn != before.turn || (task->counting && other))
		reps_start(&player->reps, task->move, task->side);
}

void player_forget_room(Player *player)
{
	outline_start(&player->outline);
	player->learnt_up = player->up;
}

// Follows the way up, and has the room learnt anew when the sensor has been tilted or put elsewhere.
static void watch_sensor(Player *player, Vec up)
{
	up = vec_unit(up, vec(0.0f, 1.0f, 0.0f));
	if (player->number == 0) {
		player->up = up;
		player->learnt_up = up;
		return;
	}
	// Somebody who lands beside the sensor shakes it for a moment only.
	player->up = vec_unit(vec_mix(player->up, up, 0.10f), up);
	if (vec_length(vec_sub(player->up, player->learnt_up)) > MOVED && vec_length(vec_sub(player->up, up)) < MOVED / 4.0f) {
		outline_forget_room(&player->outline);
		player->learnt_up = player->up;
	}
}

static PlayerStand look_where(const Outline *outline, const Follower *follower)
{
	if (!outline->seen)
		return PLAYER_NOBODY;
	uint32_t above = 0;
	uint32_t below = 0;
	uint32_t beside = 0;
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
		// An arm that is raised out of the picture is no head that is.
		const uint32_t upper = EDGE_END * DEPTH_COLUMNS + column;
		above += outline->player[upper] && (!follower->body.found || follow_is_trunk(follower, upper));
		below += outline->player[(DEPTH_ROWS - 1 - EDGE_END) * DEPTH_COLUMNS + column];
	}
	for (uint32_t row = 0; row < DEPTH_ROWS; row++)
		beside += outline->player[row * DEPTH_COLUMNS + EDGE_SIDE] +
			outline->player[row * DEPTH_COLUMNS + DEPTH_COLUMNS - 1 - EDGE_SIDE];
	const bool head_out = above >= EDGE_LEAST;
	const bool feet_out = below >= EDGE_LEAST;
	const float away = -outline->middle.z;
	if (away < NEAR_MOST || (head_out && feet_out))
		return PLAYER_NEAR;
	if (beside >= EDGE_LEAST)
		return PLAYER_ASIDE;
	if (head_out)
		return PLAYER_HEAD_OUT;
	if (feet_out)
		return outline->up.z > HIGH_MOST ? PLAYER_LOOKS_HIGH : PLAYER_FEET_OUT;
	return away > FAR_LEAST ? PLAYER_FAR : PLAYER_WELL;
}

static void settle_stand(Player *player)
{
	const PlayerStand seems = look_where(&player->outline, &player->follower);
	player->seemed = seems == player->seems ? player->seemed + 1 : 1;
	player->seems = seems;
	if (player->seemed >= SEEMS_LEAST)
		player->stand = seems;
}

void player_take(Player *player, const uint16_t mm[OUTLINE_PLACES], Vec up, float passed, PlayerView *view)
{
	watch_sensor(player, up);
	OutlineLimb limbs[OUTLINE_LIMBS];
	outline_expect(&player->outline, limbs, follow_limbs(&player->follower, limbs));
	(void)outline_take(&player->outline, mm, player->up);
	(void)follow_take(&player->follower, &player->outline, player->tries, player->try_count, passed);
	if (player->task.counting)
		(void)reps_take(&player->reps, &player->follower.body, passed);
	mirror_make(&player->maker, &player->outline, &view->mirror);
	settle_stand(player);
	player->number++;
	view->number = player->number;
	view->stand = player->stand;
	// Whoever isn't in this one picture, or has only just gone, is where they last were.
	view->away = player->stand == PLAYER_NOBODY ? 0.0f : -player->outline.middle.z;
	view->body = player->follower.body;
	view->turn = player->task.turn;
	view->counts = player->reps.counts;
	view->count = player->reps.count;
	view->at = player->reps.at;
	view->reach = player->reps.reach;
	view->unlike = player->reps.unlike;
}
