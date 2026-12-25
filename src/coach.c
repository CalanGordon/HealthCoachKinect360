#include "coach.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "pad.h"
#include "put.h"
#include "ui.h"

static const uint32_t RESUME_MAGIC = 0x48435231;
// A workout ended sooner than this isn't one.
static const double LEAST_WORKED_SECONDS = 20.0;
static const double SHOW_SECONDS = 4.5;
// How long the coach goes on saying what a try lacked; and what a pose does, once it no longer lacks it.
static const float SAYS_SECONDS = 4.0f;
static const float SAYS_ON_SECONDS = 0.8f;
// Claps count only if they begin so long after a button or another screen: what a button sounds like may pass for a clap.
static const double CLAPS_AFTER_SECONDS = 1.0;

static const char *const screen_names[SCREENS] = { "home", "detail", "player", "done", "pulse", "progress", "settings",
	"kinect" };

const char *screen_name(Screen screen)
{
	return screen < SCREENS ? screen_names[screen] : "none";
}

WorkoutId coach_listed(uint32_t place)
{
	return (WorkoutId)(WORKOUT_NONE + 1 + place % COACH_LISTED);
}

static uint32_t place_of(WorkoutId workout)
{
	return workout > WORKOUT_NONE && workout < WORKOUTS ? (uint32_t)workout - WORKOUT_NONE - 1 : 0;
}

static float glide(float from, float to, double passed)
{
	return from + (to - from) * (1.0f - expf(-16.0f * (float)passed));
}

static void play(CoachOutput *output, Sound sound)
{
	output->sounds |= 1u << sound;
}

static void shake(const Coach *coach, CoachOutput *output, float low, float high, uint32_t ms)
{
	if (!coach->store.rumble)
		return;
	output->shake_low = low;
	output->shake_high = high;
	output->shake_ms = ms;
}

static void say(Coach *coach, const char *note)
{
	(void)put(coach->note, sizeof coach->note, "%s", note);
	coach->note_left = 3.5;
}

static void go(Coach *coach, Screen screen)
{
	coach->screen = screen;
	coach->screen_age = 0.0;
	coach->leaving = false;
	coach->leave_age = 0.0;
	coach->touched = coach->input.now;
}

// A workout's own page ------------------------------------------------------------------------------------------------

static void make_plan(Coach *coach)
{
	plan_make(coach->workout, coach->level, &coach->plan);
	coach->level = coach->plan.level;
	coach->move_count = 0;
	for (uint32_t i = 0; i < coach->plan.count && coach->move_count < COACH_MOVES_MAX; i++) {
		const MoveId move = coach->plan.steps[i].move;
		bool have = false;
		for (uint32_t at = 0; at < coach->move_count; at++)
			have = have || coach->moves[at] == move;
		if (!have)
			coach->moves[coach->move_count++] = move;
	}
	if (coach->move_at >= coach->move_count)
		coach->move_at = 0;
}

static void look_at(Coach *coach, WorkoutId workout)
{
	coach->workout = workout;
	coach->level = coach->store.level[workout];
	coach->move_at = 0;
	coach->move_age = 0.0;
	make_plan(coach);
}

static void go_home(Coach *coach)
{
	advice_for(&coach->store, coach->input.when, &coach->advice);
	look_at(coach, coach_listed(coach->choice));
	go(coach, SCREEN_HOME);
}

// The move shown goes on to the next after a while.
static void pass_moves(Coach *coach, double passed)
{
	coach->move_age += passed;
	const double once = move_get(coach->moves[coach->move_at])->seconds;
	if (coach->move_age > fmax(SHOW_SECONDS, once) + 0.5) {
		coach->move_at = (coach->move_at + 1) % coach->move_count;
		coach->move_age = 0.0;
	}
}

// What the Kinect sees ------------------------------------------------------------------------------------------------

// Another go at a move, to be counted from nothing.
static void begin_turn(Coach *coach)
{
	coach->reps_before += coach->reps;
	coach->reps = 0;
	coach->counted = 0;
	coach->rep_age = -100.0;
	coach->held = 0.0f;
	coach->missed = 0;
	coach->say = NULL;
	coach->turn++;
}

static void forget_turns(Coach *coach)
{
	begin_turn(coach);
	coach->reps_before = 0;
	coach->turn_step = UINT32_MAX;
	coach->turn_elapsed = 0.0;
}

static bool counting(const Coach *coach)
{
	return (coach->screen == SCREEN_PLAYER && session_step(&coach->session)->kind == STEP_WORK && !coach->menu_open) ||
		coach->screen == SCREEN_KINECT;
}

// Notices a new go at a move however it came about: the workout went on, or its user or the link had it go back or on.
static void watch_turns(Coach *coach)
{
	const Session *const session = &coach->session;
	if (coach->screen != SCREEN_PLAYER)
		return;
	if (session_step(session)->kind == STEP_WORK && (session->step != coach->turn_step || session->elapsed < coach->turn_elapsed)) {
		begin_turn(coach);
		coach->turn_step = session->step;
	}
	coach->turn_elapsed = session->elapsed;
}

