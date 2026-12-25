#include "player.h"

#include <math.h>
#include <string.h>

enum {
	// The player's places within so many of the picture's edge count as cut off by it, if there are at least so many; the
	// sensor says nothing at all in a band along one side of its picture.
	EDGE_SIDE = 4,
	EDGE_END = 1,
	EDGE_LEAST = 4,
	// How they stand is told once it has seemed otherwise than it was told for this many pictures. But whoever goes down and comes up
	// again before a sensor that doesn't see all of them is cut off now here and now there: they are asked one thing, and another only
	// once that has seemed to be right for so many.
	SEEMS_LEAST = 10,
	ASKED_LEAST = 100,
};

// Nearer than this a grown-up doesn't fit the picture, however the sensor is tilted; farther off than this it says little of
// arms and legs. Metres.
static const float NEAR_MOST = 1.6f;
static const float FAR_LEAST = 3.9f;
// How far the way up may turn before the sensor has been moved, 2 degrees; and before what stands there can no longer be held
// against how it was seen last, a seventh of a degree.
static const float MOVED = 0.035f;
static const float TURNED = 0.0025f;
// It takes longer than so many seconds to carry the sensor elsewhere, and hardly ever to tilt it where it stands, by the smoothed way up,
// which gets there a second later; and once it has been at rest for so many it has been put down.
static const float CARRIED_LEAST = 3.0f;
static const float RESTS_LEAST = 0.5f;
// Somebody whose head was never in sight is taken to be as tall as this, metres; and of the picture's height so much must be left above and
// below them together for them to fit it, radians.
static const float TALL_USUAL = 1.75f;
static const float FITS_WITH = 0.035f;
// Whoever reaches no higher than this share of how tall they are isn't standing up.
static const float DOWN_BELOW = 0.9f;
// A step back is asked for, rather than another tilt, where one as long as this puts it right, metres.
static const float STEP = 0.4f;

const char *player_stand_name(PlayerStand stand)
{
	static const char *const names[PLAYER_STANDS] = { "nobody", "near", "far", "aside", "head-out", "feet-out", "looks-low",
		"looks-high", "well" };
	return stand < PLAYER_STANDS ? names[stand] : "none";
}

void player_start(Player *player)
{
	memset(player, 0, sizeof *player);
	outline_start(&player->outline);
	follow_start(&player->follower);
	mirror_start(&player->maker);
	sight_start(&player->sight);
	reps_start(&player->reps, MOVE_NONE, LEFT);
}

void player_set(Player *player, const PlayerTask *task)
{
	const PlayerTask before = player->task;
	player->task = *task;
	// What it last knew is of another time.
	if (task->sight && !before.sight)
		sight_start(&player->sight);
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
	player->sight.person = false;
	player->learnt_up = player->up;
}

// For how long the sensor has been on the move, but for moments.
static void time_moves(Player *player, float passed)
{
	if (player->outline.turns) {
		player->moves_for += (player->moves_for > 0.0f ? player->rests_for : 0.0f) + passed;
		player->rests_for = 0.0f;
		return;
	}
	player->rests_for += passed;
	if (player->rests_for > RESTS_LEAST) {
		player->moves_for = 0.0f;
		player->tilted = false;
	}
}

// Follows the way up, and has the room learnt anew when the sensor has been tilted or put elsewhere.
static void watch_sensor(Player *player, Vec up, float passed)
{
	up = vec_unit(up, vec(0.0f, 1.0f, 0.0f));
	if (player->number == 0) {
		player->up = up;
		player->learnt_up = up;
		player->held_up = up;
		return;
	}
	// Somebody who lands beside the sensor shakes it for a moment only.
	player->up = vec_unit(vec_mix(player->up, up, 0.10f), up);
	const bool shaken = vec_length(vec_sub(player->up, up)) >= MOVED / 4.0f;
	// However slowly it is turned, it gets there in the end.
	player->outline.turns = shaken || vec_length(vec_sub(player->up, player->held_up)) >= TURNED;
	if (player->outline.turns)
		player->held_up = player->up;
	time_moves(player, passed);
	if (vec_length(vec_sub(player->up, player->learnt_up)) > MOVED && !shaken) {
		outline_forget_room(&player->outline);
		player->learnt_up = player->up;
		player->tilted = true;
	}
	if (player->tilted && player->moves_for > CARRIED_LEAST)
		outline_carried(&player->outline);
}

