// Draws the coach's screens, for a television across the room: large, few words, and the figure in the middle of it.

#include <math.h>
#include <string.h>

#include "coach.h"
#include "mirror.h"
#include "put.h"
#include "ui.h"

static const char *const day_letters[7] = { "M", "T", "W", "T", "F", "S", "S" };
static const char *const day_names[7] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" };
static const char *const month_names[12] = { "January", "February", "March", "April", "May", "June", "July", "August",
	"September", "October", "November", "December" };
static const char *const feel_words[FEELS] = { "", "Easy", "Good", "Hard" };

static const char *several(uint32_t count, const char *one, const char *more)
{
	return count == 1 ? one : more;
}

static uint32_t minutes_of(uint32_t seconds)
{
	const uint32_t minutes = (seconds + 30) / 60;
	return minutes ? minutes : 1;
}

static void put_clock(char *text, size_t bytes, double seconds)
{
	const uint32_t whole = (uint32_t)ceil(seconds);
	(void)put(text, bytes, "%u:%02u", (unsigned)(whole / 60), (unsigned)(whole % 60));
}

// A dimmed room with a panel in front of it.
static void draw_curtain(DrawList *list, float share)
{
	const uint32_t dark = argb_fade(0xC8060A12, share);
	draw_rect(list, 0.0f, 0.0f, DRAW_WIDTH, DRAW_HEIGHT, dark, dark);
}

static void draw_heading(DrawList *list, const char *title, const char *line)
{
	(void)draw_text(list, FONT_TITLE, UI_LEFT, 96.0f, DRAW_LEFT, UI_TEXT, title);
	(void)draw_text(list, FONT_SMALL, UI_LEFT, 130.0f, DRAW_LEFT, UI_SOFT, line);
}

// The figure is one and the same through all fades, so it never fades itself.
static void draw_figure(const Coach *coach, DrawList *list)
{
	const float alpha = list->alpha;
	const float dy = list->dy;
	list->alpha = 1.0f;
	list->dy = 0.0f;
	stage_draw(&coach->stage, list);
	list->alpha = alpha;
	list->dy = dy;
}

// Home ----------------------------------------------------------------------------------------------------------------

static void draw_week(const Coach *coach, DrawList *list)
{
	const int32_t today = coach->input.when.day;
	const uint32_t weekday = day_weekday(today);
	for (uint32_t i = 0; i < 7; i++) {
		const float x = UI_RIGHT - 17.0f - (float)(6 - i) * 46.0f;
		const bool done = i <= weekday && store_seconds_on(&coach->store, today - (int32_t)(weekday - i)) > 0;
		if (done) {
			draw_disc(list, x, 76.0f, 17.0f, UI_GOOD);
			ui_tick(list, x, 76.0f, 18.0f, 1.0f, UI_INK);
		} else {
			draw_disc(list, x, 76.0f, 17.0f, i == weekday ? UI_LINE : UI_PANEL);
		}
		if (i == weekday)
			draw_arc(list, x, 76.0f, 21.0f, 2.5f, 0.0f, 1.0f, UI_TEXT);
		(void)draw_text(list, FONT_SMALL, x, 124.0f, DRAW_CENTRE, i == weekday ? UI_TEXT : UI_DIM, day_letters[i]);
	}
	const uint32_t streak = store_streak(&coach->store, today);
	char text[48];
	if (streak > 1)
		(void)put(text, sizeof text, "%u days in a row", (unsigned)streak);
	else
		(void)put(text, sizeof text, "This week");
	const float x = UI_RIGHT - 34.0f - 6.0f * 46.0f - 24.0f;
	(void)draw_text(list, FONT_BODY, x, 76.0f + font_cap(FONT_BODY) / 2.0f, DRAW_RIGHT, streak > 1 ? UI_GOOD : UI_SOFT, text);
}

static const char *greeting(uint32_t minute)
{
	const uint32_t hour = minute / 60;
	return hour < 4 ? "Still up?" : hour < 12 ? "Good morning" : hour < 18 ? "Good afternoon" : "Good evening";
}

// How far a note is in, 0 to 1.
static float note_share(const Coach *coach)
{
	if (coach->note_left <= 0.0)
		return 0.0f;
	return fminf(ui_ease((float)((3.5 - coach->note_left) / 0.25)), ui_ease((float)(coach->note_left / 0.4)));
}

// A few words at the lower right, which a note takes the place of while it shows. Returns their width.
static float draw_footer(const Coach *coach, DrawList *list, uint32_t argb, const char *text)
{
	return draw_text(list, FONT_SMALL, UI_RIGHT, UI_HINTS_Y, DRAW_RIGHT, argb_fade(argb, 1.0f - note_share(coach)), text);
}

// What the buttons do, or why nothing answers them: controllers turn themselves off after a while. Returns where there is room
// for more.
static float draw_hints(const Coach *coach, DrawList *list, const UiHint *hints, uint32_t count)
{
	if (coach->input.pad_connected)
		return ui_hints(list, hints, count);
	return UI_LEFT + 30.0f + draw_text(list, FONT_SMALL, UI_LEFT, UI_HINTS_Y, DRAW_LEFT, UI_SOFT,
		"Controller off. Hold its Guide button to turn it on.");
}

// What two claps do, while somebody listens for them.
static void draw_claps(const Coach *coach, DrawList *list, float x, float y, DrawAlign align, float share, const char *text)
{
	if (coach->input.claps.on)
		(void)draw_text(list, FONT_SMALL, x, y, align, argb_fade(UI_SOFT, share), text);
}

// Whether it is no wonder that the pictures say nothing: a sensor that has only just started has no distances yet.
static bool still_starting(const Coach *coach)
{
	const PlayerView *const seen = coach->input.player;
	return coach->input.camera == COACH_CAMERA_STARTING && seen && (seen->dark || seen->sight.found == SIGHT_DARK);
}

static const char *kinect_sees(const Coach *coach)
{
	const PlayerView *const seen = coach->input.player;
	const SightFound found = seen->sight.found;
	if (still_starting(coach))
		return "Kinect camera starting";
	if (seen->dark)
		return "Kinect sees nothing";
	if (seen->stand == PLAYER_NOBODY && !seen->hidden)
		return "Kinect sees nobody";
	if (coach->input.drawn)
		return "A drawn person, not you";
	return found == SIGHT_SOMETHING || seen->hidden ? "Kinect sees something" : "Kinect sees you";
}

static void draw_kinect_chip(const Coach *coach, DrawList *list)
{
	const CoachKinect *const kinect = &coach->input.kinect;
	const char *const text = coach->input.player ? kinect_sees(coach) : !kinect->known ? "Looking for the Kinect"
		: !kinect->plugged ? "Kinect not plugged in" : kinect->ready ? "Kinect ready" : "Kinect warming up";
	const float width = draw_footer(coach, list, UI_DIM, text);
	ui_kinect(list, UI_RIGHT - width - 34.0f, UI_HINTS_Y - 10.0f, 42.0f,
		argb_fade(kinect->plugged && kinect->ready ? UI_GOOD : UI_DIM, 1.0f - note_share(coach)));
}

static void draw_list_of_workouts(const Coach *coach, DrawList *list)
{
	enum { TOP = 160, PITCH = 57, HIGH = 52 };
	const float marker = TOP + coach->choice_at * PITCH;
	draw_panel(list, UI_LEFT, marker, 440.0f, HIGH, 16.0f, argb_mix(UI_PANEL, coach->accent, 0.30f),
		argb_mix(UI_PANEL, coach->accent, 0.16f));
	draw_panel(list, UI_LEFT, marker + 10.0f, 5.0f, HIGH - 20.0f, 2.5f, coach->accent, coach->accent);
	for (uint32_t i = 0; i < COACH_LISTED; i++) {
		const WorkoutId id = coach_listed(i);
		const Workout *const workout = workout_get(id);
		const float y = TOP + (float)i * PITCH + HIGH / 2.0f;
		const bool picked = i == coach->choice;
		draw_disc(list, UI_LEFT + 30.0f, y, picked ? 8.0f : 6.0f, workout->argb);
		const float base = y + font_cap(FONT_BODY) / 2.0f;
		const float width = draw_text(list, FONT_BODY, UI_LEFT + 52.0f, base, DRAW_LEFT, picked ? UI_TEXT : UI_SOFT,
			workout->name);
		if (id == coach->advice.workout)
			(void)ui_pill(list, UI_LEFT + 52.0f + width + 14.0f, y + font_cap(FONT_SMALL) / 2.0f,
				argb_mix(UI_PANEL, workout->argb, 0.85f), UI_INK, "Today");
		Plan plan;
		plan_make(id, coach->store.level[id], &plan);
		char text[16];
		(void)put(text, sizeof text, "%u min", (unsigned)minutes_of(plan.seconds));
		(void)draw_text(list, FONT_SMALL, UI_LEFT + 422.0f, y + font_cap(FONT_SMALL) / 2.0f, DRAW_RIGHT,
			picked ? UI_SOFT : UI_DIM, text);
	}
}

