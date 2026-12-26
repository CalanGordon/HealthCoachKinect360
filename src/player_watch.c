#include "player_watch.h"

#include <math.h>
#include <pthread.h>
#include <string.h>

#include "app_log.h"
#include "camera.h"
#include "clock.h"
#include "colour.h"
#include "film.h"
#include "follow.h"
#include "form.h"
#include "glance.h"
#include "net.h"
#include "put.h"
#include "sensor.h"
#include "skin.h"
#include "threads.h"
#include "xsdk/thread.h"

enum {
	// One that is looked at, one that is ready to be, and one being made: of the coach's views, and of the drawn player's
	// colour pictures.
	VIEWS = 3,
	POLL_MS = 3,
	// If finding the player has taken longer than this, a look at how the lenses lie waits for a better time.
	LATE_US = 28000,
	// The drawn player is held against what is known of them over these pictures.
	CHECK_FROM = 60,
	CHECK_TO = 240,
	// So many times the net looks at the picture that is stored beside it.
	GLANCES = 5,
	// How it goes is logged after so many pictures, some seconds, and then after every so many, a minute's.
	SUMMED_FIRST = 300,
	SUMMED_EVERY = 1800,
};

static const double PICTURE_SECONDS = 1.0 / 30.0;
// Without a picture for so long, nobody is seen any more; and for so long, whoever comes then is somebody new in a room that
// may be another.
static const double PATIENCE_SECONDS = 1.0;
static const double AWAY_SECONDS = 60.0;
// How far the joints of somebody drawn may be off on average, metres; and how many of their parts in a hundred that the sensor
// sees must be marked as what they are.
static const float JOINTS_OFF_MOST = 0.08f;
static const uint32_t MARKED_LEAST = 85;
// The net knows where a joint is if it takes itself to be no farther off than this, metres.
static const float GLANCE_KNOWS = 0.15f;
// How far the drawn colour lens lies from the usual one, aside and down, and how near to that it must be found, places of the
// colour picture.
static const float DRAWN_ASIDE = 7.0f;
static const float DRAWN_DOWN = -5.0f;
static const float LENS_OFF_MOST = 4.0f;
// How far what the net says here may be from what it said where it learnt, metres; and from where on it isn't asked any more. In between
// something is wrong with it, but it still knows better than nobody.
static const float GLANCES_APART_MOST = 0.0001f;
static const float GLANCES_APART_USED = 0.02f;
// What share of the coach's way they go if they are to do it badly: too little for anything to count.
static const float BADLY = 0.36f;

// What the link is told, and the log: of pictures that were drawn, or the camera's.
typedef struct {
	bool drawn;
	uint32_t pictures;
	uint32_t gap_us, take_us, slowest_us, draw_us;
	// How long after the one before the last one came, seconds, and how long it took.
	float last_gap;
	uint32_t last_us;
	PlayerStand stand;
	float away, size, off, at, reach;
	bool found;
	FloorKnown floor;
	uint32_t count;
	// The exercise that is counted, how many tries at it weren't one, and what they were like (src/player.h).
	MoveId move;
	uint32_t turn, misses;
	float held;
	const char *say;
	float tried[WANTS_MAX];
	float unlike;
	// The lens above the floor, metres, and how far it looks down and leans to its left, degrees, by the floor; and by the
	// accelerometer.
	float high, down, lean, meter_down;
	// How far a drawn player's joints are off, metres; how many of their parts the sensor sees, and how many of those are marked
	// as what they are.
	float joints_off;
	uint32_t parts, parts_right;
	// What the picture of all that the sensor sees tells of them.
	SightFound sight;
	SightSure part[PARTS];
	// Which side of them it sees, and how far they are turned to their own right, degrees; how long the net took to look at them; how far
	// the figure is from where that has their joints, metres, or less than 0 if it says nothing of them; and how many pictures came while
	// others were still being looked at, right before this one and since the first, which nobody ever saw.
	PlayerSide side;
	float turned;
	uint32_t glance_us;
	float from_glance;
	uint32_t missed, passed_over;
	// How much of the player's own colours shows, and how long they take; the colour lens as it was found last, if it was; how many
	// looks have said something; and by how much what fits best by the latest of them beats every other lens, be it shifted
	// otherwise or mirrored. That may be another one than was found last.
	float own;
	uint32_t colour_us;
	bool lens_found;
	ColourLens lens;
	uint32_t looks;
	float margin;
} Told;