// What puts it right that the picture's upper or lower edge cuts somebody off. Who is too near to fit in between has to step back, however the
// sensor is tilted; anybody else would if it didn't look too far down, or up.
static PlayerStand cut_off(const Outline *outline, const Follower *follower, bool head_out)
{
	float unused;
	float edge;
	float metre;
	depth_place(0.0f, 0.0f, 1000.0f, &unused, &edge, &metre);
	const float half = atan2f(edge, metre) - FITS_WITH / 2.0f;
	const float away = -outline->middle.z;
	// An arm that is raised in the picture says nothing of how tall they are, but whoever is cut off is no shorter than what is seen.
	const float usual = TALL_USUAL * follower->body.size;
	const float tall = head_out ? fmaxf(outline->top, usual) : usual;
	const float over = atan2f(tall - outline->high, away);
	const float under = atan2f(outline->high, away);
	const float looks = atan2f(outline->up.z, outline->up.y);
	const bool step_does = away + STEP < FAR_LEAST && atan2f(tall - outline->high, away + STEP) < half + looks &&
		atan2f(outline->high, away + STEP) < half - looks;
	const bool tilt_does = over + under < 2.0f * half && !step_does;
	if (head_out)
		return tilt_does && looks < over - half ? PLAYER_LOOKS_LOW : PLAYER_HEAD_OUT;
	return tilt_does && looks > half - under ? PLAYER_LOOKS_HIGH : PLAYER_FEET_OUT;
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
	if (head_out || feet_out)
		return cut_off(outline, follower, head_out);
	return away > FAR_LEAST ? PLAYER_FAR : PLAYER_WELL;
}

// Whether something of them is out of the picture, above or below, or both.
static bool is_cut(PlayerStand stand)
{
	return stand == PLAYER_NEAR || stand == PLAYER_HEAD_OUT || stand == PLAYER_FEET_OUT || stand == PLAYER_LOOKS_LOW || stand == PLAYER_LOOKS_HIGH;
}

// Whether what has seemed otherwise than it is told, in how many pictures on end, is now to be told so.
static bool settles(uint32_t *pictures, bool otherwise, uint32_t least)
{
	*pictures = otherwise ? *pictures + 1 : 0;
	if (*pictures < least)
		return false;
	*pictures = 0;
	return true;
}

static void settle_stand(Player *player)
{
	// Somebody at the picture's edge seems now this and now that; the tenth picture decides. Whoever is cut off on their feet fits the picture
	// while they are down in a squat, but not for long.
	const PlayerStand seems = look_where(&player->outline, &player->follower);
	const bool down = player->outline.top < DOWN_BELOW * TALL_USUAL * player->follower.body.size;
	const bool still_cut = is_cut(player->stand) && (is_cut(seems) || (seems == PLAYER_WELL && down));
	const bool other = settles(&player->stand_for, seems != player->stand && !still_cut, SEEMS_LEAST);
	const bool asked = settles(&player->asked_for, seems != player->stand && still_cut, ASKED_LEAST);
	if (other || asked)
		player->stand = seems;
	if (settles(&player->hidden_for, follow_hidden(&player->follower, &player->outline) != player->hidden, SEEMS_LEAST))
		player->hidden = !player->hidden;
	// A sensor that has only just started says so from its first picture on.
	if (settles(&player->dark_for, player->outline.dark != player->dark, SEEMS_LEAST) || player->number == 0)
		player->dark = player->outline.dark;
}

void player_take(Player *player, const uint16_t mm[OUTLINE_PLACES], Vec up, float passed, PlayerView *view)
{
	watch_sensor(player, up, passed);
	OutlineLimb limbs[OUTLINE_LIMBS];
	outline_expect(&player->outline, limbs, follow_limbs(&player->follower, limbs));
	(void)outline_take(&player->outline, mm, player->up);
	(void)follow_take(&player->follower, &player->outline, player->tries, player->try_count, passed);
	if (player->task.counting)
		(void)reps_take(&player->reps, &player->follower.body, passed);
	mirror_make(&player->maker, &player->outline, &view->mirror);
	if (player->task.sight) {
		sight_make(&player->sight, mm, &player->outline, &player->follower, &view->sight);
	} else {
		view->sight.found = SIGHT_OFF;
		view->sight.away = 0.0f;
	}
	settle_stand(player);
	player->number++;
	view->number = player->number;
	view->dark = player->dark;
	view->hidden = player->hidden;
	view->stand = player->stand;
	// Whoever isn't in this one picture, or has only just gone, is where they last were.
	view->away = player->stand == PLAYER_NOBODY ? 0.0f : -player->outline.middle.z;
	view->body = player->follower.body;
	view->known = follow_fits(&player->follower) && !form_broken(view->body.joint);
	view->turn = player->task.turn;
	view->counts = player->reps.counts;
	view->count = player->reps.count;
	view->at = player->reps.at;
	view->reach = player->reps.reach;
	view->unlike = player->reps.unlike;
	view->misses = player->reps.misses;
	view->missed_on_end = player->reps.missed_on_end;
	view->holds = player->reps.holds;
	view->held = player->reps.held;
	view->say = reps_say(&player->reps);
	memcpy(view->told, player->reps.told, sizeof view->told);
}