static void draw_home(const Coach *coach, DrawList *list)
{
	const When when = coach->input.when;
	int year;
	int month;
	int date;
	day_date(when.day, &year, &month, &date);
	char text[96];
	(void)put(text, sizeof text, "%s %d %s \xC2\xB7 %u:%02u", day_names[day_weekday(when.day)], date, month_names[month - 1],
		(unsigned)(when.minute / 60), (unsigned)(when.minute % 60));
	draw_heading(list, greeting(when.minute), text);
	draw_week(coach, list);
	draw_list_of_workouts(coach, list);

	const Workout *const workout = workout_get(coach->workout);
	draw_panel(list, 532.0f, 160.0f, 684.0f, 451.0f, 26.0f, argb_mix(UI_PANEL, coach->accent, 0.24f),
		argb_mix(UI_INK, coach->accent, 0.10f));
	draw_figure(coach, list);
	(void)draw_text(list, FONT_TITLE, 566.0f, 226.0f, DRAW_LEFT, UI_TEXT, workout->name);
	(void)draw_text_box(list, FONT_BODY, 566.0f, 268.0f, 310.0f, DRAW_LEFT, UI_TEXT, workout->line);
	(void)put(text, sizeof text, "%u min \xC2\xB7 %s", (unsigned)minutes_of(coach->plan.seconds), level_name(coach->level));
	(void)draw_text(list, FONT_SMALL, 566.0f, 360.0f, DRAW_LEFT, UI_SOFT, text);
	if (coach->workout == coach->advice.workout) {
		(void)ui_pill(list, 566.0f, 470.0f, coach->accent, UI_INK, "Today's pick");
		(void)draw_text_box(list, FONT_SMALL, 566.0f, 512.0f, 300.0f, DRAW_LEFT, UI_TEXT, coach->advice.why);
	}
	(void)draw_text(list, FONT_SMALL, 1016.0f, 594.0f, DRAW_CENTRE, UI_SOFT, move_get(coach->stage.move)->name);

	static const UiHint hints[] = { { UI_A, "Open" }, { UI_X, "Progress" }, { UI_Y, "Pulse" }, { UI_START, "Settings" },
		{ UI_B, "Leave" } };
	(void)draw_hints(coach, list, hints, sizeof hints / sizeof hints[0]);
	draw_kinect_chip(coach, list);
	if (coach->leaving) {
		draw_curtain(list, 1.0f);
		draw_panel(list, 390.0f, 250.0f, 500.0f, 200.0f, 26.0f, UI_PANEL, UI_PANEL);
		// The camera takes a while to come to rest, which the app waits for before it ends.
		if (coach->leave_age > 0.0 && coach->age - coach->leave_age > 0.25) {
			(void)draw_text(list, FONT_HEAD, 640.0f, 338.0f, DRAW_CENTRE, UI_TEXT, "One moment");
			(void)draw_text(list, FONT_BODY, 640.0f, 384.0f, DRAW_CENTRE, UI_SOFT, "The Kinect's camera is stopping.");
			return;
		}
		(void)draw_text(list, FONT_HEAD, 640.0f, 320.0f, DRAW_CENTRE, UI_TEXT, "Back to Aurora?");
		(void)draw_text(list, FONT_BODY, 640.0f, 366.0f, DRAW_CENTRE, UI_SOFT, "Everything you did is kept.");
		static const UiHint answers[] = { { UI_A, "Leave" }, { UI_B, "Stay" } };
		ui_hints_middle(list, 640.0f, 418.0f, answers, sizeof answers / sizeof answers[0]);
	}
}

// What the Kinect sees, in a corner -----------------------------------------------------------------------------------

enum {
	VIEW_X = 916,
	VIEW_Y = 40,
	VIEW_WIDE = 300,
	VIEW_HIGH = 346,
	// The picture in it.
	VIEW_EDGE = 10,
	VIEW_ACROSS = VIEW_WIDE - 2 * VIEW_EDGE,
	VIEW_DOWN = VIEW_ACROSS * DRAW_SMALL_HEIGHT / DRAW_SMALL_WIDTH,
};

// Two lines under the picture: what there is, and what is amiss or to be done.
typedef struct {
	char what[32];
	const char *then;
	uint32_t what_argb, then_argb;
} ViewWords;

// Why no picture comes.
static ViewWords words_of_none(const Coach *coach)
{
	static const char *const searching[2] = { "Looking for the Kinect", "One moment" };
	static const char *const unplugged[2] = { "Kinect not plugged in", "Plug it into the console" };
	static const char *const warming[2] = { "Kinect warming up", "This takes a few seconds" };
	static const char *const blamed[2] = { "Camera is off", "It may have stopped the coach" };
	static const char *const words[COACH_CAMERAS][2] = {
		[COACH_CAMERA_OFF] = { "Camera is off", "Turn it on in the settings" },
		[COACH_CAMERA_IDLE] = { "Camera is on", "Its pictures aren't used" },
		[COACH_CAMERA_STOPPING] = { "Camera is stopping", "One moment" },
		[COACH_CAMERA_STARTING] = { "Camera starting", "This takes a few seconds" },
		[COACH_CAMERA_STOPPED] = { "The picture stopped", "Waiting for the next one" },
		[COACH_CAMERA_SILENT] = { "No picture comes", "The Kinect doesn't answer" },
	};
	const CoachKinect *const kinect = &coach->input.kinect;
	const CoachCamera camera = coach->input.camera;
	const char *const *const say = !kinect->known ? searching : !kinect->plugged ? unplugged
		: camera == COACH_CAMERA_OFF && coach->camera_blamed ? blamed
		: camera >= COACH_CAMERA_STARTING && !kinect->ready ? warming : words[camera];
	ViewWords said = { .then = say[1], .what_argb = UI_TEXT, .then_argb = UI_SOFT };
	(void)put(said.what, sizeof said.what, "%s", say[0]);
	return said;
}

static ViewWords words_of_seen(const Coach *coach)
{
	static const struct {
		const char *what;
		const char *then;
	} words[SIGHT_FOUNDS] = {
		[SIGHT_OFF] = { "One moment", "" },
		[SIGHT_DARK] = { "It can't see anything", "Is something over the lens?" },
		[SIGHT_LEARNING] = { "Looking at the room", "One moment" },
		[SIGHT_NOBODY] = { "Nobody found", "Step into view" },
		[SIGHT_HIDDEN] = { "Something's in the way", "It can't see all of you now" },
		[SIGHT_SOMETHING] = { "Something's there", "Move a little to show it's you" },
		[SIGHT_SOMEBODY] = { "Somebody", "Looking for arms and legs" },
		[SIGHT_PERSON] = { "Person found", "That's a good spot" },
	};
	static const char *const amiss[PLAYER_STANDS] = {
		[PLAYER_NEAR] = "Too close: step back",
		[PLAYER_FAR] = "Too far: come closer",
		[PLAYER_ASIDE] = "Come to the middle",
		[PLAYER_HEAD_OUT] = "Head out of view: step back",
		[PLAYER_FEET_OUT] = "Feet out of view: step back",
		[PLAYER_LOOKS_LOW] = "Tilt the Kinect up",
		[PLAYER_LOOKS_HIGH] = "Tilt the Kinect down",
		[PLAYER_SITS] = "Stand up, step back",
		[PLAYER_LEGS_HIDDEN] = "Something hides your legs",
	};
	static const char *const from[PLAYER_SIDES] = {
		[PLAYER_FRONT] = "From the front",
		[PLAYER_LEFT_SIDE] = "From the left",
		[PLAYER_BACK] = "From behind",
		[PLAYER_RIGHT_SIDE] = "From the right",
	};
	if (still_starting(coach))
		return words_of_none(coach);
	const PlayerView *const seen = coach->input.player;
	const Sight *const sight = &seen->sight;
	const bool there = sight->found == SIGHT_SOMEBODY || sight->found == SIGHT_PERSON;
	ViewWords said = { .then = words[sight->found].then, .what_argb = there ? UI_TEXT : UI_SOFT, .then_argb = UI_SOFT };
	if (there && sight->away > 0.0f)
		(void)put(said.what, sizeof said.what, "%s, %.1f m",
			sight->found == SIGHT_PERSON && from[seen->side] ? from[seen->side] : words[sight->found].what, (double)sight->away);
	else
		(void)put(said.what, sizeof said.what, "%s", words[sight->found].what);
	if (there && amiss[seen->stand]) {
		said.then = amiss[seen->stand];
		said.then_argb = UI_WARN;
	} else if (sight->found == SIGHT_PERSON) {
		if (sight->other)
			said.then = "Somebody else is there, too";
		else if (seen->stand == PLAYER_WELL)
			said.then_argb = UI_GOOD;
		else
			said.then = "One moment";
	} else if (sight->found != SIGHT_OFF && sight->found != SIGHT_LEARNING && !there) {
		said.then_argb = UI_WARN;
	}
	return said;
}

// A part's sign: a disc in its colour once it is seen, a ring while it is only supposed, and a grey dash if it isn't found.
static void draw_part_sign(DrawList *list, float x, float y, float r, uint32_t part, SightSure sure, uint32_t ground)
{
	if (sure == SURE_NOT) {
		draw_rect(list, x - r, y - 1.5f, 2.0f * r, 3.0f, UI_DIM, UI_DIM);
		return;
	}
	draw_disc(list, x, y, r, argb_fade(sight_colour(part), sure == SURE_SEEN ? 1.0f : 0.60f));
	if (sure == SURE_GUESSED)
		draw_disc(list, x, y, r * 0.55f, ground);
}

// And its name's colour: the part's own, so that the eye finds that in the picture, but for the dark ones, which are made lighter.
static uint32_t part_ink(uint32_t part, SightSure sure)
{
	if (sure != SURE_SEEN)
		return argb_fade(UI_DIM, 0.75f);
	return part >= PART_ARM && part < PART_LEG ? sight_colour(part) : argb_mix(sight_colour(part), UI_TEXT, 0.25f);
}

static SightSure sure_of(const PlayerView *seen, uint32_t part)
{
	return seen && seen->sight.found != SIGHT_OFF ? seen->sight.part[part] : SURE_NOT;
}

// The picture itself, or a dark place where it would be.
static void draw_sight(const Coach *coach, DrawList *list, float x, float y, float width, float thick)
{
	const PlayerView *const seen = coach->input.player;
	const float height = width * DRAW_SMALL_HEIGHT / DRAW_SMALL_WIDTH;
	if (seen && seen->sight.found != SIGHT_OFF) {
		const bool there = seen->sight.found == SIGHT_SOMEBODY || seen->sight.found == SIGHT_PERSON;
		sight_draw(list, &seen->sight, x, y, width, thick, there && seen->stand == PLAYER_WELL ? UI_GOOD : UI_WARN);
	} else {
		draw_rect(list, x, y, width, height, 0xFF0A0F1A, 0xFF0A0F1A);
		ui_kinect(list, x + width / 2.0f, y + height / 2.0f, width * 0.34f, UI_LINE);
	}
	// Nobody is to take a trial for their own picture.
	if (seen && coach->input.drawn)
		(void)ui_pill(list, x + 8.0f, y + 25.0f, UI_WARN, UI_INK, "Drawn, not you");
}