// Whether a move is as long on the screen as the coach is tall.
static bool lies(MoveId move)
{
	return move_get(move)->mat && move != MOVE_BREATHE;
}

// A share on its way up to 1 or down to 0, all of which takes it so many seconds.
static float towards(float share, bool up, float passed, float seconds)
{
	return up ? fminf(share + passed / seconds, 1.0f) : fmaxf(share - passed / seconds, 0.0f);
}

// What the Kinect says of how they do it: of a pose as long as something is amiss in it, else for a while after a try that didn't
// count. Those of the quick exercises are too many to speak of the first ones.
static void watch_form(Coach *coach, const PlayerView *view)
{
	enum { QUICK_LEAST = 4 };
	const MoveId move = coach->screen == SCREEN_PLAYER ? session_step(&coach->session)->move : COACH_TRIED;
	const bool another = view->misses > coach->missed && (move_get(move)->kind != KIND_CARDIO || view->missed_on_end >= QUICK_LEAST);
	coach->held = view->held;
	coach->missed = view->misses;
	if (view->say && (view->holds || another)) {
		coach->say = view->say;
		coach->say_until = coach->age + (double)(view->holds ? SAYS_ON_SECONDS : SAYS_SECONDS);
	} else if (!view->say) {
		coach->say = view->holds ? coach->say : NULL;
	}
}

const char *coach_says(const Coach *coach, float *share)
{
	const float left = (float)(coach->say_until - coach->age);
	*share = coach->say && left > 0.0f && counting(coach) ? fminf(left / 0.3f, 1.0f) : 0.0f;
	return *share > 0.0f ? coach->say : NULL;
}

static void watch_player(Coach *coach, CoachOutput *output)
{
	const PlayerView *const view = coach->input.player;
	const float passed = (float)coach->input.passed;
	const MoveId move = coach->screen == SCREEN_PLAYER ? session_step(&coach->session)->move : MOVE_NONE;
	coach->seen_share = towards(coach->seen_share, view != NULL, passed, 0.4f);
	coach->there_share = towards(coach->there_share, view && view->stand != PLAYER_NOBODY, passed, 0.3f);
	coach->known_share = towards(coach->known_share, view && view->known, passed, 0.2f);
	coach->lying_share = towards(coach->lying_share, move != MOVE_NONE && lies(move), passed, 0.6f);
	coach->raised_share = towards(coach->raised_share, move == MOVE_SIDE_PLANK, passed, 0.6f);
	watch_turns(coach);
	if (!view)
		return;
	if (view->body.found) {
		const Vec at = view->body.joint[JOINT_HIPS];
		// At once where nothing was drawn before.
		const float share = coach->seen_share <= passed / 0.4f ? 1.0f : 1.0f - expf(-4.0f * passed);
		coach->seen_at = vec_mix(coach->seen_at, vec(at.x, 0.0f, at.z), share);
	}
	// The last one of a move may be told only once its rest has begun, so whose it is goes by the turn alone.
	if (view->turn != coach->turn)
		return;
	watch_form(coach, view);
	// Fewer than before: the watch had to begin anew, and counts from nothing.
	const uint32_t more = view->count >= coach->counted ? view->count - coach->counted : view->count;
	coach->counted = view->count;
	if (!more)
		return;
	coach->reps += more;
	coach->rep_age = coach->age;
	// Steps and punches are too many to be heard one by one.
	if (counting(coach) && (coach->screen == SCREEN_KINECT || move_get(move)->kind != KIND_CARDIO))
		play(output, SOUND_TAP);
}

// Whether the corner is to be there: where the settings want it, and beside the camera's own row in any case, as it shows how that
// goes.
static bool wants_view(const Coach *coach)
{
	return coach->store.view || (coach->screen == SCREEN_SETTINGS && coach->setting == SETTING_CAMERA);
}

bool coach_shows_view(const Coach *coach)
{
	if (coach->view_share <= 0.0f)
		return false;
	return coach->screen == SCREEN_DETAIL || coach->screen == SCREEN_PLAYER ||
		(coach->screen == SCREEN_SETTINGS && (coach->setting == SETTING_CAMERA || coach->setting == SETTING_VIEW));
}

// Y does it wherever the corner may be, whatever else goes on there.
static void turn_view(Coach *coach, CoachOutput *output)
{
	if (!(coach->input.pressed & PAD_Y))
		return;
	coach->store.view = !coach->store.view;
	output->keep = true;
	play(output, SOUND_PICK);
}