// Guards all that the threads hand each other: from here to `told`.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static PlayerTask task;
static bool forget;
static PlayerView views[VIEWS];
// Whether each is of somebody drawn.
static bool view_drawn[VIEWS];
static uint32_t looked_at, ready, making;
static double ready_at;
// Whether somebody is to be drawn, and to do the exercises badly.
static bool drawn_wanted;
static bool badly_wanted;
// Whether the player is to be seen in their own colours, whether the lens is to be found anew for that, and whether somebody
// drawn has colours, too.
static bool own_wanted;
static bool lens_anew;
static bool hues_wanted;
// The drawn player's last picture, its number, and how they stood in it; and its colour picture, VIEWS if it has none.
static uint16_t drawn_mm[OUTLINE_PLACES];
static uint32_t drawn_number;
static uint32_t drawn_us;
static Vec drawn_up;
static Vec drawn_joint[JOINTS];
static uint8_t hues[VIEWS][COLOUR_BYTES];
static uint32_t hue_ready = VIEWS;
static uint32_t hue_looked_at = VIEWS;
static Told told;

static pthread_t thread;
static pthread_t drawer;
static bool running;
static bool drawing;
static bool stop;

static bool ending(void)
{
	return __atomic_load_n(&stop, __ATOMIC_ACQUIRE);
}

// A smoothed time, us.
static uint32_t smoothed(uint32_t before, uint32_t now)
{
	return before ? (before * 15 + now) / 16 : now;
}

static float degrees(float radians)
{
	return radians * 57.29578f;
}

// One of three that is neither of two.
static uint32_t third(uint32_t one, uint32_t other)
{
	uint32_t free = 0;
	while (free == one || free == other)
		free++;
	return free;
}

// The drawn player ---------------------------------------------------------------------------------------------------

// The colour lens that they are seen through, which src/align.c is to find.
static void drawn_eye(SceneEye *eye)
{
	scene_eye_usual(eye);
	eye->lens.aside += DRAWN_ASIDE;
	eye->lens.down += DRAWN_DOWN;
	// It would take long to draw, and tries nothing here.
	eye->grain = 0.0f;
}

// Draws them where the camera's thread would otherwise be busy with pictures of its own.
static void *draw(void *context)
{
	(void)context;
	threads_move(THREAD_CAMERA, "the drawn player's");
	static Film film;
	static uint16_t mm[OUTLINE_PLACES];
	static SceneEye eye;
	drawn_eye(&eye);
	bool on = false;
	double last = 0.0;
	while (!ending()) {
		pthread_mutex_lock(&lock);
		const bool wanted = drawn_wanted;
		const bool badly = badly_wanted;
		const bool coloured = hues_wanted;
		const uint32_t hue = coloured ? third(hue_ready, hue_looked_at) : VIEWS;
		const PlayerTask now_task = task;
		pthread_mutex_unlock(&lock);
		if (!wanted) {
			on = false;
			(void)xsdk_thread_sleep(50);
			continue;
		}
		const double now = clock_seconds();
		if (!on) {
			film_start(&film);
			last = now - PICTURE_SECONDS;
			on = true;
		}
		const uint32_t began = clock_us();
		Skeleton placed;
		film.far = badly ? BADLY : 1.0f;
		film_show(&film, now_task.move, now_task.side);
		film_next(&film, fmin(now - last, 0.2), mm, &placed);
		if (coloured)
			scene_colours(&film.scene, &placed, &eye, true, hues[hue]);
		last = now;
		const uint32_t took = clock_us() - began;
		pthread_mutex_lock(&lock);
		memcpy(drawn_mm, mm, sizeof mm);
		drawn_up = scene_up(&film.scene);
		follow_joints(&placed, drawn_joint);
		hue_ready = hue;
		drawn_us = smoothed(drawn_us, took);
		drawn_number++;
		pthread_mutex_unlock(&lock);
		const double left = now + PICTURE_SECONDS - clock_seconds();
		// A sleep lasts up to a millisecond longer than asked (xsdk:docs/PITFALLS.md).
		(void)xsdk_thread_sleep(left > 0.002 ? (uint32_t)(left * 1000.0) - 1 : 1);
	}
	return NULL;
}