// Its picture, a bar of the colours from near to far, what it has found, and which parts of them.
static void draw_view(const Coach *coach, DrawList *list)
{
	static const uint8_t parts[2][3] = { { PART_HEAD, PART_ARM + LEFT, PART_ARM + RIGHT },
		{ PART_TRUNK, PART_LEG + LEFT, PART_LEG + RIGHT } };
	static const float across[3] = { 0.0f, 75.0f, 176.0f };
	if (coach->view_share <= 0.0f)
		return;
	const PlayerView *const seen = coach->input.player;
	const float alpha = list->alpha;
	list->alpha *= ui_ease(coach->view_share);
	const uint32_t low = argb_light(UI_PANEL, 0.80f);
	draw_panel(list, VIEW_X, VIEW_Y, VIEW_WIDE, VIEW_HIGH, 18.0f, UI_PANEL, low);
	const float left = VIEW_X + VIEW_EDGE;
	const float top = VIEW_Y + VIEW_EDGE;
	draw_sight(coach, list, left, top, VIEW_ACROSS, 2.5f);
	const float bar = top + VIEW_DOWN + 9.0f;
	const float base = bar + font_cap(FONT_SMALL) / 2.0f;
	const float near = draw_text(list, FONT_SMALL, left, base, DRAW_LEFT, UI_SOFT, "near") + 8.0f;
	const float far = draw_text(list, FONT_SMALL, left + VIEW_ACROSS, base, DRAW_RIGHT, UI_SOFT, "far") + 8.0f;
	sight_draw_bar(list, left + near, bar - 3.0f, VIEW_ACROSS - near - far, 6.0f, seen ? seen->sight.away : 0.0f);
	const ViewWords words = seen ? words_of_seen(coach) : words_of_none(coach);
	(void)draw_text(list, FONT_BODY, left, 301.0f, DRAW_LEFT, words.what_argb, words.what);
	(void)draw_text(list, FONT_SMALL, left, 325.0f, DRAW_LEFT, words.then_argb, words.then);
	for (uint32_t row = 0; row < 2; row++) {
		for (uint32_t i = 0; i < 3; i++) {
			const uint32_t part = parts[row][i];
			const SightSure sure = sure_of(seen, part);
			const float x = left + across[i];
			const float y = 352.0f + 24.0f * (float)row;
			draw_part_sign(list, x + 6.0f, y - 6.0f, 6.0f, part, sure, low);
			(void)draw_text(list, FONT_SMALL, x + 17.0f, y, DRAW_LEFT, part_ink(part, sure), sight_part_name(part));
		}
	}
	list->alpha = alpha;
}

// What Y does.
static UiHint view_hint(const Coach *coach)
{
	return (UiHint){ UI_Y, coach->store.view ? "Hide camera" : "Show camera" };
}

// A workout's own page ------------------------------------------------------------------------------------------------

static void draw_level(const Coach *coach, DrawList *list, float x, float y)
{
	draw_panel(list, x, y, 500.0f, 66.0f, 18.0f, UI_PANEL, argb_light(UI_PANEL, 0.86f));
	const float middle = y + 33.0f;
	(void)draw_text(list, FONT_BODY, x + 22.0f, middle + font_cap(FONT_BODY) / 2.0f, DRAW_LEFT, UI_SOFT, "Level");
	ui_arrow(list, x + 122.0f, middle, 18.0f, -1.0f, coach->level > LEVEL_LOWEST ? UI_TEXT : UI_LINE);
	(void)draw_text(list, FONT_BODY, x + 208.0f, middle + font_cap(FONT_BODY) / 2.0f, DRAW_CENTRE, UI_TEXT,
		level_name(coach->level));
	ui_arrow(list, x + 294.0f, middle, 18.0f, 1.0f, coach->level < LEVEL_HIGHEST ? UI_TEXT : UI_LINE);
	for (int i = LEVEL_LOWEST; i <= LEVEL_HIGHEST; i++) {
		const float place = (float)(i - LEVEL_LOWEST);
		const float high = 10.0f + place * 3.0f;
		draw_panel(list, x + 330.0f + place * 15.0f, middle + 18.0f - high, 9.0f, high, 3.0f,
			i <= coach->level ? coach->accent : UI_LINE, i <= coach->level ? coach->accent : UI_LINE);
	}
}

// Where the coach stands on it: they make room for what the Kinect sees (src/coach.c moves the figure there).
static float detail_middle(const Coach *coach)
{
	return 900.0f - 160.0f * ui_ease(coach->view_share);
}

static void draw_detail(const Coach *coach, DrawList *list)
{
	const Workout *const workout = workout_get(coach->workout);
	(void)draw_text(list, FONT_TITLE, UI_LEFT, 100.0f, DRAW_LEFT, UI_TEXT, workout->name);
	(void)draw_text_box(list, FONT_SMALL, UI_LEFT, 140.0f, 500.0f, DRAW_LEFT, UI_SOFT, workout->about);
	draw_level(coach, list, UI_LEFT, 266.0f);
	char text[64];
	const uint32_t minutes = minutes_of(coach->plan.seconds);
	(void)put(text, sizeof text, "%u %s \xC2\xB7 %u %s", (unsigned)minutes, several(minutes, "minute", "minutes"),
		(unsigned)coach->plan.moves, several(coach->plan.moves, "move", "moves"));
	(void)draw_text(list, FONT_BODY, UI_LEFT, 380.0f, DRAW_LEFT, UI_TEXT, text);
	// Two columns, down the first and then down the second.
	const uint32_t rows = (coach->move_count + 1) / 2 < 5 ? 5 : (coach->move_count + 1) / 2;
	for (uint32_t i = 0; i < coach->move_count; i++) {
		const float x = UI_LEFT + (float)(i / rows) * 260.0f;
		const float y = 428.0f + (float)(i % rows) * 36.0f;
		const bool shown = i == coach->move_at;
		draw_disc(list, x + 6.0f, y - font_cap(FONT_SMALL) / 2.0f, shown ? 6.0f : 4.0f, shown ? coach->accent : UI_LINE);
		(void)draw_text(list, FONT_SMALL, x + 24.0f, y, DRAW_LEFT, shown ? UI_TEXT : UI_DIM, move_get(coach->moves[i])->name);
	}
	draw_figure(coach, list);
	const Move *const move = move_get(coach->moves[coach->move_at]);
	const float middle = detail_middle(coach);
	(void)draw_text(list, FONT_HEAD, middle, 578.0f, DRAW_CENTRE, UI_TEXT, move->name);
	(void)draw_text(list, FONT_SMALL, middle, 610.0f, DRAW_CENTRE, UI_SOFT, move->cue);
	draw_claps(coach, list, UI_LEFT, 624.0f, DRAW_LEFT, 1.0f, "Clap twice to start");
	const UiHint hints[] = { { UI_A, "Start" }, { UI_ACROSS, "Level" }, { UI_UPRIGHT, "Moves" }, { UI_B, "Back" },
		view_hint(coach) };
	(void)draw_hints(coach, list, hints, sizeof hints / sizeof hints[0]);
	(void)draw_footer(coach, list, UI_DIM, "Stop if anything hurts. Unsure? Ask your doctor first.");
	draw_view(coach, list);
}

// The workout ---------------------------------------------------------------------------------------------------------

// The time that is left, `size` times as large as when it has the place to itself.
static void draw_ring(const Coach *coach, DrawList *list, float x, float y, float size)
{
	const Step *const step = session_step(&coach->session);
	const double left = session_left(&coach->session);
	const float gone = (float)(1.0 - left / step->seconds);
	draw_disc(list, x, y, 122.0f * size, argb_fade(UI_INK, 0.55f));
	draw_arc(list, x, y, 132.0f * size, 15.0f * size, 0.0f, 1.0f, UI_PANEL);
	draw_arc(list, x, y, 132.0f * size, 15.0f * size, gone, 1.0f, coach->accent);
	const uint32_t whole = (uint32_t)ceil(left);
	char text[16];
	const bool long_one = step->seconds >= 100;
	if (long_one)
		put_clock(text, sizeof text, left);
	else
		(void)put(text, sizeof text, "%u", (unsigned)whole);
	// The last three jump as they come.
	const float fresh = (float)((double)whole - left);
	const float pop = whole <= 3 && whole > 0 && !coach->session.paused ? 0.20f * expf(-7.0f * fresh) : 0.0f;
	const float scale = (long_one ? 0.58f : 1.0f) + pop;
	draw_text_scaled(list, FONT_HUGE, x, y + font_cap(FONT_HUGE) / 2.0f, scale * size, whole <= 3 ? coach->accent : UI_TEXT, text);
}

static void draw_steps(const Coach *coach, DrawList *list)
{
	const Session *const session = &coach->session;
	const uint32_t colour = workout_get(session->plan.workout)->argb;
	const float wide = UI_RIGHT - UI_LEFT;
	float x = UI_LEFT;
	for (uint32_t i = 0; i < session->plan.count; i++) {
		const Step *const step = &session->plan.steps[i];
		const float width = wide * (float)step->seconds / (float)session->plan.seconds;
		const bool work = step->kind == STEP_WORK;
		const float high = work ? 10.0f : 4.0f;
		const float top = 622.0f - high / 2.0f;
		const float bar = fmaxf(width - 3.0f, 1.0f);
		const uint32_t behind = work ? 0xFF2C3954 : 0xFF222D44;
		draw_rect(list, x, top, bar, high, behind, behind);
		const float done = i < session->step ? 1.0f
			: i == session->step ? (float)(1.0 - session_left(session) / step->seconds) : 0.0f;
		const uint32_t ink = work ? colour : argb_mix(behind, UI_REST, 0.6f);
		if (done > 0.0f)
			draw_rect(list, x, top, bar * done, high, ink, ink);
		x += width;
	}
}

static void draw_breath(const Coach *coach, DrawList *list)
{
	const Move *const move = move_get(MOVE_BREATHE);
	const double rounds = coach->stage.shown / move->seconds;
	const float t = (float)(rounds - floor(rounds));
	const float full = move_breath(t);
	// About the figure, wherever that is.
	const float size = coach->stage.scale / 252.0f;
	const float x = coach->stage.x;
	const float y = coach->stage.y - 186.0f * size;
	const float r = (150.0f + 82.0f * full) * size;
	draw_glow(list, x, y, r * 1.5f, 1.0f, argb_fade(coach->accent, 0.34f));
	draw_disc(list, x, y, r, argb_fade(coach->accent, 0.16f));
	draw_arc(list, x, y, r, 3.0f, 0.0f, 1.0f, argb_fade(coach->accent, 0.75f));
}

static const char *breath_word(const Coach *coach)
{
	const double rounds = coach->stage.shown / move_get(MOVE_BREATHE)->seconds;
	return rounds - floor(rounds) < 0.4 ? "Breathe in" : "And out";
}