static void set_task(const Coach *coach, CoachOutput *output)
{
	// The picture is wanted until the corner has faded, too.
	output->task = (PlayerTask){ .move = MOVE_NONE, .side = LEFT, .turn = coach->turn, .counting = counting(coach),
		.sight = wants_view(coach) || coach->view_share > 0.0f || coach->screen == SCREEN_KINECT };
	if (coach->screen == SCREEN_PLAYER) {
		// During a rest that is the move to come, which the player gets ready for.
		output->task.move = session_step(&coach->session)->move;
		output->task.side = session_step(&coach->session)->side;
	} else if (coach->screen == SCREEN_KINECT) {
		output->task.move = COACH_TRIED;
	}
}

bool coach_claps(const Coach *coach)
{
	const Step *const step = session_step(&coach->session);
	return coach->screen == SCREEN_PLAYER && !coach->menu_open && step->kind == STEP_WORK && move_claps(step->move);
}

static void open_kinect(Coach *coach)
{
	coach->thuds_from = coach->input.kinect.thuds;
	coach->mirror_shown = false;
	forget_turns(coach);
	go(coach, SCREEN_KINECT);
}

// The workout under way -----------------------------------------------------------------------------------------------

static void begin(Coach *coach, uint32_t step, double worked)
{
	session_start_at(&coach->session, &coach->plan, step, worked);
	coach->menu_open = false;
	coach->landings = 0;
	coach->landing_age = -100.0;
	coach->breathing_in = false;
	forget_turns(coach);
	go(coach, SCREEN_PLAYER);
}

static void open_menu(Coach *coach)
{
	coach->menu_open = true;
	coach->menu_age = 0.0;
	coach->menu = MENU_CARRY_ON;
	coach->menu_at = 0.0f;
	coach->session.paused = true;
	coach->touched = coach->input.now;
}

static void close_menu(Coach *coach)
{
	coach->menu_open = false;
	coach->session.paused = false;
	coach->touched = coach->input.now;
}

static void finish(Coach *coach, bool whole, CoachOutput *output)
{
	const Session *const session = &coach->session;
	if (session->worked < LEAST_WORKED_SECONDS) {
		go_home(coach);
		return;
	}
	coach->result = (Done){ .when = coach->input.when, .workout = session->plan.workout, .level = session->plan.level,
		.seconds = (uint32_t)(session->worked + 0.5), .moves = session->moves_done, .whole = whole, .feel = FEEL_NONE };
	// Kept at once, in case the console is switched off here; how it felt is added when it's told.
	store_add_done(&coach->store, &coach->result);
	coach->feel = FEEL_GOOD;
	output->keep = true;
	play(output, SOUND_DONE);
	shake(coach, output, 0.5f, 0.5f, 400);
	go(coach, SCREEN_DONE);
}

static bool quiet_workout(const Coach *coach)
{
	return move_get(session_step(&coach->session)->move)->kind == KIND_BREATH;
}

static void take_events(Coach *coach, uint32_t events, CoachOutput *output)
{
	const bool quiet = quiet_workout(coach);
	if (events & EVENT_COUNT && !quiet) {
		play(output, SOUND_COUNT);
		shake(coach, output, 0.0f, 0.35f, 60);
	}
	if (events & EVENT_HALF && !quiet)
		play(output, SOUND_HALF);
	if (events & EVENT_TEN && !quiet)
		play(output, SOUND_TEN);
	if (events & EVENT_WORK) {
		play(output, quiet ? SOUND_HALF : SOUND_GO);
		shake(coach, output, 0.6f, 0.4f, 250);
		coach->breathing_in = false;
	}
	if (events & EVENT_REST) {
		play(output, SOUND_REST);
		shake(coach, output, 0.3f, 0.0f, 180);
	}
	if (events & EVENT_DONE)
		finish(coach, coach->session.moves_done * 4 >= coach->session.plan.moves * 3, output);
}

static void pick_menu(Coach *coach, CoachOutput *output)
{
	const MenuItem item = (MenuItem)coach->menu;
	close_menu(coach);
	if (item == MENU_SKIP)
		take_events(coach, session_skip(&coach->session), output);
	else if (item == MENU_AGAIN)
		take_events(coach, session_again(&coach->session), output);
	else if (item == MENU_END)
		finish(coach, false, output);
	else
		play(output, SOUND_PICK);
}