// The watch ----------------------------------------------------------------------------------------------------------

typedef struct {
	bool drawn;
	uint32_t number;
	// How many came between the one before and this one.
	uint32_t missed;
	// When the camera's came; and how often the sensor had been plugged in or out by then.
	uint32_t came_us;
	uint32_t plugs;
	uint16_t mm[OUTLINE_PLACES];
	Vec up;
	// Where the joints of somebody drawn are, and which of `hues` has their colours, VIEWS for none.
	Vec joint[JOINTS];
	uint32_t hue;
} Picture;

// Waits for a picture newer than the one there is, for a little while.
static bool next_picture(Picture *picture)
{
	pthread_mutex_lock(&lock);
	const bool drawn = drawn_wanted;
	// What either source had before is old by now.
	if (drawn != picture->drawn)
		picture->number = drawn ? drawn_number : camera_depth(picture->mm, 0, &picture->came_us);
	picture->drawn = drawn;
	const uint32_t before = picture->number;
	if (drawn && drawn_number != before) {
		memcpy(picture->mm, drawn_mm, sizeof picture->mm);
		memcpy(picture->joint, drawn_joint, sizeof picture->joint);
		picture->up = drawn_up;
		picture->number = drawn_number;
		picture->hue = hue_ready;
		hue_looked_at = hue_ready;
	}
	pthread_mutex_unlock(&lock);
	if (!drawn) {
		picture->number = camera_depth(picture->mm, before, &picture->came_us);
		SensorState sensor;
		sensor_read(&sensor);
		// Its x is left out until it is known which way it counts: the floor tells how far the sensor leans.
		picture->up = vec(0.0f, (float)sensor.gravity[1], (float)sensor.gravity[2]);
		picture->plugs = sensor.plug_changes;
	}
	if (picture->number == before)
		return false;
	picture->missed = before ? picture->number - before - 1 : 0;
	return true;
}

// How far the figure is from where the net has those of their joints that it knows, metres; less than 0 if it says nothing of them.
static float from_glance(const Player *player, const Body *body)
{
	Vec joint[JOINTS];
	float off[JOINTS];
	glance_joints(&player->glance, player->facing.turned, joint, off);
	float sum = 0.0f;
	uint32_t count = 0;
	for (uint32_t i = 0; i < JOINTS; i++) {
		if (off[i] > GLANCE_KNOWS)
			continue;
		sum += vec_length(vec_sub(body->joint[i], joint[i]));
		count++;
	}
	return count ? sum / (float)count : -1.0f;
}

// How far the joints that were found are from those that were drawn, metres.
static float joints_off(const Body *body, const Vec joint[JOINTS])
{
	float sum = 0.0f;
	for (uint32_t i = 0; i < JOINTS; i++)
		sum += vec_length(vec_sub(body->joint[i], joint[i]));
	return sum / JOINTS;
}

// Holds the middles of a drawn player's limbs, trunk and head, as far as the sensor sees them, against what they are marked as.
static void check_parts(const Player *player, const Picture *picture, Told *now)
{
	static const struct {
		uint8_t from, to, part;
	} bones[] = { { JOINT_HEAD, JOINT_HEAD, PART_HEAD }, { JOINT_CHEST, JOINT_WAIST, PART_TRUNK },
		{ JOINT_SHOULDER, JOINT_ELBOW, PART_ARM }, { JOINT_ELBOW, JOINT_HAND, PART_ARM }, { JOINT_HIP, JOINT_KNEE, PART_LEG },
		{ JOINT_KNEE, JOINT_ANKLE, PART_LEG } };
	now->parts = 0;
	now->parts_right = 0;
	for (uint32_t i = 0; i < sizeof bones / sizeof bones[0]; i++) {
		for (uint32_t side = LEFT; side <= (bones[i].part >= PART_ARM ? RIGHT : LEFT); side++) {
			const Vec middle = vec_mix(picture->joint[bones[i].from + side], picture->joint[bones[i].to + side], 0.5f);
			float column;
			float row;
			float far;
			if (!outline_seen_at(&player->outline, middle, &column, &row, &far))
				continue;
			const uint32_t place = (uint32_t)fminf(row + 0.5f, DEPTH_ROWS - 1) * DEPTH_COLUMNS +
				(uint32_t)fminf(column + 0.5f, DEPTH_COLUMNS - 1);
			// Behind something else, be it another limb, it isn't to be seen.
			if (fabsf((float)picture->mm[place] - far * 1000.0f) > 150.0f)
				continue;
			now->parts++;
			now->parts_right += player->sight.spot[place] == SPOT_PLAYER + bones[i].part + side;
		}
	}
}