static void draw_menu(const Coach *coach, DrawList *list)
{
	static const char *const items[MENU_ITEMS] = { "Carry on", "Skip this move", "Start this move again", "End the workout" };
	enum { TOP = 306, PITCH = 58, HIGH = 52 };
	const float share = ui_ease((float)(coach->menu_age / 0.2));
	draw_curtain(list, share);
	const float alpha = list->alpha;
	list->alpha *= share;
	// Clear of the time left, which has gone aside for what the Kinect sees.
	const float middle = 640.0f - 130.0f * ui_ease(coach->view_share);
	draw_panel(list, middle - 220.0f, 196.0f, 440.0f, 366.0f, 28.0f, UI_PANEL, argb_light(UI_PANEL, 0.80f));
	(void)draw_text(list, FONT_TITLE, middle, 268.0f, DRAW_CENTRE, UI_TEXT, "Paused");
	draw_panel(list, middle - 196.0f, TOP + coach->menu_at * PITCH, 392.0f, HIGH, 16.0f, argb_mix(UI_PANEL, coach->accent, 0.45f),
		argb_mix(UI_PANEL, coach->accent, 0.30f));
	for (uint32_t i = 0; i < MENU_ITEMS; i++)
		(void)draw_text(list, FONT_BODY, middle, TOP + (float)i * PITCH + HIGH / 2.0f + font_cap(FONT_BODY) / 2.0f,
			DRAW_CENTRE, i == coach->menu ? UI_TEXT : UI_SOFT, items[i]);
	draw_claps(coach, list, middle, 596.0f, DRAW_CENTRE, 1.0f, "Clap twice to carry on");
	list->alpha = alpha;
}

// What to tell someone the Kinect doesn't see well, in the few words there is room for; NULL if all is well.
static const char *stand_hint(PlayerStand stand)
{
	switch (stand) {
	case PLAYER_NOBODY:
		return "Step into view";
	case PLAYER_NEAR:
	case PLAYER_HEAD_OUT:
	case PLAYER_FEET_OUT:
		return "Step back a little";
	case PLAYER_LOOKS_LOW:
		return "Tilt the Kinect up";
	case PLAYER_LOOKS_HIGH:
		return "Tilt the Kinect down";
	case PLAYER_SITS:
		return "Stand up, step back";
	case PLAYER_LEGS_HIDDEN:
		return "Something hides your legs";
	case PLAYER_FAR:
		return "Come a little closer";
	case PLAYER_ASIDE:
		return "Come to the middle";
	default:
		return NULL;
	}
}

// The same beside the coach, where the corner may be hidden. It stands under the count, or in its place while nobody is there to be
// counted, so nothing is said of whoever only walks past.
static const char *hint_beside(const Coach *coach)
{
	const PlayerView *const seen = coach->input.player;
	return still_starting(coach) ? "The camera is starting" : seen->dark ? "It can't see anything"
		: seen->stand == PLAYER_NOBODY && seen->hidden ? "Something's in the way" : stand_hint(seen->stand);
}

// How much of the player's own colours is on the screen.
static float own_colours(const Coach *coach)
{
	return coach->input.pale ? 0.0f : coach->input.player->mirror.own;
}

// How fresh the last repetition is, 1 as it is counted.
static float fresh_rep(const Coach *coach)
{
	return expf(-5.0f * (float)(coach->age - coach->rep_age));
}

// A light behind somebody in their own colours, by which dark clothes stand out from the dark page. It flares up with every
// repetition, comes no sooner than the player themselves, and fades where somebody has just gone.
static void draw_light(const Coach *coach, DrawList *list, const MirrorView *view, uint32_t skin)
{
	const PlayerView *const seen = coach->input.player;
	const float own = own_colours(coach) * ui_ease(coach->there_share);
	if (!seen->body.found || own <= 0.0f)
		return;
	float x;
	float y;
	mirror_place(view, seen->body.joint[JOINT_WAIST], &x, &y);
	draw_glow(list, x, y, 1.1f * view->scale, 1.0f, argb_fade(skin, (0.36f + 0.34f * fresh_rep(coach)) * own));
}

// The player themselves, their joints over them; `width` is a bone's. The pale skin brightens with every repetition. In their own
// colours the joints are only hinted at.
static void draw_mirror(const Coach *coach, DrawList *list, const MirrorView *view, uint32_t skin, float width,
	uint32_t triangles_most)
{
	const PlayerView *const seen = coach->input.player;
	if (seen->stand == PLAYER_NOBODY)
		return;
	MirrorView at = *view;
	at.pale = coach->input.pale;
	if (seen->body.found)
		mirror_draw_shadow(list, &seen->body, &at);
	mirror_draw(list, &seen->mirror, &at, argb_mix(skin, UI_TEXT, 0.5f * fresh_rep(coach)), triangles_most);
	const float bones = ui_ease(coach->known_share) * (1.0f - 0.65f * own_colours(coach));
	if (seen->body.found && bones > 0.0f)
		mirror_draw_bones(list, &seen->body, &at, width, argb_fade(UI_TEXT, bones));
}

// The middle between the coach and the ring, where a player who stands is.
static const float BESIDE = 598.0f;

// Where the player is seen beside the coach. Lying down both are too long to be side by side, so the player is above the coach
// then, and farther up where the coach's arm would be behind them.
static MirrorView beside(const Coach *coach)
{
	const float lying = ui_ease(coach->lying_share);
	return (MirrorView){ .x = BESIDE - 292.0f * lying, .y = 566.0f - 196.0f * lying - 85.0f * ui_ease(coach->raised_share),
		.scale = 164.0f - 14.0f * lying, .centre = coach->seen_at };
}

static uint32_t beside_skin(const Coach *coach)
{
	return argb_mix(0xFF8593AE, coach->accent, 0.22f);
}

// It comes before the coach, whose hands may be raised into it.
static void draw_beside_light(const Coach *coach, DrawList *list)
{
	const float alpha = list->alpha;
	list->alpha *= ui_ease(coach->seen_share);
	const MirrorView view = beside(coach);
	draw_light(coach, list, &view, beside_skin(coach));
	list->alpha = alpha;
}

// How often the player has done it, or for how long; and under that what was missing, else what to do to be seen well, else what the
// number is.
static void draw_tally(const Coach *coach, DrawList *list, uint32_t number, float fresh, const char *what, const char *hint)
{
	char text[16];
	(void)put(text, sizeof text, "%u", (unsigned)number);
	draw_text_scaled(list, FONT_TITLE, BESIDE, 148.0f, 1.25f + 0.25f * fresh, argb_mix(UI_TEXT, coach->accent, fresh), text);
	float share;
	const char *const say = coach_says(coach, &share);
	const uint32_t argb = argb_fade(hint ? UI_WARN : UI_SOFT, 1.0f - share);
	(void)draw_text(list, FONT_SMALL, BESIDE, 176.0f, DRAW_CENTRE, argb, hint ? hint : what);
	if (!say)
		return;
	// Large enough for whoever is in the middle of it, and clear of the ring.
	const float middle = fminf(BESIDE, 750.0f - 0.5f * font_width(FONT_BODY, say));
	(void)draw_text(list, FONT_BODY, middle, 180.0f, DRAW_CENTRE, argb_fade(UI_WARN, share), say);
}

// Beside the coach, what the Kinect sees: the player, and above them how often they have done it, or what is amiss.
static void draw_beside(const Coach *coach, DrawList *list)
{
	enum { TRIANGLES_MOST = 7000 };
	const PlayerView *const seen = coach->input.player;
	const Step *const step = session_step(&coach->session);
	const Move *const move = move_get(step->move);
	const float alpha = list->alpha;
	list->alpha *= ui_ease(coach->seen_share);
	const MirrorView view = beside(coach);
	draw_mirror(coach, list, &view, beside_skin(coach), 3.5f, TRIANGLES_MOST);
	const char *const hint = hint_beside(coach);
	// Whoever stands too near, or before a sensor that looks too high, is counted all the same.
	const bool there = !still_starting(coach) && !seen->dark && seen->stand != PLAYER_NOBODY;
	// What is seen may still be of the move before, for a picture or two.
	const bool counted = (seen->counts && move->reps > 0) || coach->reps > 0;
	if (there && counted && (step->kind == STEP_WORK || coach->reps > 0)) {
		const float fresh = expf(-6.0f * (float)(coach->age - coach->rep_age));
		draw_tally(coach, list, coach->reps, fresh, "counted", hint);
	} else if (there && move->reps == 0 && step->kind == STEP_WORK && seen->holds) {
		draw_tally(coach, list, (uint32_t)coach->held, 0.0f, move_moves(step->move) ? "seconds done" : "seconds held", hint);
	} else if (hint) {
		(void)draw_text(list, FONT_SMALL, BESIDE, 150.0f, DRAW_CENTRE, still_starting(coach) ? UI_SOFT : UI_WARN, hint);
	} else if (move->reps == 0 && step->kind == STEP_WORK) {
		(void)draw_text(list, FONT_SMALL, view.x, 150.0f, DRAW_CENTRE, UI_SOFT, "You");
	}
	list->alpha = alpha;
}