static void step_player(Coach *coach, CoachOutput *output)
{
	const CoachInput *const input = &coach->input;
	turn_view(coach, output);
	if (coach->menu_open) {
		if (input->repeated & (PAD_UP | PAD_DOWN)) {
			coach->menu = (coach->menu + (input->repeated & PAD_DOWN ? 1 : MENU_ITEMS - 1)) % MENU_ITEMS;
			play(output, SOUND_MOVE);
		}
		if (input->pressed & PAD_A) {
			pick_menu(coach, output);
		} else if (input->pressed & (PAD_B | PAD_START)) {
			close_menu(coach);
			play(output, SOUND_PICK);
		}
		return;
	}
	if (input->pressed & (PAD_A | PAD_B | PAD_START | PAD_BACK) || input->guide_open) {
		open_menu(coach);
		play(output, SOUND_BACK);
		return;
	}
	if (input->pressed & PAD_RIGHT) {
		take_events(coach, session_skip(&coach->session), output);
		return;
	}
	if (input->pressed & PAD_LEFT) {
		take_events(coach, session_back(&coach->session), output);
		return;
	}
	const Step *const step = session_step(&coach->session);
	const Move *const move = move_get(step->move);
	if (step->kind == STEP_WORK && move->jumps && input->kinect.thuds != coach->thuds_before) {
		coach->landings += input->kinect.thuds - coach->thuds_before;
		coach->landing_age = coach->age;
	}
	if (step->kind == STEP_WORK && move->kind == KIND_BREATH) {
		// A nudge in the hands as the breath turns, so it goes with closed eyes too.
		const double t = coach->stage.shown / move->seconds;
		const bool in = t - floor(t) < 0.4;
		if (in != coach->breathing_in)
			shake(coach, output, in ? 0.35f : 0.0f, in ? 0.0f : 0.25f, in ? 260 : 140);
		coach->breathing_in = in;
	}
	take_events(coach, session_pass(&coach->session, input->passed * input->speed), output);
}

// The other screens ---------------------------------------------------------------------------------------------------

static void step_home(Coach *coach, CoachOutput *output)
{
	const uint16_t pressed = coach->input.pressed;
	if (coach->leaving) {
		// Once they have said so the app is on its way out, and only waits for the camera.
		if (coach->leave_age > 0.0)
			return;
		if (pressed & PAD_A) {
			output->leave = true;
			coach->leave_age = coach->age;
			play(output, SOUND_BACK);
		} else if (pressed & (PAD_B | PAD_BACK)) {
			coach->leaving = false;
			play(output, SOUND_PICK);
		}
		return;
	}
	if (coach->input.repeated & (PAD_UP | PAD_DOWN)) {
		coach->choice = (coach->choice + (coach->input.repeated & PAD_DOWN ? 1 : COACH_LISTED - 1)) % COACH_LISTED;
		look_at(coach, coach_listed(coach->choice));
		play(output, SOUND_MOVE);
	}
	pass_moves(coach, coach->input.passed);
	if (pressed & PAD_A) {
		go(coach, SCREEN_DETAIL);
		play(output, SOUND_PICK);
	} else if (pressed & PAD_X) {
		go(coach, SCREEN_PROGRESS);
		play(output, SOUND_PICK);
	} else if (pressed & PAD_Y) {
		pulse_start(&coach->taps);
		coach->tap_age = -100.0;
		coach->pulse_kept = 0;
		go(coach, SCREEN_PULSE);
		play(output, SOUND_PICK);
	} else if (pressed & PAD_START) {
		coach->setting = SETTING_MUSIC;
		go(coach, SCREEN_SETTINGS);
		play(output, SOUND_PICK);
	} else if (pressed & (PAD_B | PAD_BACK)) {
		coach->leaving = true;
		play(output, SOUND_BACK);
	}
}

static void step_detail(Coach *coach, CoachOutput *output)
{
	const uint16_t repeated = coach->input.repeated;
	turn_view(coach, output);
	if (repeated & (PAD_LEFT | PAD_RIGHT)) {
		const int before = coach->level;
		coach->level += repeated & PAD_RIGHT ? 1 : -1;
		make_plan(coach);
		if (coach->level != before)
			play(output, SOUND_MOVE);
	}
	if (repeated & (PAD_UP | PAD_DOWN)) {
		coach->move_at = (coach->move_at + (repeated & PAD_DOWN ? 1 : coach->move_count - 1)) % coach->move_count;
		coach->move_age = 0.0;
		play(output, SOUND_MOVE);
	}
	pass_moves(coach, coach->input.passed);
	if (coach->input.pressed & (PAD_A | PAD_START)) {
		if (coach->store.level[coach->workout] != coach->level) {
			coach->store.level[coach->workout] = coach->level;
			output->keep = true;
		}
		begin(coach, 0, 0.0);
		play(output, SOUND_PICK);
	} else if (coach->input.pressed & (PAD_B | PAD_BACK)) {
		go_home(coach);
		play(output, SOUND_BACK);
	}
}