static void check_drawn(const Told *now)
{
	static uint32_t found;
	static float sum;
	static uint32_t parts;
	static uint32_t right;
	static uint32_t looked;
	if (now->pictures == CHECK_FROM) {
		found = 0;
		sum = 0.0f;
		parts = 0;
		right = 0;
		looked = 0;
	}
	if (now->pictures < CHECK_FROM || now->pictures >= CHECK_TO)
		return;
	found += now->found;
	sum += now->joints_off;
	parts += now->parts;
	right += now->parts_right;
	looked += now->sight != SIGHT_OFF;
	if (now->pictures + 1 < CHECK_TO)
		return;
	// Unless somebody wanted that picture only for a part of the time: in its first ones no part has a name yet.
	if (looked == CHECK_TO - CHECK_FROM && parts > 0) {
		app_check("player: the parts of somebody drawn are marked as what they are", right * 100 >= parts * MARKED_LEAST);
		app_log("player: %u of %u parts that the sensor saw are marked right", (unsigned)right, (unsigned)parts);
	}
	const float mean = sum / (CHECK_TO - CHECK_FROM);
	app_check("player: somebody drawn is found, and their joints", found == CHECK_TO - CHECK_FROM && mean < JOINTS_OFF_MOST);
	app_log("player: found in %u of %u pictures, joints %.0f mm off; a picture takes %u us, at most %u; to draw one, %u",
		(unsigned)found, (unsigned)(CHECK_TO - CHECK_FROM), (double)mean * 1000.0, (unsigned)now->take_us,
		(unsigned)now->slowest_us, (unsigned)now->draw_us);
}

// Gives the view the player's own colours, or takes them away if nobody wants them.
static void take_colours(Skin *skin, const Picture *picture, const Outline *outline, bool wanted, float passed, bool late,
	Mirror *mirror)
{
	const uint8_t *hue = NULL;
	if (wanted && picture->drawn)
		hue = picture->hue < VIEWS ? hues[picture->hue] : NULL;
	else if (wanted)
		hue = camera_colour(picture->came_us);
	skin_take(skin, outline, hue, passed, late, mirror);
	if (!picture->drawn)
		camera_colour_done();
}

static void tell_lens(const Told *now)
{
	app_log("player: the colour lens lies %.1f aside and %.1f down, %s, found after %u looks; no other fits as well, by %.2f",
		(double)now->lens.aside, (double)now->lens.down, now->lens.mirrored ? "as in a looking-glass" : "the right way round",
		(unsigned)now->looks, (double)now->margin);
	if (!now->drawn)
		return;
	SceneEye eye;
	drawn_eye(&eye);
	app_check("player: the lens that somebody drawn is seen through is found", !now->lens.mirrored &&
		fabsf(now->lens.aside - eye.lens.aside) < LENS_OFF_MOST && fabsf(now->lens.down - eye.lens.down) < LENS_OFF_MOST);
}

static const char *floor_known(FloorKnown floor)
{
	return floor == FLOOR_SEEN ? "what is seen of it" : floor == FLOOR_KEPT ? "what was seen of it before" : floor == FLOOR_BY_FEET ? "the player's feet"
		: floor == FLOOR_BY_HEAD ? "the player's head" : "a guess";
}