static void draw_player(const Coach *coach, DrawList *list)
{
	const Session *const session = &coach->session;
	const Step *const step = session_step(session);
	const Move *const move = move_get(step->move);
	const bool breath = move->kind == KIND_BREATH && step->kind == STEP_WORK;
	const float middle = 976.0f;
	char text[96];
	if (breath)
		draw_breath(coach, list);
	if (coach->input.player)
		draw_beside_light(coach, list);
	draw_figure(coach, list);
	(void)draw_text(list, FONT_SMALL, UI_LEFT, 66.0f, DRAW_LEFT, UI_SOFT, workout_get(session->plan.workout)->name);
	if (coach->input.player) {
		draw_beside(coach, list);
	} else if (coach->landings > 0) {
		const float fresh = expf(-4.0f * (float)(coach->age - coach->landing_age));
		ui_kinect(list, UI_LEFT + 21.0f, 94.0f, 42.0f, argb_mix(UI_DIM, UI_GOOD, fresh));
		(void)put(text, sizeof text, "%u %s felt", (unsigned)coach->landings, several(coach->landings, "landing", "landings"));
		(void)draw_text(list, FONT_SMALL, UI_LEFT + 54.0f, 104.0f, DRAW_LEFT, argb_mix(UI_SOFT, UI_GOOD, fresh), text);
	}

	uint32_t number = 0;
	for (uint32_t i = 0; i <= session->step; i++)
		number += session->plan.steps[i].kind == STEP_WORK;
	number += step->kind != STEP_WORK;
	if (session->plan.moves > 1)
		(void)put(text, sizeof text, "%s %u of %u", step->kind == STEP_WORK ? "Move" : step->kind == STEP_READY
			? "Get ready \xC2\xB7 move" : "Rest \xC2\xB7 next is move", (unsigned)number, (unsigned)session->plan.moves);
	else
		(void)put(text, sizeof text, "%s", step->kind == STEP_WORK ? "Until the end" : "Get comfortable");
	// The ring, and the line above it, make room for what the Kinect sees.
	const float aside = ui_ease(coach->view_share);
	const float line = fminf(middle - 155.0f, VIEW_X - 12.0f - font_width(FONT_SMALL, text) / 2.0f);
	(void)draw_text(list, FONT_SMALL, middle + (line - middle) * aside, 66.0f, DRAW_CENTRE, step->kind == STEP_WORK ? UI_SOFT : UI_REST,
		text);
	draw_ring(coach, list, middle - 155.0f * aside, 232.0f, 1.0f - 0.42f * aside);

	if (move->sided)
		(void)put(text, sizeof text, "%s \xC2\xB7 %s", move->name, step->side == LEFT ? "left" : "right");
	else
		(void)put(text, sizeof text, "%s", breath ? breath_word(coach) : move->name);
	ui_fit(list, middle, 440.0f, 480.0f, DRAW_CENTRE, UI_TEXT, text);
	const float under = draw_text_box(list, FONT_BODY, middle, 484.0f, 470.0f, DRAW_CENTRE, UI_TEXT, move->cue);
	(void)draw_text_box(list, FONT_SMALL, middle, under + 36.0f, 470.0f, DRAW_CENTRE, UI_SOFT, move->tip);

	draw_steps(coach, list);
	const UiHint hints[] = { { UI_A, "Pause" }, { UI_ACROSS, "Back or skip" }, view_hint(coach) };
	const float after = draw_hints(coach, list, hints, sizeof hints / sizeof hints[0]);
	draw_claps(coach, list, after, UI_HINTS_Y, DRAW_LEFT, 1.0f - note_share(coach),
		coach_claps(coach) ? "Stand still, then clap twice to pause" : "Clap twice to pause");
	put_clock(text, sizeof text, session_all_left(session));
	const float width = draw_footer(coach, list, UI_SOFT, "to go");
	(void)draw_text(list, FONT_BODY, UI_RIGHT - width - 8.0f, UI_HINTS_Y, DRAW_RIGHT, argb_fade(UI_TEXT, 1.0f - note_share(coach)), text);
	if (coach->menu_open)
		draw_menu(coach, list);
	// Over the menu's curtain: a pause is when somebody goes and looks.
	draw_view(coach, list);
}

// After it ------------------------------------------------------------------------------------------------------------

static float scatter(uint32_t seed)
{
	seed = (seed ^ 61u) ^ (seed >> 16);
	seed *= 9;
	seed ^= seed >> 4;
	seed *= 0x27D4EB2Du;
	seed ^= seed >> 15;
	return (float)(seed & 0xFFFF) / 65536.0f;
}

static void draw_confetti(const Coach *coach, DrawList *list)
{
	static const uint32_t colours[] = { 0xFFFFC46B, 0xFFFF7D6B, 0xFF4FD8B0, 0xFF62B8FF, 0xFFA58BFF, 0xFFFF5F8F };
	const float age = (float)coach->screen_age;
	for (uint32_t i = 0; i < 90; i++) {
		const float late = scatter(i * 5 + 1) * 1.6f;
		const float t = age - late;
		const float y = -20.0f + t * (170.0f + 130.0f * scatter(i * 5 + 2));
		if (t < 0.0f || y > 740.0f)
			continue;
		const float x = scatter(i * 5 + 3) * DRAW_WIDTH + 26.0f * sinf(t * 2.2f + (float)i);
		const float turn = t * (2.0f + 3.0f * scatter(i * 5 + 4)) + (float)i;
		const float wide = 7.0f * cosf(turn * 1.7f);
		const float c = cosf(turn);
		const float s = sinf(turn);
		const float points[4][2] = { { x - wide * c + 5.0f * s, y - wide * s - 5.0f * c }, { x + wide * c + 5.0f * s,
			y + wide * s - 5.0f * c }, { x + wide * c - 5.0f * s, y + wide * s + 5.0f * c }, { x - wide * c - 5.0f * s,
			y - wide * s + 5.0f * c } };
		draw_shape(list, points, 4, argb_fade(colours[i % 6], fminf(1.0f, (740.0f - y) / 160.0f)));
	}
}

static void draw_done(const Coach *coach, DrawList *list)
{
	const Done *const result = &coach->result;
	if (result->whole)
		draw_confetti(coach, list);
	const float round = ui_ease((float)(coach->screen_age / 0.7));
	draw_disc(list, 280.0f, 330.0f, 122.0f, argb_fade(coach->accent, 0.16f));
	draw_arc(list, 280.0f, 330.0f, 132.0f, 15.0f, 0.0f, round, coach->accent);
	ui_tick(list, 280.0f, 330.0f, 130.0f, (float)((coach->screen_age - 0.5) / 0.4), UI_TEXT);
	(void)draw_text(list, FONT_TITLE, 500.0f, 160.0f, DRAW_LEFT, UI_TEXT, result->whole ? "Well done!" : "Good effort!");
	char text[96];
	(void)put(text, sizeof text, "%s \xC2\xB7 %s", workout_get(result->workout)->name, level_name(result->level));
	(void)draw_text(list, FONT_BODY, 500.0f, 202.0f, DRAW_LEFT, UI_SOFT, text);
	char number[16];
	put_clock(number, sizeof number, result->seconds);
	ui_tile(list, 500.0f, 236.0f, 220.0f, coach->accent, number, "minutes moved");
	const uint32_t reps = coach->reps_before + coach->reps;
	(void)put(number, sizeof number, "%u", (unsigned)(reps ? reps : result->moves));
	ui_tile(list, 748.0f, 236.0f, 220.0f, coach->accent, number, reps ? several(reps, "repetition", "repetitions")
		: several(result->moves, "move", "moves"));
	const uint32_t streak = store_streak(&coach->store, coach->input.when.day);
	(void)put(number, sizeof number, "%u", (unsigned)streak);
	ui_tile(list, 996.0f, 236.0f, 220.0f, coach->accent, number, several(streak, "day so far", "days in a row"));
	(void)draw_text(list, FONT_HEAD, 500.0f, 410.0f, DRAW_LEFT, UI_TEXT, "How did that feel?");
	for (int i = FEEL_EASY; i <= FEEL_HARD; i++) {
		const float x = 500.0f + (float)(i - FEEL_EASY) * 248.0f;
		const bool picked = i == (int)coach->feel;
		const uint32_t ground = picked ? coach->accent : UI_PANEL;
		draw_panel(list, x, 436.0f, 220.0f, 72.0f, 20.0f, ground, argb_light(ground, 0.88f));
		(void)draw_text(list, FONT_HEAD, x + 110.0f, 472.0f + font_cap(FONT_HEAD) / 2.0f, DRAW_CENTRE,
			picked ? UI_INK : UI_SOFT, feel_words[i]);
	}
	const int next = level_after(result->level, coach->feel, result->whole);
	(void)draw_text(list, FONT_SMALL, 500.0f, 546.0f, DRAW_LEFT, UI_SOFT, next > result->level
		? "Then the next one is a little longer." : next < result->level ? "Then the next one is a little shorter."
		: "Then the next one stays as it is.");
	static const UiHint hints[] = { { UI_A, "Save" }, { UI_ACROSS, "Choose" }, { UI_B, "Skip this" } };
	(void)draw_hints(coach, list, hints, sizeof hints / sizeof hints[0]);
}

// Pulse ---------------------------------------------------------------------------------------------------------------

static void draw_pulse_history(const Coach *coach, DrawList *list)
{
	enum { MOST = 14 };
	const Pulse *rest[MOST];
	uint32_t count = 0;
	uint32_t low = 999;
	uint32_t high = 0;
	for (uint32_t i = coach->store.pulse_count; i-- > 0 && count < MOST;) {
		const Pulse *const pulse = &coach->store.pulses[i];
		if (pulse->after)
			continue;
		rest[count++] = pulse;
		low = pulse->bpm < low ? pulse->bpm : low;
		high = pulse->bpm > high ? pulse->bpm : high;
	}
	if (count == 0) {
		(void)draw_text(list, FONT_SMALL, 560.0f, 566.0f, DRAW_LEFT, UI_DIM,
			"Take it now and then, sitting quietly, and a line appears here.");
		return;
	}
	(void)draw_text(list, FONT_SMALL, 560.0f, 498.0f, DRAW_LEFT, UI_SOFT, "At rest, lately");
	const float left = 580.0f;
	const float wide = 560.0f;
	const float span = fmaxf((float)(high - low), 12.0f);
	float before_x = 0.0f;
	float before_y = 0.0f;
	for (uint32_t i = 0; i < count; i++) {
		const Pulse *const pulse = rest[count - 1 - i];
		const float x = left + (count > 1 ? wide * (float)i / (float)(count - 1) : 0.0f);
		const float y = 586.0f - 50.0f * ((float)(pulse->bpm - low) + (span - (float)(high - low)) / 2.0f) / span;
		if (i > 0)
			draw_line(list, before_x, before_y, x, y, 4.0f, argb_fade(coach->accent, 0.7f));
		before_x = x;
		before_y = y;
		draw_disc(list, x, y, i + 1 == count ? 8.0f : 5.0f, i + 1 == count ? UI_TEXT : coach->accent);
		if (i + 1 == count || count <= 8 || i == 0) {
			char text[12];
			(void)put(text, sizeof text, "%u", (unsigned)pulse->bpm);
			(void)draw_text(list, FONT_SMALL, x, y - 14.0f, DRAW_CENTRE, i + 1 == count ? UI_TEXT : UI_DIM, text);
		}
	}
}

