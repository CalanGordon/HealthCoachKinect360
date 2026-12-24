#include "player_watch.h"

#include <math.h>
#include <pthread.h>
#include <string.h>

#include "app_log.h"
#include "camera.h"
#include "clock.h"
#include "film.h"
#include "follow.h"
#include "put.h"
#include "sensor.h"
#include "threads.h"
#include "xsdk/thread.h"

enum {
	// One that the coach looks at, one that is ready for it, and one being made.
	VIEWS = 3,
	POLL_MS = 3,
	// The drawn player is held against what is known of them over these pictures.
	CHECK_FROM = 60,
	CHECK_TO = 240,
};

static const double PICTURE_SECONDS = 1.0 / 30.0;
// Without a picture for so long, nobody is seen any more; and for so long, whoever comes then is somebody new in a room that
// may be another.
static const double PATIENCE_SECONDS = 1.0;
static const double AWAY_SECONDS = 60.0;
// How far the joints of somebody drawn may be off on average, metres.
static const float JOINTS_OFF_MOST = 0.08f;

// What the link is told, and the log: of pictures that were drawn, or the camera's.
typedef struct {
	bool drawn;
	uint32_t pictures;
	uint32_t gap_us, take_us, slowest_us, draw_us;
	PlayerStand stand;
	float away, size, off, at, reach;
	bool found;
	FloorKnown floor;
	uint32_t count;
	// The lens above the floor, metres, and how far it looks down and leans to its left, degrees, by the floor; and by the
	// accelerometer.
	float high, down, lean, meter_down;
	// How far a drawn player's joints are off, metres.
	float joints_off;
} Told;

// Guards all that the threads hand each other: from here to `told`.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static PlayerTask task;
static bool forget;
static PlayerView views[VIEWS];
static uint32_t looked_at, ready, making;
static double ready_at;
static bool drawn_wanted;
// The drawn player's last picture, its number, and how they stood in it.
static uint16_t drawn_mm[OUTLINE_PLACES];
static uint32_t drawn_number;
static uint32_t drawn_us;
static Vec drawn_up;
static Vec drawn_joint[JOINTS];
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

// The drawn player ---------------------------------------------------------------------------------------------------