// How each try at an exercise went, to set src/form.c's lists by; but for the quick ones, whose tries are too many.
static void tell_try(const Told *before, const Told *now)
{
	if (now->turn != before->turn || now->move != before->move) {
		if (before->held > 0.0f)
			app_log("player: %s was held for %.0f s", move_key(before->move), (double)before->held);
		return;
	}
	const bool counted = now->count > before->count;
	if ((!counted && now->misses <= before->misses) || move_get(now->move)->kind == KIND_CARDIO)
		return;
	uint32_t count;
	const Want *const wants = form_wants(now->move, &count);
	char signs[128] = "";
	size_t used = 0;
	for (uint32_t i = 0; i < count; i++) {
		used = put_more(signs, sizeof signs, used, "%s %s ", i ? "," : ":", form_sign_name(wants[i].sign));
		if (now->tried[i] < 0.0f)
			used = put_more(signs, sizeof signs, used, "unseen");
		else
			used = put_more(signs, sizeof signs, used, "%.0f%s", (double)now->tried[i], wants[i].kind == WANT_GOES ? "%" : "");
	}
	(void)put_more(signs, sizeof signs, used, ", %.0f cm unlike the coach", (double)(now->unlike * 100.0f));
	if (counted)
		app_log("player: %s %u%s", move_key(now->move), (unsigned)now->count, signs);
	else
		app_log("player: no %s%s; \"%s\"", move_key(now->move), signs, now->say ? now->say : "");
}

// What a picture has changed goes into the log.
static void tell(const Told *before, const Told *now)
{
	// Should it go to and fro between two ways to know it, a line every two seconds or so is enough.
	static FloorKnown said;
	static uint32_t said_at;
	if (now->pictures == 1) {
		said = FLOOR_SUPPOSED;
		said_at = 0;
	}
	if (now->floor != said && (said_at == 0 || now->pictures - said_at >= 60)) {
		app_log("player: the lens is %.2f m above the floor, by %s; it looks %.1f degrees down and leans by %.1f; the accelerometer "
			"says %.1f down", (double)now->high, floor_known(now->floor), (double)now->down, (double)now->lean,
			(double)now->meter_down);
		said = now->floor;
		said_at = now->pictures;
	}
	if (now->stand != before->stand)
		app_log("player: %s, %.2f m away, joints %s", player_stand_name(now->stand), (double)now->away,
			now->found ? "found" : "not found");
	if (now->lens_found && !before->lens_found)
		tell_lens(now);
	tell_try(before, now);
}

// How it goes, in one line a minute, by which to tell from the log alone whether all is well: whether the pictures are kept up with, whether
// somebody is found in them and from which side, and whether the figure is where the net has their joints.
static void tell_minute(const Told *now)
{
	static struct {
		uint32_t pictures, missed, found, glances, slowest_us;
		uint32_t side[PLAYER_SIDES];
		float seconds, take_us, glance_us, from;
	} sum;
	if (now->pictures == 1)
		memset(&sum, 0, sizeof sum);
	sum.pictures++;
	sum.missed += now->missed;
	sum.seconds += now->last_gap;
	sum.take_us += (float)now->last_us;
	sum.slowest_us = now->last_us > sum.slowest_us ? now->last_us : sum.slowest_us;
	sum.found += now->found;
	sum.side[now->side]++;
	if (now->found && now->from_glance >= 0.0f) {
		sum.glances++;
		sum.glance_us += (float)now->glance_us;
		sum.from += now->from_glance;
	}
	if (now->pictures != SUMMED_FIRST && now->pictures % SUMMED_EVERY != 0)
		return;
	const float glances = fmaxf((float)sum.glances, 1.0f);
	app_log("player: %u pictures in %.0f s, %u more passed over; %.1f ms each, at most %.1f; joints found in %u, the net sure of them in %u, "
		"%.1f ms a glance, the figure %.0f mm from it; seen from the front in %u, their left in %u, behind in %u, their right in %u",
		(unsigned)sum.pictures, (double)sum.seconds, (unsigned)sum.missed, (double)(sum.take_us / (float)sum.pictures) / 1000.0,
		(double)sum.slowest_us / 1000.0, (unsigned)sum.found, (unsigned)sum.glances, (double)(sum.glance_us / glances) / 1000.0,
		(double)(sum.from / glances) * 1000.0, (unsigned)sum.side[PLAYER_FRONT], (unsigned)sum.side[PLAYER_LEFT_SIDE],
		(unsigned)sum.side[PLAYER_BACK], (unsigned)sum.side[PLAYER_RIGHT_SIDE]);
	memset(&sum, 0, sizeof sum);
}