static void draw_pulse(const Coach *coach, DrawList *list)
{
	const float fresh = expf(-7.0f * (float)(coach->age - coach->tap_age));
	const float size = 230.0f * (1.0f + 0.14f * fresh);
	draw_glow(list, 290.0f, 330.0f, 250.0f, 1.0f, argb_fade(coach->accent, 0.20f + 0.35f * fresh));
	ui_heart(list, 290.0f, 330.0f, size, coach->accent);
	const uint32_t bpm = coach->pulse_kept ? coach->pulse_kept : pulse_bpm(&coach->taps);
	(void)draw_text(list, FONT_TITLE, 560.0f, 110.0f, DRAW_LEFT, UI_TEXT, "Count your pulse");
	if (coach->pulse_kept) {
		(void)draw_text_box(list, FONT_BODY, 560.0f, 158.0f, 640.0f, DRAW_LEFT, UI_TEXT, coach->pulse_after
			? "Saved, as taken right after a workout. It should come down within a few minutes."
			: "Saved. Taken at rest at about the same time of day, it tells you most.");
	} else {
		(void)draw_text_box(list, FONT_BODY, 560.0f, 158.0f, 640.0f, DRAW_LEFT, UI_TEXT,
			"Two fingers on your wrist, below the thumb, or on the side of your neck. Press A with every beat.");
	}
	char text[16];
	if (bpm)
		(void)put(text, sizeof text, "%u", (unsigned)bpm);
	else
		(void)put(text, sizeof text, "--");
	(void)draw_text(list, FONT_HUGE, 556.0f, 376.0f, DRAW_LEFT, bpm ? UI_TEXT : UI_LINE, text);
	(void)draw_text(list, FONT_BODY, 580.0f + font_width(FONT_HUGE, text), 376.0f, DRAW_LEFT, UI_SOFT, "beats a minute");
	for (uint32_t i = 0; i < PULSE_TAPS_WANTED; i++)
		draw_disc(list, 568.0f + (float)i * 28.0f, 420.0f, 8.0f, i < coach->taps.count ? coach->accent : UI_LINE);
	draw_pulse_history(coach, list);
	static const UiHint hints[] = { { UI_A, "Every beat" }, { UI_X, "Start over" }, { UI_B, "Back" } };
	(void)draw_hints(coach, list, hints, sizeof hints / sizeof hints[0]);
	(void)draw_footer(coach, list, UI_DIM, "Your own count, not a medical reading.");
}

// Progress ------------------------------------------------------------------------------------------------------------

static void draw_calendar(const Coach *coach, DrawList *list)
{
	enum { WEEKS = 5, ACROSS = 66, DOWN = 52, LEFT_AT = 64, TOP_AT = 330 };
	const int32_t today = coach->input.when.day;
	const int32_t first = today - (int32_t)day_weekday(today) - (WEEKS - 1) * 7;
	for (int32_t i = 0; i < 7; i++)
		(void)draw_text(list, FONT_SMALL, LEFT_AT + (float)i * ACROSS + 29.0f, TOP_AT - 14.0f, DRAW_CENTRE, UI_DIM,
			day_letters[i]);
	for (int32_t i = 0; i < WEEKS * 7; i++) {
		const int32_t day = first + i;
		const float x = LEFT_AT + (float)(i % 7) * ACROSS;
		const float y = TOP_AT + (float)(i / 7) * DOWN;
		const uint32_t seconds = store_seconds_on(&coach->store, day);
		int year;
		int month;
		int date;
		day_date(day, &year, &month, &date);
		// The longer it was, the fuller its colour; a quarter of an hour is all of it.
		const float share = seconds ? 0.35f + 0.65f * fminf((float)seconds / 900.0f, 1.0f) : 0.0f;
		const uint32_t ground = day > today ? argb_fade(UI_PANEL, 0.35f) : argb_mix(UI_PANEL, UI_GOOD, share);
		draw_panel(list, x, y, 58.0f, 44.0f, 11.0f, ground, ground);
		if (day == today)
			draw_outline(list, x - 3.0f, y - 3.0f, 64.0f, 50.0f, 13.0f, 2.5f, UI_TEXT);
		char text[8];
		(void)put(text, sizeof text, "%d", date);
		(void)draw_text(list, FONT_SMALL, x + 29.0f, y + 22.0f + font_cap(FONT_SMALL) / 2.0f, DRAW_CENTRE,
			seconds ? UI_INK : day > today ? UI_LINE : UI_DIM, text);
	}
}

static void draw_progress(const Coach *coach, DrawList *list)
{
	const Store *const store = &coach->store;
	draw_heading(list, "Your progress", "Every bit counts, and so does every day off.");
	uint32_t seconds = 0;
	for (uint32_t i = 0; i < store->done_count; i++)
		seconds += store->done[i].seconds;
	char text[64];
	(void)put(text, sizeof text, "%u", (unsigned)store->done_count);
	ui_tile(list, 64.0f, 160.0f, 264.0f, UI_TEXT, text, several(store->done_count, "workout", "workouts"));
	const uint32_t minutes = (seconds + 30) / 60;
	(void)put(text, sizeof text, "%u", (unsigned)minutes);
	ui_tile(list, 360.0f, 160.0f, 264.0f, UI_TEXT, text, several(minutes, "minute moved", "minutes moved"));
	const uint32_t streak = store_streak(store, coach->input.when.day);
	(void)put(text, sizeof text, "%u", (unsigned)streak);
	ui_tile(list, 656.0f, 160.0f, 264.0f, UI_GOOD, text, several(streak, "day so far", "days in a row"));
	(void)put(text, sizeof text, "%u", (unsigned)store_longest_streak(store));
	ui_tile(list, 952.0f, 160.0f, 264.0f, UI_TEXT, text, "your longest run");
	draw_calendar(coach, list);
	(void)draw_text(list, FONT_SMALL, 600.0f, 316.0f, DRAW_LEFT, UI_DIM, "Lately");
	if (store->done_count == 0)
		(void)draw_text_box(list, FONT_BODY, 600.0f, 364.0f, 560.0f, DRAW_LEFT, UI_SOFT,
			"Nothing yet. Your first workout shows up here, and on the calendar.");
	for (uint32_t i = 0; i < 6 && i < store->done_count; i++) {
		const Done *const done = &store->done[store->done_count - 1 - i];
		const Workout *const workout = workout_get(done->workout);
		const float y = 330.0f + (float)i * 43.0f;
		draw_panel(list, 600.0f, y, 616.0f, 37.0f, 10.0f, argb_fade(UI_PANEL, 0.7f), argb_fade(UI_PANEL, 0.7f));
		draw_disc(list, 622.0f, y + 18.5f, 6.0f, workout->argb);
		const float base = y + 18.5f + font_cap(FONT_SMALL) / 2.0f;
		(void)draw_text(list, FONT_SMALL, 642.0f, base, DRAW_LEFT, UI_TEXT, workout->name);
		int year;
		int month;
		int date;
		day_date(done->when.day, &year, &month, &date);
		const int32_t ago = coach->input.when.day - done->when.day;
		if (ago == 0)
			(void)put(text, sizeof text, "today");
		else if (ago == 1)
			(void)put(text, sizeof text, "yesterday");
		else
			(void)put(text, sizeof text, "%.3s %d %.3s", day_names[day_weekday(done->when.day)], date, month_names[month - 1]);
		(void)draw_text(list, FONT_SMALL, 880.0f, base, DRAW_LEFT, UI_SOFT, text);
		(void)put(text, sizeof text, "%u min", (unsigned)minutes_of(done->seconds));
		(void)draw_text(list, FONT_SMALL, 1110.0f, base, DRAW_RIGHT, UI_SOFT, text);
		(void)draw_text(list, FONT_SMALL, 1198.0f, base, DRAW_RIGHT, UI_DIM, done->whole ? feel_words[done->feel] : "part");
	}
	static const UiHint hints[] = { { UI_B, "Back" } };
	(void)draw_hints(coach, list, hints, 1);
	const Pulse *const pulse = store_resting_pulse(store);
	if (pulse) {
		(void)put(text, sizeof text, "Last pulse at rest: %u", (unsigned)pulse->bpm);
		(void)draw_footer(coach, list, UI_SOFT, text);
	}
}

// Settings and the Kinect ---------------------------------------------------------------------------------------------

static void draw_good_to_know(const Coach *coach, DrawList *list)
{
	const float x = 690.0f;
	(void)draw_text(list, FONT_HEAD, x, 208.0f, DRAW_LEFT, UI_TEXT, "Good to know");
	// The live link can fetch both, so nothing else is promised while it is on.
	const bool linked = coach->input.link_on;
	float y = draw_text_box(list, FONT_SMALL, x, 250.0f, 520.0f, DRAW_LEFT, UI_SOFT, linked
		? "Your workouts and pulses stay in a small file on this console, coach.txt. Only your Mac can fetch it, over the live link."
		: "Your workouts and pulses stay in a small file on this console, coach.txt. Nothing is sent anywhere.");
	y = draw_text_box(list, FONT_SMALL, x, y + 48.0f, 520.0f, DRAW_LEFT, UI_SOFT, !coach->input.player || coach->input.player->dark
		? "The coach doesn't see you now, as the Kinect's camera shows it nothing. It can feel you land, though, if your floor passes it on."
		: linked ? "The coach sees you through the Kinect and counts along. What it sees is forgotten at once, unless your Mac asks for a picture over the live link."
		: "The coach sees you through the Kinect and counts along. What it sees is looked at and forgotten: no picture is kept or sent.");
	(void)draw_text_box(list, FONT_SMALL, x, y + 48.0f, 520.0f, DRAW_LEFT, UI_SOFT, linked
		? coach->input.link_used ? "The live link to your Mac is on, and in use." : "The live link to your Mac is on."
		: "The live link is off.");
}