static void step_done(Coach *coach, CoachOutput *output)
{
	const uint16_t pressed = coach->input.pressed;
	if (coach->input.repeated & (PAD_LEFT | PAD_RIGHT)) {
		const int to = (int)coach->feel + (coach->input.repeated & PAD_RIGHT ? 1 : -1);
		if (to >= FEEL_EASY && to <= FEEL_HARD) {
			coach->feel = (Feel)to;
			play(output, SOUND_MOVE);
		}
	}
	if (!(pressed & (PAD_A | PAD_B | PAD_BACK | PAD_START)))
		return;
	if (pressed & (PAD_A | PAD_START) && coach->store.done_count > 0) {
		Done *const last = &coach->store.done[coach->store.done_count - 1];
		last->feel = coach->feel;
		coach->store.level[last->workout] = level_after(last->level, coach->feel, last->whole);
		output->keep = true;
		say(coach, "Saved. See you soon!");
	}
	play(output, SOUND_PICK);
	go_home(coach);
	coach->choice = place_of(coach->advice.workout);
	look_at(coach, coach_listed(coach->choice));
}

static void step_pulse(Coach *coach, CoachOutput *output)
{
	const uint16_t pressed = coach->input.pressed;
	if (pressed & (PAD_B | PAD_BACK)) {
		go_home(coach);
		play(output, SOUND_BACK);
		return;
	}
	if (pressed & PAD_X && coach->taps.count > 0) {
		pulse_start(&coach->taps);
		coach->pulse_kept = 0;
		play(output, SOUND_BACK);
	}
	// One taken is left standing for a moment, so that the last taps don't start another.
	if (!(pressed & PAD_A) || (coach->pulse_kept != 0 && coach->age - coach->tap_age < 1.5))
		return;
	if (coach->pulse_kept != 0) {
		pulse_start(&coach->taps);
		coach->pulse_kept = 0;
	}
	pulse_tap(&coach->taps, coach->input.now);
	coach->tap_age = coach->age;
	play(output, SOUND_TAP);
	if (!pulse_settled(&coach->taps))
		return;
	const Done *const last = coach->store.done_count ? &coach->store.done[coach->store.done_count - 1] : NULL;
	const When when = coach->input.when;
	// Within ten minutes of a workout's end it isn't a pulse at rest.
	coach->pulse_after = last && last->when.day == when.day && when.minute >= last->when.minute &&
		when.minute - last->when.minute <= 10;
	coach->pulse_kept = pulse_bpm(&coach->taps);
	store_add_pulse(&coach->store, &(Pulse){ .when = when, .bpm = coach->pulse_kept, .after = coach->pulse_after });
	output->keep = true;
	play(output, SOUND_REST);
	shake(coach, output, 0.4f, 0.2f, 200);
}

static void step_settings(Coach *coach, CoachOutput *output)
{
	const CoachInput *const input = &coach->input;
	Store *const store = &coach->store;
	if (input->repeated & (PAD_UP | PAD_DOWN)) {
		coach->setting = (coach->setting + (input->repeated & PAD_DOWN ? 1 : SETTINGS - 1)) % SETTINGS;
		play(output, SOUND_MOVE);
	}
	const int by = input->pressed & PAD_RIGHT ? 1 : input->pressed & PAD_LEFT ? -1 : 0;
	const bool pick = (input->pressed & PAD_A) != 0;
	if (coach->setting == SETTING_KINECT && (pick || by > 0)) {
		open_kinect(coach);
		play(output, SOUND_PICK);
		return;
	}
	if (by != 0 || pick) {
		if (coach->setting == SETTING_RUMBLE) {
			store->rumble = !store->rumble;
			shake(coach, output, 0.6f, 0.4f, 250);
		} else if (coach->setting == SETTING_CAMERA) {
			store->camera = !store->camera;
			coach->camera_blamed = false;
		} else if (coach->setting == SETTING_VIEW) {
			store->view = !store->view;
		} else {
			uint32_t *const level = coach->setting == SETTING_MUSIC ? &store->music : &store->sounds;
			// A goes round; left and right stop at the ends.
			const int to = pick ? (int)(*level + 1) % 4 : (int)*level + by;
			*level = to < 0 ? 0 : to > 3 ? 3 : (uint32_t)to;
		}
		play(output, SOUND_PICK);
		output->keep = true;
	}
	if (input->pressed & (PAD_B | PAD_BACK | PAD_START)) {
		go_home(coach);
		play(output, SOUND_BACK);
	}
}

static void step_kinect(Coach *coach, CoachOutput *output)
{
	// Who is seen needn't be felt.
	if (!coach->input.player && coach->input.kinect.thuds != coach->thuds_before) {
		coach->landing_age = coach->age;
		play(output, SOUND_THUD);
	}
	if (coach->input.pressed & PAD_X) {
		coach->thuds_from = coach->input.kinect.thuds;
		begin_turn(coach);
		play(output, SOUND_PICK);
	}
	if (coach->input.player && coach->input.pressed & PAD_Y) {
		output->look_again = true;
		say(coach, "Looking at the room again");
		play(output, SOUND_PICK);
	}
	if (coach->input.player && coach->input.pressed & PAD_A) {
		coach->mirror_shown = !coach->mirror_shown;
		play(output, SOUND_PICK);
	}
	if (coach->input.pressed & (PAD_B | PAD_BACK)) {
		go(coach, SCREEN_SETTINGS);
		play(output, SOUND_BACK);
	}
}