// How long the net's last glance took, us.
static uint32_t glance_took(void)
{
	uint32_t us[NET_LAYERS];
	const uint32_t count = net_times(us);
	uint32_t all = 0;
	for (uint32_t i = 0; i < count; i++)
		all += us[i];
	return all;
}

// The net's sums are made here by other instructions than wherever its code is tested: what it says of the picture that is stored beside
// it must be what it said of that where it learnt, or else nobody goes by it. And the log tells how long that takes.
static void check_glance(void)
{
	static GlanceView view;
	static Glance said;
	static Glance says;
	const char *const wrong = glance_open();
	if (wrong)
		app_log("player: the net can't be used: it is %s", wrong);
	glance_stored(&view, &said);
	uint32_t first = 0;
	uint32_t least = UINT32_MAX;
	for (uint32_t i = 0; i < GLANCES; i++) {
		const uint32_t began = clock_us();
		glance_think(&view, &says);
		const uint32_t took = clock_us() - began;
		first = i ? first : took;
		least = took < least ? took : least;
	}
	const float apart = glance_apart(&says, &said);
	app_check("player: the net says of a picture here what it said where it learnt", !wrong && apart < GLANCES_APART_MOST);
	if (!wrong && !(apart < GLANCES_APART_USED)) {
		glance_refuse("saying something else here than where it learnt");
		app_log("player: the net says something else here than where it learnt: joints are found without it");
	}
	uint32_t us[NET_LAYERS];
	const uint32_t count = net_times(us);
	char layers[96] = "";
	size_t used = 0;
	for (uint32_t i = 0; i < count; i++)
		used = put_more(layers, sizeof layers, used, " %u", (unsigned)us[i]);
	app_log("player: it is %.3f mm off; a glance takes %u us, the first one %u; its layers%s; %u multiply-adds", (double)apart * 1000.0,
		(unsigned)least, (unsigned)first, layers, (unsigned)net_sums());
}