static void draw_settings(const Coach *coach, DrawList *list)
{
	static const char *const names[SETTINGS] = { "Music", "Sounds", "Rumble", "Kinect camera", "Camera view", "Kinect check" };
	static const char *const levels[] = { "Off", "Quiet", "Normal", "Loud" };
	enum { TOP = 160, PITCH = 75, HIGH = 66 };
	draw_heading(list, "Settings", "They're kept on this console.");
	for (uint32_t i = 0; i < SETTINGS; i++) {
		const float y = TOP + (float)i * PITCH;
		draw_panel(list, UI_LEFT, y, 560.0f, HIGH, 18.0f, argb_fade(UI_PANEL, 0.6f), argb_fade(UI_PANEL, 0.6f));
	}
	draw_panel(list, UI_LEFT, TOP + coach->setting_at * PITCH, 560.0f, HIGH, 18.0f, argb_mix(UI_PANEL, coach->accent, 0.38f),
		argb_mix(UI_PANEL, coach->accent, 0.24f));
	for (uint32_t i = 0; i < SETTINGS; i++) {
		const float middle = TOP + (float)i * PITCH + HIGH / 2.0f;
		const float base = middle + font_cap(FONT_BODY) / 2.0f;
		const bool picked = i == coach->setting;
		(void)draw_text(list, FONT_BODY, UI_LEFT + 26.0f, base, DRAW_LEFT, picked ? UI_TEXT : UI_SOFT, names[i]);
		if (i == SETTING_KINECT) {
			ui_arrow(list, UI_LEFT + 526.0f, middle, 18.0f, 1.0f, picked ? UI_TEXT : UI_DIM);
			continue;
		}
		const uint32_t level = i == SETTING_MUSIC ? coach->store.music : coach->store.sounds;
		const bool either = i == SETTING_RUMBLE || i == SETTING_CAMERA || i == SETTING_VIEW;
		const bool on = i == SETTING_RUMBLE ? coach->store.rumble : i == SETTING_CAMERA ? coach->store.camera : coach->store.view;
		(void)draw_text(list, FONT_BODY, UI_LEFT + 420.0f, base, DRAW_CENTRE, UI_TEXT, either ? (on ? "On" : "Off") : levels[level]);
		ui_arrow(list, UI_LEFT + 322.0f, middle, 18.0f, -1.0f, picked && (either || level > 0) ? UI_TEXT : UI_LINE);
		ui_arrow(list, UI_LEFT + 518.0f, middle, 18.0f, 1.0f, picked && (either || level < 3) ? UI_TEXT : UI_LINE);
	}
	// It is to be seen while it is chosen, as the music is to be heard.
	if (coach_shows_view(coach)) {
		draw_view(coach, list);
		(void)draw_text_box(list, FONT_SMALL, 690.0f, 430.0f, 520.0f, DRAW_LEFT, argb_fade(UI_SOFT, ui_ease(coach->view_share)),
			coach->setting == SETTING_VIEW ? "During a workout this is in the corner. Y hides it there, and brings it back."
			: coach->camera_blamed ? "The coach stopped last time, perhaps because of the camera, so the camera is off now. Turn it on to try again. If the picture ever freezes, switch the console off and on."
			: coach->input.link_on ? "The camera starts with the coach, finds you and counts along. What it sees is forgotten at once, unless your Mac asks for a picture over the live link."
			: "The camera starts with the coach, finds you and counts along. What it sees is looked at and forgotten: no picture is kept or sent.");
	} else {
		draw_good_to_know(coach, list);
	}
	static const UiHint hints[] = { { UI_ACROSS, "Change" }, { UI_UPRIGHT, "Choose" }, { UI_B, "Back" } };
	(void)draw_hints(coach, list, hints, sizeof hints / sizeof hints[0]);
	draw_kinect_chip(coach, list);
}

// Where the player stands before the sensor, seen from above: what it sees, and where in that it sees them best.
static void draw_map(const Coach *coach, DrawList *list, float x, float y, float scale)
{
	enum { PIECES = 16 };
	// Half of what the sensor sees across, radians; and metres.
	static const float half = 0.497f;
	static const float bands[][2] = { { 0.8f, 4.4f }, { 2.0f, 3.4f } };
	const PlayerView *const seen = coach->input.player;
	for (uint32_t band = 0; band < 2; band++) {
		DrawCorner lines[2][PIECES + 1];
		const uint32_t ink = band ? argb_fade(UI_GOOD, 0.30f) : argb_fade(UI_LINE, 0.85f);
		for (uint32_t i = 0; i <= PIECES; i++) {
			const float turn = half * (2.0f * (float)i / PIECES - 1.0f);
			for (uint32_t end = 0; end < 2; end++) {
				const float far = bands[band][end] * scale;
				lines[end][i] = (DrawCorner){ x + sinf(turn) * far, y + cosf(turn) * far, ink };
			}
		}
		draw_strip(list, lines[0], lines[1], PIECES + 1);
	}
	ui_kinect(list, x, y, 46.0f, UI_GOOD);
	if (seen->stand == PLAYER_NOBODY)
		return;
	const bool well = seen->stand == PLAYER_WELL;
	const float at_x = x + (seen->body.found ? coach->seen_at.x : 0.0f) * scale;
	const float at_y = y + fminf(seen->away, 4.6f) * scale;
	const uint32_t ink = well ? UI_GOOD : UI_WARN;
	draw_glow(list, at_x, at_y, 34.0f, 1.0f, argb_fade(ink, 0.6f));
	if (seen->side != PLAYER_ANY_SIDE) {
		// A nose, to where they look.
		static const char *const faces[PLAYER_SIDES] = {
			[PLAYER_FRONT] = "Facing the Kinect",
			[PLAYER_LEFT_SIDE] = "Left side to the Kinect",
			[PLAYER_BACK] = "Back to the Kinect",
			[PLAYER_RIGHT_SIDE] = "Right side to the Kinect",
		};
		const float to_x = sinf(seen->body.turned);
		const float to_y = -cosf(seen->body.turned);
		draw_line(list, at_x + 6.0f * to_x, at_y + 6.0f * to_y, at_x + 19.0f * to_x, at_y + 19.0f * to_y, 6.0f, UI_TEXT);
		(void)draw_text(list, FONT_SMALL, x, y + 4.86f * scale, DRAW_CENTRE, UI_SOFT, faces[seen->side]);
	}
	draw_disc(list, at_x, at_y, 10.0f, UI_TEXT);
	draw_disc(list, at_x, at_y, 7.0f, ink);
}

static const char *const stands[PLAYER_STANDS] = {
	[PLAYER_NOBODY] = "Nobody there. Step in front of it, two to three metres away.",
	[PLAYER_NEAR] = "Too close to see all of you. Take a step back.",
	[PLAYER_FAR] = "A little far off. Come a step closer.",
	[PLAYER_ASIDE] = "You're half out of its sight. Come to the middle.",
	[PLAYER_HEAD_OUT] = "It can't see your head. Take a step back.",
	[PLAYER_FEET_OUT] = "It can't see your feet. Take a step back.",
	[PLAYER_LOOKS_LOW] = "It can't see your head. Tilt the Kinect up a little.",
	[PLAYER_LOOKS_HIGH] = "It can't see your feet. Tilt the Kinect down a little.",
	[PLAYER_SITS] = "Stand up and step back, so it can see all of you.",
	[PLAYER_LEGS_HIDDEN] = "Something hides your legs. Move it aside, or step out from behind it.",
	[PLAYER_WELL] = "That's a good spot. Do a few squats: it counts them.",
};

// What the Kinect makes of it, over either view.
static const char *kinect_finds(const Coach *coach)
{
	static const char *const founds[SIGHT_FOUNDS] = {
		[SIGHT_DARK] = "It can't see anything. Is something over the lens?",
		[SIGHT_HIDDEN] = "Something is between you and the Kinect.",
		[SIGHT_SOMETHING] = "Something's there, but it hasn't moved yet. Move a little to show it's you.",
	};
	const PlayerView *const seen = coach->input.player;
	const SightFound found = seen->dark ? SIGHT_DARK : seen->sight.found;
	if (still_starting(coach))
		return "The camera is starting. This takes a few seconds.";
	if (founds[found])
		return founds[found];
	return found == SIGHT_SOMEBODY && seen->stand == PLAYER_WELL ? "Somebody is there. It's still looking for arms and legs."
		: stands[seen->stand];
}

// Under the count, a few words about the page; but after a squat that wasn't one, what was missing in it.
static void draw_missing(const Coach *coach, DrawList *list, const char *about)
{
	float share;
	const char *const say = coach_says(coach, &share);
	(void)draw_text_box(list, FONT_SMALL, 700.0f, 546.0f, 516.0f, DRAW_LEFT, argb_fade(UI_SOFT, 1.0f - share), about);
	if (!say)
		return;
	(void)draw_text(list, FONT_SMALL, UI_RIGHT, 546.0f, DRAW_RIGHT, argb_fade(UI_SOFT, share), "Not counted:");
	(void)draw_text(list, FONT_BODY, UI_RIGHT, 582.0f, DRAW_RIGHT, argb_fade(UI_WARN, share), say);
}

// The Kinect's page once its pictures come: how far off everything is, and which part of the player is which.
static void draw_found(const Coach *coach, DrawList *list)
{
	static const uint8_t parts[] = { PART_HEAD, PART_TRUNK, PART_ARM + LEFT, PART_ARM + RIGHT, PART_LEG + LEFT, PART_LEG + RIGHT };
	enum { ACROSS = 512, LEFT_AT = 114, TOP_AT = 172, BAR_AT = 566 };
	const PlayerView *const seen = coach->input.player;
	draw_heading(list, "What the Kinect sees", kinect_finds(coach));
	draw_panel(list, UI_LEFT, 160.0f, 612.0f, 452.0f, 26.0f, UI_PANEL, argb_light(UI_PANEL, 0.80f));
	draw_sight(coach, list, LEFT_AT, TOP_AT, ACROSS, 4.5f);
	sight_draw_bar(list, LEFT_AT, BAR_AT, ACROSS, 8.0f, seen->sight.away);
	char text[64];
	for (uint32_t metres = 1; metres <= 5; metres++) {
		(void)put(text, sizeof text, "%u m", (unsigned)metres);
		(void)draw_text(list, FONT_SMALL, LEFT_AT + sight_along((float)metres) * ACROSS, 598.0f, DRAW_CENTRE, UI_SOFT, text);
	}

	draw_panel(list, 700.0f, 160.0f, 240.0f, 290.0f, 22.0f, UI_PANEL, argb_light(UI_PANEL, 0.80f));
	draw_map(coach, list, 820.0f, 196.0f, 50.0f);
	const uint32_t low = argb_light(UI_PANEL, 0.80f);
	draw_panel(list, 956.0f, 160.0f, 260.0f, 290.0f, 22.0f, UI_PANEL, low);
	for (uint32_t i = 0; i < sizeof parts; i++) {
		const SightSure sure = sure_of(seen, parts[i]);
		const float y = 200.0f + 44.0f * (float)i;
		draw_part_sign(list, 980.0f, y - font_cap(FONT_BODY) / 2.0f, 8.0f, parts[i], sure, argb_light(UI_PANEL, 0.90f));
		(void)draw_text(list, FONT_BODY, 998.0f, y, DRAW_LEFT, part_ink(parts[i], sure), sight_part_name(parts[i]));
		(void)draw_text(list, FONT_SMALL, 1200.0f, y, DRAW_RIGHT, sure == SURE_SEEN ? UI_GOOD : sure == SURE_GUESSED ? UI_WARN : UI_DIM,
			sure == SURE_SEEN ? "seen" : sure == SURE_GUESSED ? "guessed" : "not seen");
	}

	if (seen->sight.away > 0.0f) {
		(void)put(text, sizeof text, "%.1f m away", (double)seen->sight.away);
		(void)draw_text(list, FONT_HEAD, 700.0f, 508.0f, DRAW_LEFT, UI_TEXT, text);
	}
	const float fresh = fresh_rep(coach);
	(void)put(text, sizeof text, "%u %s", (unsigned)coach->reps, several(coach->reps, "squat", "squats"));
	(void)draw_text(list, FONT_HEAD, UI_RIGHT, 508.0f, DRAW_RIGHT, argb_mix(UI_TEXT, UI_GOOD, fresh), text);
	draw_missing(coach, list, coach->input.link_on
		? "Near is bright and far is dark. Bright lines are seen, faint ones guessed. A picture leaves the console only if your Mac asks for one."
		: "Near is bright and far is dark. Bright lines are seen, faint ones guessed. No picture is kept or sent.");
	static const UiHint hints[] = { { UI_A, "Show the mirror" }, { UI_X, "Count from zero" }, { UI_Y, "Look at the room again" },
		{ UI_B, "Back" } };
	(void)draw_hints(coach, list, hints, sizeof hints / sizeof hints[0]);
}