// Draws them where the camera's thread would otherwise be busy with pictures of its own.
static void *draw(void *context)
{
	(void)context;
	threads_move(THREAD_CAMERA, "the drawn player's");
	static Film film;
	static uint16_t mm[OUTLINE_PLACES];
	bool on = false;
	double last = 0.0;
	while (!ending()) {
		pthread_mutex_lock(&lock);
		const bool wanted = drawn_wanted;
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
		film_show(&film, now_task.move, now_task.side);
		film_next(&film, fmin(now - last, 0.2), mm, &placed);
		last = now;
		const uint32_t took = clock_us() - began;
		pthread_mutex_lock(&lock);
		memcpy(drawn_mm, mm, sizeof mm);
		drawn_up = scene_up(&film.scene);
		follow_joints(&placed, drawn_joint);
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
	// How often the sensor had been plugged in or out by then.
	uint32_t plugs;
	uint16_t mm[OUTLINE_PLACES];
	Vec up;
	// Where the joints of somebody drawn are.
	Vec joint[JOINTS];
} Picture;

// Waits for a picture newer than the one there is, for a little while.
static bool next_picture(Picture *picture)
{
	pthread_mutex_lock(&lock);
	const bool drawn = drawn_wanted;
	// What either source had before is old by now.
	if (drawn != picture->drawn)
		picture->number = drawn ? drawn_number : camera_depth(picture->mm, 0);
	picture->drawn = drawn;
	const uint32_t before = picture->number;
	if (drawn && drawn_number != before) {
		memcpy(picture->mm, drawn_mm, sizeof picture->mm);
		memcpy(picture->joint, drawn_joint, sizeof picture->joint);
		picture->up = drawn_up;
		picture->number = drawn_number;
	}
	pthread_mutex_unlock(&lock);
	if (!drawn) {
		picture->number = camera_depth(picture->mm, before);
		SensorState sensor;
		sensor_read(&sensor);
		// Its x is left out until it is known which way it counts: the floor tells how far the sensor leans.
		picture->up = vec(0.0f, (float)sensor.gravity[1], (float)sensor.gravity[2]);
		picture->plugs = sensor.plug_changes;
	}
	return picture->number != before;
}

// How far the joints that were found are from those that were drawn, metres.
static float joints_off(const Body *body, const Vec joint[JOINTS])
{
	float sum = 0.0f;
	for (uint32_t i = 0; i < JOINTS; i++)
		sum += vec_length(vec_sub(body->joint[i], joint[i]));
	return sum / JOINTS;
}

static void check_drawn(const Told *now)
{
	static uint32_t found;
	static float sum;
	if (now->pictures == CHECK_FROM) {
		found = 0;
		sum = 0.0f;
	}
	if (now->pictures < CHECK_FROM || now->pictures >= CHECK_TO)
		return;
	found += now->found;
	sum += now->joints_off;
	if (now->pictures + 1 < CHECK_TO)
		return;
	const float mean = sum / (CHECK_TO - CHECK_FROM);
	app_check("player: somebody drawn is found, and their joints", found == CHECK_TO - CHECK_FROM && mean < JOINTS_OFF_MOST);
	app_log("player: found in %u of %u pictures, joints %.0f mm off; a picture takes %u us, at most %u; to draw one, %u",
		(unsigned)found, (unsigned)(CHECK_TO - CHECK_FROM), (double)mean * 1000.0, (unsigned)now->take_us,
		(unsigned)now->slowest_us, (unsigned)now->draw_us);
}

static const char *floor_known(FloorKnown floor)
{
	return floor == FLOOR_SEEN ? "what is seen of it" : floor == FLOOR_BY_FEET ? "the player's feet"
		: floor == FLOOR_BY_HEAD ? "the player's head" : "a guess";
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
		app_log("player: the lens is %.2f m above the floor, by %s; it looks %.1f degrees down and leans by %.1f; the accelerometer says "
			"%.1f down", (double)now->high, floor_known(now->floor), (double)now->down, (double)now->lean, (double)now->meter_down);
		said = now->floor;
		said_at = now->pictures;
	}
	if (now->stand != before->stand)
		app_log("player: %s, %.2f m away, joints %s", player_stand_name(now->stand), (double)now->away,
			now->found ? "found" : "not found");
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
	static Picture picture;
	uint32_t plugs = 0;
	double last = 0.0;
	Told now = { .pictures = 0 };
	player_start(&player);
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
			now = (Told){ .drawn = picture.drawn };
			plugs = picture.plugs;
		}
		pthread_mutex_lock(&lock);
		const PlayerTask wanted = task;
		const bool anew = forget;
		forget = false;
		making = 0;
		while (making == looked_at || making == ready)
			making++;
		PlayerView *const view = &views[making];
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
		last = came;

		const Told before = now;
		const Outline *const outline = &player.outline;
		now.pictures++;
		now.gap_us = smoothed(now.gap_us, (uint32_t)(passed * 1e6));
		now.take_us = smoothed(now.take_us, took);
		now.slowest_us = took > now.slowest_us ? took : now.slowest_us;
		now.draw_us = now.drawn ? draw_us : 0;
		now.stand = view->stand;
		now.away = view->away;
		now.found = view->body.found;
		now.size = view->body.size;
		now.off = view->body.off;
		now.count = view->count;
		now.at = view->at;
		now.reach = view->reach;
		now.floor = outline->floor;
		now.high = outline->high;
		now.down = degrees(atan2f(-outline->up.z, outline->up.y));
		now.lean = degrees(atan2f(outline->up.x, outline->up.y));
		now.meter_down = degrees(atan2f(-player.up.z, player.up.y));
		now.joints_off = now.drawn ? joints_off(&view->body, picture.joint) : 0.0f;
		pthread_mutex_lock(&lock);
		ready = making;
		ready_at = clock_seconds();
		told = now;
		pthread_mutex_unlock(&lock);
		tell(&before, &now);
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

bool player_watch_command(const char *name, const char *value)
{
	const bool on = strcmp(value, "on") == 0;
	if (strcmp(name, "drawn") != 0 || (!on && strcmp(value, "off") != 0) || !drawing)
		return false;
	pthread_mutex_lock(&lock);
	drawn_wanted = on;
	pthread_mutex_unlock(&lock);
	return true;
}

size_t player_watch_describe(char *text, size_t bytes)
{
	pthread_mutex_lock(&lock);
	const Told now = told;
	const bool any = ready_at > 0.0 && clock_seconds() - ready_at < PATIENCE_SECONDS;
	pthread_mutex_unlock(&lock);
	return put(text, bytes,
		"\"from\":\"%s\",\"pictures\":%u,\"gap_us\":%u,\"take_us\":%u,\"slowest_us\":%u,\"draw_us\":%u,\"stand\":\"%s\","
		"\"away\":%.2f,\"found\":%s,\"size\":%.2f,\"off\":%.2f,\"count\":%u,\"at\":%.2f,\"reach\":%.2f,\"floor\":%s,\"high\":%.2f,"
		"\"down\":%.1f,\"lean\":%.1f,\"meter_down\":%.1f,\"joints_off_mm\":%.0f",
		!any ? "nothing" : now.drawn ? "drawing" : "camera", (unsigned)now.pictures, (unsigned)now.gap_us, (unsigned)now.take_us,
		(unsigned)now.slowest_us, (unsigned)now.draw_us, player_stand_name(now.stand), (double)now.away,
		now.found ? "true" : "false", (double)now.size, (double)now.off, (unsigned)now.count, (double)now.at, (double)now.reach,
		now.floor == FLOOR_SEEN ? "true" : "false", (double)now.high, (double)now.down, (double)now.lean, (double)now.meter_down,
		(double)now.joints_off * 1000.0);
}