static void *watch(void *context)
{
	(void)context;
	threads_move(THREAD_PLAYER, "the player's");
	// Behind the sound's, which is on the same hardware thread and mustn't wait.
	const NTSTATUS status = xsdk_thread_set_priority(XSDK_CURRENT_THREAD, -1, NULL);
	if (!NT_SUCCESS(status))
		app_log("player: xsdk_thread_set_priority failed: 0x%08X", (unsigned)status);
	static Player player;
	static Skin skin;
	static Picture picture = { .hue = VIEWS };
	uint32_t plugs = 0;
	double last = 0.0;
	Told now = { .pictures = 0 };
	player_start(&player);
	skin_start(&skin);
	check_glance();
	while (!ending()) {
		if (!next_picture(&picture)) {
			(void)xsdk_thread_sleep(POLL_MS);
			continue;
		}
		const double came = clock_seconds();
		// Another source, or one that comes back after long, begins from nothing. After a short gap the player goes on where
		// they were: on the mat they couldn't be told from the room, had that to be learnt again.
		if (now.pictures == 0 || picture.drawn != now.drawn || came - last > AWAY_SECONDS) {
			app_log("player: watching %s", picture.drawn ? "somebody drawn" : "the Kinect's pictures");
			player_start(&player);
			// The lenses stay as they are, unless they are others.
			if (now.pictures == 0 || picture.drawn != now.drawn)
				skin_start(&skin);
			now = (Told){ .drawn = picture.drawn };
			plugs = picture.plugs;
		}
		pthread_mutex_lock(&lock);
		const PlayerTask wanted = task;
		const bool anew = forget;
		forget = false;
		const bool own = own_wanted;
		const bool other_lens = lens_anew;
		lens_anew = false;
		making = third(looked_at, ready);
		PlayerView *const view = &views[making];
		view_drawn[making] = picture.drawn;
		const uint32_t draw_us = drawn_us;
		pthread_mutex_unlock(&lock);
		// Whoever plugged it in again may have put it elsewhere.
		if (anew || picture.plugs != plugs)
			player_forget_room(&player);
		plugs = picture.plugs;
		const uint32_t began = clock_us();
		const double passed = now.pictures ? came - last : PICTURE_SECONDS;
		player_set(&player, &wanted);
		player_take(&player, picture.mm, picture.up, (float)passed, view);
		const uint32_t took = clock_us() - began;
		if (other_lens)
			skin_start(&skin);
		take_colours(&skin, &picture, &player.outline, own, (float)passed, took > LATE_US, &view->mirror);
		const uint32_t coloured = clock_us() - began - took;
		last = came;

		const Told before = now;
		const Outline *const outline = &player.outline;
		now.pictures++;
		now.gap_us = smoothed(now.gap_us, (uint32_t)(passed * 1e6));
		now.take_us = smoothed(now.take_us, took);
		now.slowest_us = took > now.slowest_us ? took : now.slowest_us;
		now.draw_us = now.drawn ? draw_us : 0;
		now.last_gap = (float)passed;
		now.last_us = took;
		now.missed = picture.missed;
		now.passed_over += picture.missed;
		now.side = view->side;
		now.turned = degrees(view->body.turned);
		// Unless it had nobody to look at in this picture.
		now.from_glance = player.unlooked > 0.0f ? -1.0f : from_glance(&player, &view->body);
		now.glance_us = now.from_glance < 0.0f ? 0 : glance_took();
		now.stand = view->stand;
		now.away = view->away;
		now.found = view->body.found;
		now.size = view->body.size;
		now.off = view->body.off;
		now.count = view->count;
		now.move = player.reps.move;
		now.turn = view->turn;
		now.misses = view->misses;
		now.held = view->held;
		now.say = view->say;
		memcpy(now.tried, view->told, sizeof now.tried);
		now.unlike = view->told_unlike;
		now.at = view->at;
		now.reach = view->reach;
		now.floor = outline->floor;
		now.high = outline->high;
		now.down = degrees(atan2f(-outline->up.z, outline->up.y));
		now.lean = degrees(atan2f(outline->up.x, outline->up.y));
		now.meter_down = degrees(atan2f(-player.up.z, player.up.y));
		now.joints_off = now.drawn ? joints_off(&view->body, picture.joint) : 0.0f;
		now.sight = view->sight.found;
		memcpy(now.part, view->sight.part, sizeof now.part);
		now.parts = 0;
		now.parts_right = 0;
		if (now.drawn && wanted.sight)
			check_parts(&player, &picture, &now);
		now.own = view->mirror.own;
		now.colour_us = own ? smoothed(now.colour_us, coloured) : 0;
		now.lens_found = skin.found;
		now.lens = skin.next;
		now.looks = skin.align.looks;
		now.margin = fminf(align_margin(&skin.align), align_mirror_margin(&skin.align));
		pthread_mutex_lock(&lock);
		ready = making;
		ready_at = clock_seconds();
		told = now;
		pthread_mutex_unlock(&lock);
		tell(&before, &now);
		tell_minute(&now);
		if (now.drawn)
			check_drawn(&now);
	}
	return NULL;
}

void player_watch_start(void)
{
	running = pthread_create(&thread, NULL, watch, NULL) == 0;
	drawing = pthread_create(&drawer, NULL, draw, NULL) == 0;
	if (!running || !drawing)
		app_log("player: pthread_create failed");
}

void player_watch_stop(void)
{
	__atomic_store_n(&stop, true, __ATOMIC_RELEASE);
	if (drawing)
		(void)pthread_join(drawer, NULL);
	if (running)
		(void)pthread_join(thread, NULL);
	drawing = false;
	running = false;
}

void player_watch_set(const PlayerTask *now)
{
	pthread_mutex_lock(&lock);
	task = *now;
	pthread_mutex_unlock(&lock);
}

void player_watch_forget_room(void)
{
	pthread_mutex_lock(&lock);
	forget = true;
	pthread_mutex_unlock(&lock);
}