// And as a mirror.
static void draw_seen(const Coach *coach, DrawList *list)
{
	enum { TRIANGLES_MOST = 9000 };
	const PlayerView *const seen = coach->input.player;
	draw_heading(list, "What the Kinect sees", kinect_finds(coach));
	const float middle = 370.0f;
	draw_panel(list, UI_LEFT, 160.0f, 612.0f, 452.0f, 26.0f, argb_mix(UI_PANEL, coach->accent, 0.16f), argb_mix(UI_INK, UI_PANEL, 0.6f));
	// They go to and fro as in a mirror, but not beyond its frame.
	const float x = coach->seen_at.x;
	const MirrorView view = { .x = middle, .y = 574.0f, .scale = 190.0f,
		.centre = { x - fminf(fmaxf(x, -0.6f), 0.6f), 0.0f, coach->seen_at.z } };
	const uint32_t skin = argb_mix(0xFF8593AE, coach->accent, 0.15f);
	draw_light(coach, list, &view, skin);
	draw_mirror(coach, list, &view, skin, 4.5f, TRIANGLES_MOST);

	draw_panel(list, 700.0f, 160.0f, 264.0f, 290.0f, 22.0f, UI_PANEL, argb_light(UI_PANEL, 0.80f));
	draw_map(coach, list, 832.0f, 196.0f, 50.0f);
	draw_panel(list, 988.0f, 160.0f, 228.0f, 290.0f, 22.0f, UI_PANEL, argb_light(UI_PANEL, 0.80f));
	const float fresh = expf(-6.0f * (float)(coach->age - coach->rep_age));
	draw_glow(list, 1102.0f, 290.0f, 110.0f, 1.0f, argb_fade(UI_GOOD, 0.10f + 0.45f * fresh));
	char text[64];
	(void)put(text, sizeof text, "%u", (unsigned)coach->reps);
	draw_text_scaled(list, FONT_HUGE, 1102.0f, 330.0f, 0.86f + 0.14f * fresh, argb_mix(UI_TEXT, UI_GOOD, fresh), text);
	(void)draw_text(list, FONT_BODY, 1102.0f, 392.0f, DRAW_CENTRE, UI_SOFT, several(coach->reps, "squat", "squats"));

	if (seen->stand != PLAYER_NOBODY) {
		(void)put(text, sizeof text, "%.1f m away", (double)seen->away);
		(void)draw_text(list, FONT_HEAD, 700.0f, 508.0f, DRAW_LEFT, UI_TEXT, text);
	}
	draw_missing(coach, list, coach->input.link_on
		? "It measures how far away everything is and finds you in that. A picture leaves the console only if your Mac asks for one."
		: "It measures how far away everything is and finds you in that. No picture is kept or sent.");
	static const UiHint hints[] = { { UI_A, "Show what it finds" }, { UI_X, "Count from zero" }, { UI_Y, "Look at the room again" },
		{ UI_B, "Back" } };
	(void)draw_hints(coach, list, hints, sizeof hints / sizeof hints[0]);
}

static void draw_kinect(const Coach *coach, DrawList *list)
{
	if (coach->input.player) {
		if (coach->mirror_shown)
			draw_seen(coach, list);
		else
			draw_found(coach, list);
		return;
	}
	const CoachKinect *const kinect = &coach->input.kinect;
	draw_heading(list, "Kinect check", "Jump a few times, about two steps in front of it.");
	const float left = UI_LEFT;
	const float top = 170.0f;
	const float wide = 780.0f;
	const float high = 270.0f;
	draw_panel(list, left, top, wide, high, 22.0f, UI_PANEL, argb_light(UI_PANEL, 0.78f));
	const float floor_y = top + high - 34.0f;
	const float most = fmaxf(kinect->threshold * 3.0f, 12.0f);
	const float unit = (high - 70.0f) / most;
	const float line = floor_y - kinect->threshold * unit;
	draw_rect(list, left + 24.0f, roundf(line), wide - 48.0f, 2.0f, argb_fade(UI_REST, 0.55f), argb_fade(UI_REST, 0.55f));
	(void)draw_text(list, FONT_SMALL, left + wide - 24.0f, floor_y + 25.0f, DRAW_RIGHT, UI_REST, "Above the line: a landing");
	const uint32_t shown = kinect->stray_count < 180 ? kinect->stray_count : 180;
	const float pitch = (wide - 48.0f) / 180.0f;
	for (uint32_t i = 0; i < shown; i++) {
		const float stray = kinect->strays[kinect->stray_count - shown + i];
		const float tall = fminf(stray, most) * unit + 2.0f;
		const uint32_t ink = stray >= kinect->threshold ? UI_GOOD : UI_DIM;
		draw_rect(list, roundf(left + 24.0f + (float)(180 - shown + i) * pitch), floor_y - tall, 3.0f, tall, ink, ink);
	}
	const uint32_t count = kinect->thuds - coach->thuds_from;
	const float fresh = expf(-5.0f * (float)(coach->age - coach->landing_age));
	draw_glow(list, 1040.0f, 296.0f, 190.0f, 1.0f, argb_fade(UI_GOOD, 0.10f + 0.40f * fresh));
	char text[64];
	(void)put(text, sizeof text, "%u", (unsigned)count);
	draw_text_scaled(list, FONT_HUGE, 1040.0f, 340.0f, 1.0f + 0.15f * fresh, argb_mix(UI_TEXT, UI_GOOD, fresh), text);
	(void)draw_text(list, FONT_BODY, 1040.0f, 392.0f, DRAW_CENTRE, UI_SOFT, several(count, "landing felt", "landings felt"));

	const char *const state = !kinect->known ? "Looking for it" : !kinect->plugged ? "Not plugged in"
		: kinect->ready ? "Plugged in and ready" : "Plugged in, warming up";
	static const char *const cameras[COACH_CAMERAS] = {
		[COACH_CAMERA_OFF] = "camera is off",
		[COACH_CAMERA_IDLE] = "camera on, not used",
		[COACH_CAMERA_STOPPING] = "camera stopping",
		[COACH_CAMERA_STARTING] = "camera starting",
		[COACH_CAMERA_STOPPED] = "the picture stopped",
		[COACH_CAMERA_SILENT] = "no picture comes",
	};
	ui_kinect(list, left + 40.0f, 494.0f, 64.0f, kinect->plugged && kinect->ready ? UI_GOOD : UI_DIM);
	if (kinect->known && kinect->plugged)
		(void)put(text, sizeof text, "%s \xC2\xB7 %s", state, cameras[coach->input.camera]);
	else
		(void)put(text, sizeof text, "%s", state);
	(void)draw_text(list, FONT_BODY, left + 92.0f, 502.0f, DRAW_LEFT, UI_TEXT, text);
	(void)draw_text_box(list, FONT_SMALL, left, 548.0f, 1100.0f, DRAW_LEFT, UI_SOFT,
		"It can only feel you if the floor or the shelf it stands on passes the shake on. If the bars never reach the blue line, the coach simply goes without: nothing else needs it.");
	static const UiHint hints[] = { { UI_X, "Count from zero" }, { UI_B, "Back" } };
	(void)draw_hints(coach, list, hints, sizeof hints / sizeof hints[0]);
}

// All of it -----------------------------------------------------------------------------------------------------------

static void draw_note(const Coach *coach, DrawList *list)
{
	const float share = note_share(coach);
	if (share <= 0.0f)
		return;
	const float width = font_width(FONT_BODY, coach->note) + 60.0f;
	const float middle = UI_HINTS_Y - 6.0f;
	list->alpha = share;
	list->dy = (1.0f - share) * -16.0f;
	draw_panel(list, UI_RIGHT - width, middle - 27.0f, width, 54.0f, 27.0f, UI_GOOD, argb_light(UI_GOOD, 0.90f));
	(void)draw_text(list, FONT_BODY, UI_RIGHT - 30.0f, middle + font_cap(FONT_BODY) / 2.0f, DRAW_RIGHT, UI_INK, coach->note);
	list->alpha = 1.0f;
	list->dy = 0.0f;
}

void screens_draw(const Coach *coach, DrawList *list)
{
	draw_start(list);
	const bool playing = coach->screen == SCREEN_PLAYER;
	ui_background(list, coach->accent, playing ? 404.0f : coach->screen == SCREEN_DETAIL ? detail_middle(coach) : 1000.0f, 400.0f);
	// What a new screen says comes up in a moment.
	const float share = ui_ease((float)(coach->screen_age / 0.28));
	list->alpha = share;
	list->dy = roundf((1.0f - share) * 14.0f);
	switch (coach->screen) {
	case SCREEN_HOME:
		draw_home(coach, list);
		break;
	case SCREEN_DETAIL:
		draw_detail(coach, list);
		break;
	case SCREEN_PLAYER:
		draw_player(coach, list);
		break;
	case SCREEN_DONE:
		draw_done(coach, list);
		break;
	case SCREEN_PULSE:
		draw_pulse(coach, list);
		break;
	case SCREEN_PROGRESS:
		draw_progress(coach, list);
		break;
	case SCREEN_SETTINGS:
		draw_settings(coach, list);
		break;
	default:
		draw_kinect(coach, list);
		break;
	}
	list->alpha = 1.0f;
	list->dy = 0.0f;
	draw_note(coach, list);
}