// All of it -----------------------------------------------------------------------------------------------------------

// Whether two claps have come that stand for the Start button: on a workout's page and during it. That carries on from the menu
// whatever is marked there, where A might end the workout.
static bool clapped(Coach *coach)
{
	const CoachInput *const input = &coach->input;
	if (input->pressed || input->repeated)
		coach->touched = input->now;
	const bool new = input->claps.pairs != coach->pairs_before;
	coach->pairs_before = input->claps.pairs;
	return new && input->claps.on && !input->guide_open &&
		(coach->screen == SCREEN_DETAIL || coach->screen == SCREEN_PLAYER) &&
		input->claps.began >= coach->touched + CLAPS_AFTER_SECONDS;
}

static Music music_for(WorkoutId workout)
{
	switch (workout) {
	case WORKOUT_FULL_BODY:
	case WORKOUT_CARDIO:
		return MUSIC_DRIVE;
	case WORKOUT_STRETCH:
	case WORKOUT_BREATHE:
		return MUSIC_CALM;
	default:
		return MUSIC_EASY;
	}
}

static void choose_music(const Coach *coach, CoachOutput *output)
{
	output->music = MUSIC_NONE;
	output->resting = false;
	if (coach->screen == SCREEN_PLAYER && !coach->menu_open) {
		output->music = music_for(coach->session.plan.workout);
		output->resting = session_step(&coach->session)->kind != STEP_WORK;
	} else if (coach->screen == SCREEN_SETTINGS && coach->setting == SETTING_MUSIC) {
		// So that its loudness can be heard.
		output->music = MUSIC_EASY;
	}
}

// Where the figure is on each screen, and what it shows.
static void aim_stage(Coach *coach, bool now)
{
	const uint32_t colour = workout_get(coach->screen == SCREEN_PLAYER ? coach->session.plan.workout : coach->workout)->argb;
	Stage *const stage = &coach->stage;
	switch (coach->screen) {
	case SCREEN_DETAIL:
		// Beside what the Kinect sees there is less room.
		stage_aim(stage, coach->store.view ? 740.0f : 900.0f, 520.0f, coach->store.view ? 208.0f : 226.0f, colour, now);
		stage_show(stage, coach->moves[coach->move_at], LEFT);
		break;
	case SCREEN_PLAYER: {
		const Step *const step = session_step(&coach->session);
		// The coach makes room for the player beside them, or above them if both lie.
		const bool seen = coach->input.player != NULL;
		const bool lying = lies(step->move);
		stage_aim(stage, !seen ? 404.0f : lying ? 330.0f : 266.0f, 566.0f, !seen ? 252.0f : lying ? 196.0f : 214.0f, colour, now);
		stage_show(stage, step->move, step->side);
		break;
	}
	default:
		stage_aim(stage, 1016.0f, 552.0f, 182.0f, colour, now);
		stage_show(stage, coach->moves[coach->move_at], LEFT);
		break;
	}
}

static uint32_t accent_for(const Coach *coach)
{
	switch (coach->screen) {
	case SCREEN_PLAYER:
		return session_step(&coach->session)->kind == STEP_WORK ? workout_get(coach->session.plan.workout)->argb : UI_REST;
	case SCREEN_PULSE:
		return 0xFFFF6B7A;
	case SCREEN_KINECT:
		return UI_GOOD;
	default:
		return workout_get(coach->screen == SCREEN_DONE ? coach->result.workout : coach->workout)->argb;
	}
}

void coach_step(Coach *coach, const CoachInput *input, CoachOutput *output)
{
	*output = (CoachOutput){ .sounds = 0 };
	const Screen before = coach->screen;
	const int32_t day_before = coach->input.when.day;
	coach->input = *input;
	output->clapped = clapped(coach);
	if (output->clapped)
		coach->input.pressed |= PAD_START;
	coach->age += input->passed;
	coach->screen_age += input->passed;
	coach->menu_age += input->passed;
	coach->note_left -= input->passed;
	switch (coach->screen) {
	case SCREEN_HOME:
		step_home(coach, output);
		break;
	case SCREEN_DETAIL:
		step_detail(coach, output);
		break;
	case SCREEN_PLAYER:
		step_player(coach, output);
		break;
	case SCREEN_DONE:
		step_done(coach, output);
		break;
	case SCREEN_PULSE:
		step_pulse(coach, output);
		break;
	case SCREEN_PROGRESS:
		if (input->pressed & (PAD_B | PAD_BACK | PAD_X)) {
			go_home(coach);
			play(output, SOUND_BACK);
		}
		break;
	case SCREEN_SETTINGS:
		step_settings(coach, output);
		break;
	default:
		step_kinect(coach, output);
		break;
	}
	coach->thuds_before = input->kinect.thuds;
	watch_player(coach, output);
	if (coach->screen == SCREEN_HOME && before == SCREEN_HOME && day_before != input->when.day)
		advice_for(&coach->store, input->when, &coach->advice);
	coach->choice_at = glide(coach->choice_at, (float)coach->choice, input->passed);
	coach->menu_at = glide(coach->menu_at, (float)coach->menu, input->passed);
	coach->setting_at = glide(coach->setting_at, (float)coach->setting, input->passed);
	coach->view_share = towards(coach->view_share, wants_view(coach), (float)input->passed, 0.3f);
	const uint32_t wanted = accent_for(coach);
	const uint32_t mixed = argb_mix(coach->accent, wanted, 1.0f - expf(-7.0f * (float)input->passed));
	coach->accent = mixed == coach->accent ? wanted : mixed;
	aim_stage(coach, false);
	// The figure stands still while the workout does.
	if (!(coach->screen == SCREEN_PLAYER && coach->menu_open))
		stage_pass(&coach->stage, input->passed);
	choose_music(coach, output);
	set_task(coach, output);
	output->clapping = coach_claps(coach);
	output->keep = output->keep && !coach->practice;
}