const PlayerView *player_watch_see(void)
{
	pthread_mutex_lock(&lock);
	const bool any = ready_at > 0.0 && clock_seconds() - ready_at < PATIENCE_SECONDS;
	looked_at = ready;
	pthread_mutex_unlock(&lock);
	return any ? &views[looked_at] : NULL;
}

bool player_watch_drawn(void)
{
	return view_drawn[looked_at];
}

bool player_watch_command(const char *name, const char *value)
{
	const bool on = strcmp(value, "on") == 0;
	const bool own = strcmp(name, "own-colours") == 0;
	const bool again = own && strcmp(value, "again") == 0;
	bool *const wanted = own ? &own_wanted : strcmp(name, "drawn") == 0 ? &drawn_wanted
		: strcmp(name, "drawn-colours") == 0 ? &hues_wanted : NULL;
	const bool badly = wanted == &drawn_wanted && strcmp(value, "badly") == 0;
	if (!wanted || (!on && !again && !badly && strcmp(value, "off") != 0) || !running || !drawing)
		return false;
	pthread_mutex_lock(&lock);
	*wanted = on || again || badly;
	badly_wanted = wanted == &drawn_wanted ? badly : badly_wanted;
	lens_anew = lens_anew || again;
	pthread_mutex_unlock(&lock);
	return true;
}

size_t player_watch_describe(char *text, size_t bytes)
{
	pthread_mutex_lock(&lock);
	const Told now = told;
	const bool any = ready_at > 0.0 && clock_seconds() - ready_at < PATIENCE_SECONDS;
	pthread_mutex_unlock(&lock);
	// Head, trunk, left and right arm, left and right leg: S for seen, g for guessed.
	char parts[PARTS] = "";
	for (uint32_t i = PART_NONE + 1; i < PARTS; i++)
		parts[i - 1] = now.sight == SIGHT_OFF || now.part[i] == SURE_NOT ? '-' : now.part[i] == SURE_SEEN ? 'S' : 'g';
	return put(text, bytes,
		"\"from\":\"%s\",\"pictures\":%u,\"passed_over\":%u,\"gap_us\":%u,\"take_us\":%u,\"slowest_us\":%u,\"draw_us\":%u,"
		"\"stand\":\"%s\",\"side\":\"%s\",\"turned\":%.0f,\"glance_us\":%u,\"from_glance_mm\":%.0f,\"sight\":\"%s\",\"parts\":\"%s\","
		"\"away\":%.2f,\"found\":%s,\"size\":%.2f,\"off\":%.2f,\"count\":%u,\"misses\":%u,\"held\":%.1f,\"say\":\"%s\",\"at\":%.2f,"
		"\"reach\":%.2f,\"floor\":%s,\"high\":%.2f,"
		"\"down\":%.1f,\"lean\":%.1f,\"meter_down\":%.1f,\"joints_off_mm\":%.0f,\"own\":%.2f,\"colour_us\":%u,\"lens_found\":%s,"
		"\"lens_aside\":%.1f,\"lens_down\":%.1f,\"lens_mirrored\":%s,\"looks\":%u,\"margin\":%.2f",
		!any ? "nothing" : now.drawn ? "drawing" : "camera", (unsigned)now.pictures, (unsigned)now.passed_over, (unsigned)now.gap_us,
		(unsigned)now.take_us, (unsigned)now.slowest_us, (unsigned)now.draw_us, player_stand_name(now.stand),
		player_side_name(now.side), (double)now.turned, (unsigned)now.glance_us,
		now.from_glance < 0.0f ? -1.0 : (double)now.from_glance * 1000.0, sight_found_name(now.sight), parts,
		(double)now.away, now.found ? "true" : "false", (double)now.size, (double)now.off, (unsigned)now.count, (unsigned)now.misses,
		(double)now.held, now.say ? now.say : "", (double)now.at, (double)now.reach,
		now.floor == FLOOR_SEEN ? "true" : "false", (double)now.high, (double)now.down, (double)now.lean, (double)now.meter_down,
		(double)now.joints_off * 1000.0, (double)now.own, (unsigned)now.colour_us, now.lens_found ? "true" : "false",
		(double)now.lens.aside, (double)now.lens.down, now.lens.mirrored ? "true" : "false", (unsigned)now.looks,
		(double)now.margin);
}