// Practising is for trying things out: from "on" to "off" nothing the coach does is kept.
static bool practise(Coach *coach, const char *value)
{
	const bool on = strcmp(value, "on") == 0;
	if (!on && strcmp(value, "off") != 0)
		return false;
	if (on && !coach->practice)
		coach->before = coach->store;
	if (!on && coach->practice) {
		coach->store = coach->before;
		advice_for(&coach->store, coach->input.when, &coach->advice);
	}
	coach->practice = on;
	return true;
}

void coach_open(Coach *coach, const char *kept, const CoachResume *resume, const CoachInput *input)
{
	memset(coach, 0, sizeof *coach);
	if (!kept || !store_parse(&coach->store, kept))
		store_reset(&coach->store);
	coach->input = *input;
	coach->thuds_before = input->kinect.thuds;
	coach->pairs_before = input->claps.pairs;
	coach->touched = input->now;
	coach->landing_age = -100.0;
	coach->tap_age = -100.0;
	coach->rep_age = -100.0;
	coach->feel = FEEL_GOOD;
	advice_for(&coach->store, input->when, &coach->advice);
	coach->choice = place_of(coach->advice.workout);
	look_at(coach, coach_listed(coach->choice));
	if (resume && resume->magic == RESUME_MAGIC && resume->screen < SCREENS && resume->workout > WORKOUT_NONE &&
		resume->workout < WORKOUTS) {
		if (resume->practice)
			(void)practise(coach, "on");
		coach->choice = resume->choice % COACH_LISTED;
		look_at(coach, (WorkoutId)resume->workout);
		coach->level = resume->level;
		make_plan(coach);
		go(coach, (Screen)resume->screen);
		if (coach->screen == SCREEN_KINECT) {
			open_kinect(coach);
		} else if (coach->screen == SCREEN_PLAYER) {
			// It waits for the user to be ready again.
			begin(coach, resume->step, resume->worked);
			coach->reps_before = resume->reps;
			open_menu(coach);
			say(coach, "Picked up where you left off");
		} else if (coach->screen == SCREEN_DONE) {
			// What it showed is in the store already.
			go_home(coach);
		}
	}
	coach->choice_at = (float)coach->choice;
	coach->view_share = coach->store.view ? 1.0f : 0.0f;
	coach->accent = accent_for(coach);
	aim_stage(coach, true);
}

void coach_resume(const Coach *coach, CoachResume *resume)
{
	const bool playing = coach->screen == SCREEN_PLAYER;
	*resume = (CoachResume){ .magic = RESUME_MAGIC,
		.screen = (uint32_t)coach->screen,
		.workout = (uint32_t)(playing ? coach->session.plan.workout : coach->workout),
		.level = playing ? coach->session.plan.level : coach->level,
		.step = playing ? coach->session.step : 0,
		.worked = playing ? (uint32_t)coach->session.worked : 0,
		.choice = coach->choice,
		.practice = coach->practice,
		.reps = playing ? coach->reps_before + coach->reps : 0 };
}

// From the live link --------------------------------------------------------------------------------------------------

static const char *const commands[] = { "screen", "open", "start", "level", "step", "skip", "back", "pause", "carry-on",
	"advice", "practice", "kinect-camera", "view" };

bool coach_knows(const char *name)
{
	for (uint32_t i = 0; i < sizeof commands / sizeof commands[0]; i++) {
		if (strcmp(commands[i], name) == 0)
			return true;
	}
	return false;
}

static bool obey(Coach *coach, const char *name, const char *value, CoachOutput *output)
{
	const bool playing = coach->screen == SCREEN_PLAYER;
	if (strcmp(name, "screen") == 0) {
		for (int i = 0; i < SCREENS; i++) {
			if (strcmp(value, screen_names[i]) != 0 || i == SCREEN_PLAYER || i == SCREEN_DONE)
				continue;
			if (i == SCREEN_HOME)
				go_home(coach);
			else if (i == SCREEN_KINECT)
				open_kinect(coach);
			else
				go(coach, (Screen)i);
			return true;
		}
		return false;
	}
	if (strcmp(name, "open") == 0 || strcmp(name, "start") == 0) {
		const WorkoutId workout = workout_find(value);
		if (workout == WORKOUT_NONE)
			return false;
		coach->choice = place_of(workout);
		look_at(coach, workout);
		if (name[0] == 's')
			begin(coach, 0, 0.0);
		else
			go(coach, SCREEN_DETAIL);
		return true;
	}
	if (strcmp(name, "level") == 0 && coach->screen == SCREEN_DETAIL) {
		coach->level = atoi(value);
		make_plan(coach);
		return true;
	}
	if (strcmp(name, "practice") == 0)
		return practise(coach, value);
	if (strcmp(name, "kinect-camera") == 0 || strcmp(name, "view") == 0) {
		bool *const set = strcmp(name, "view") == 0 ? &coach->store.view : &coach->store.camera;
		const bool on = strcmp(value, "on") == 0;
		if (!on && strcmp(value, "off") != 0)
			return false;
		output->keep = output->keep || on != *set;
		*set = on;
		coach->camera_blamed = coach->camera_blamed && !coach->store.camera;
		return true;
	}
	if (strcmp(name, "advice") == 0) {
		advice_for(&coach->store, coach->input.when, &coach->advice);
		return true;
	}
	if (!playing)
		return false;
	if (strcmp(name, "step") == 0) {
		const Plan plan = coach->session.plan;
		session_start_at(&coach->session, &plan, (uint32_t)atoi(value), coach->session.worked);
		coach->menu_open = false;
	} else if (strcmp(name, "skip") == 0) {
		take_events(coach, session_skip(&coach->session), output);
	} else if (strcmp(name, "back") == 0) {
		take_events(coach, session_back(&coach->session), output);
	} else if (strcmp(name, "pause") == 0) {
		open_menu(coach);
	} else if (strcmp(name, "carry-on") == 0) {
		close_menu(coach);
	} else {
		return false;
	}
	return true;
}

bool coach_command(Coach *coach, const char *name, const char *value, CoachOutput *output)
{
	const bool done = obey(coach, name, value, output);
	output->keep = output->keep && !coach->practice;
	return done;
}

size_t coach_state(const Coach *coach, char *text, size_t bytes)
{
	const Session *const session = &coach->session;
	const bool playing = coach->screen == SCREEN_PLAYER;
	const When when = coach->input.when;
	int year;
	int month;
	int date;
	day_date(when.day, &year, &month, &date);
	size_t used = put(text, bytes, ",\"screen\":\"%s\",\"workout\":\"%s\",\"level\":%d,\"clock\":\"%04d-%02d-%02d %02u:%02u\","
		"\"done\":%u,\"streak\":%u,\"pulses\":%u,\"advice\":\"%s\",\"music\":%u,\"sounds\":%u,\"rumble\":%s,\"kinect_camera\":%s,"
		"\"view\":%s,\"practice\":%s",
		screen_name(coach->screen), workout_key(playing ? session->plan.workout : coach->workout),
		playing ? session->plan.level : coach->level, year, month, date, (unsigned)(when.minute / 60),
		(unsigned)(when.minute % 60), (unsigned)coach->store.done_count,
		(unsigned)store_streak(&coach->store, when.day), (unsigned)coach->store.pulse_count,
		workout_key(coach->advice.workout), (unsigned)coach->store.music, (unsigned)coach->store.sounds,
		coach->store.rumble ? "true" : "false", coach->store.camera ? "true" : "false", coach->store.view ? "true" : "false",
		coach->practice ? "true" : "false");
	if (playing) {
		static const char *const kinds[] = { [STEP_READY] = "ready", [STEP_WORK] = "work", [STEP_REST] = "rest" };
		const Step *const step = session_step(session);
		used = put_more(text, bytes, used, ",\"step\":%u,\"steps\":%u,\"kind\":\"%s\",\"move\":\"%s\",\"side\":\"%s\","
			"\"left_s\":%.1f,\"all_left_s\":%.0f,\"worked_s\":%.0f,\"paused\":%s,\"landings\":%u,\"reps\":%u,\"reps_before\":%u,"
			"\"held_s\":%.1f",
			(unsigned)session->step, (unsigned)session->plan.count, kinds[step->kind], move_key(step->move),
			step->side == LEFT ? "left" : "right", session_left(session), session_all_left(session), session->worked,
			session->paused ? "true" : "false", (unsigned)coach->landings, (unsigned)coach->reps,
			(unsigned)coach->reps_before, (double)coach->held);
	}
	return used;
}
