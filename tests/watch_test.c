// Tests the thread that watches the player, src/player_watch.c, on GitHub's machine and in real time, with the parts of the
// console that it asks played here: the camera, whose pictures are of somebody drawn, and the accelerometer.

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../src/app_log.h"
#include "../src/camera.h"
#include "../src/clock.h"
#include "../src/film.h"
#include "../src/net.h"
#include "../src/player_watch.h"
#include "../src/sensor.h"
#include "../src/threads.h"
#include "xsdk/thread.h"

static unsigned passed;
static unsigned failed;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static uint16_t taken[OUTLINE_PLACES];
static uint32_t number;
static int32_t gravity[3];
// The camera's colour picture is one colour all over; whether it is lent, how often it was asked for, and whether it was asked
// for again before it was given back, or for another moment than that of the depth picture that was given last.
static uint8_t coloured[COLOUR_BYTES];
static uint32_t given_us;
static bool lent;
static uint32_t asked;
static bool twice;
static bool strange;

int32_t xsdk_thread_sleep(uint32_t milliseconds)
{
	const struct timespec time = { .tv_sec = milliseconds / 1000, .tv_nsec = (long)(milliseconds % 1000) * 1000000 };
	return nanosleep(&time, NULL);
}

NTSTATUS xsdk_thread_set_priority(HANDLE thread, int32_t priority, int32_t *previous)
{
	(void)thread;
	(void)priority;
	(void)previous;
	return 0;
}

void threads_move(AppThread to, const char *name)
{
	(void)to;
	(void)name;
}

void sensor_read(SensorState *state)
{
	pthread_mutex_lock(&lock);
	*state = (SensorState){ .gravity = { gravity[0], gravity[1], gravity[2] } };
	pthread_mutex_unlock(&lock);
}

uint32_t camera_depth(uint16_t to[DEPTH_ROWS * DEPTH_COLUMNS], uint32_t after, uint32_t *came_us)
{
	pthread_mutex_lock(&lock);
	const uint32_t last = number;
	if (last != after)
		memcpy(to, taken, sizeof taken);
	*came_us = last * 33333;
	given_us = *came_us;
	pthread_mutex_unlock(&lock);
	return last;
}

const uint8_t *camera_colour(uint32_t came_us)
{
	pthread_mutex_lock(&lock);
	twice = twice || lent;
	strange = strange || came_us != given_us;
	lent = came_us == given_us;
	const bool have = lent;
	asked++;
	pthread_mutex_unlock(&lock);
	return have ? coloured : NULL;
}

void camera_colour_done(void)
{
	pthread_mutex_lock(&lock);
	lent = false;
	pthread_mutex_unlock(&lock);
}

static uint32_t times_asked(void)
{
	pthread_mutex_lock(&lock);
	const uint32_t times = asked;
	pthread_mutex_unlock(&lock);
	return times;
}

// Told to by the word "wrong", the net's sums come out as they might if an instruction did something else on the console than where they
// are tested: it has the whole body half a metre higher, and is as sure of that as ever. The linker puts this before net_run.
static bool sums_wrong;
void __real_net_run(const float *planes, const float *extras, float *says);
void __wrap_net_run(const float *planes, const float *extras, float *says);

void __wrap_net_run(const float *planes, const float *extras, float *says)
{
	__real_net_run(planes, extras, says);
	// Of each joint where it is, across, up and ahead, and how far off that may be.
	float *const joint = &says[GLANCE_TURNS + 1];
	for (uint32_t i = 0; sums_wrong && i < GLANCE_SIDES * JOINTS; i++)
		joint[4 * i + 1] += 0.5f;
}

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	if (!good)
		printf("FAIL: %s\n", what);
}

// The pictures that the camera will give, and the way up in each. They are drawn before anything else runs, as the thread that
// draws somebody for the watch does so with the same things (src/scene.c).
enum { PICTURES = 120 };
static uint16_t drawn[PICTURES][OUTLINE_PLACES];
static Vec ups[PICTURES];

static void draw_all(Film *film)
{
	film_start(film);
	for (uint32_t i = 0; i < PICTURES; i++) {
		Skeleton placed;
		film_next(film, 1.0 / 30.0, drawn[i], &placed);
		ups[i] = scene_up(&film->scene);
	}
}

// The camera gives the next one.
static void take(void)
{
	pthread_mutex_lock(&lock);
	const Vec up = ups[number % PICTURES];
	memcpy(taken, drawn[number % PICTURES], sizeof taken);
	number++;
	// The sensor's own counts, its x left as it is unknown.
	gravity[0] = 30;
	gravity[1] = (int32_t)(800.0f * up.y);
	gravity[2] = (int32_t)(800.0f * up.z);
	pthread_mutex_unlock(&lock);
}

// Waits for the watch to say this of itself, half a minute at most, as the machine may be busy with all the other tests. The
// camera gives its pictures meanwhile, if it is to.
static bool says(const char *what, bool camera)
{
	char text[1024];
	for (uint32_t i = 0; i < 1000; i++) {
		(void)player_watch_describe(text, sizeof text);
		if (strstr(text, what))
			return true;
		if (camera)
			take();
		(void)xsdk_thread_sleep(28);
	}
	return false;
}

// How many pictures it says nobody ever saw.
static uint32_t passed_over(void)
{
	char text[1024];
	(void)player_watch_describe(text, sizeof text);
	const char *const at = strstr(text, "\"passed_over\":");
	return at ? (uint32_t)strtoul(strchr(at, ':') + 1, NULL, 10) : UINT32_MAX;
}

// Whatever the coach's thread looks at stands still while it does.
static uint32_t sum_of(const PlayerView *view)
{
	static uint32_t words[sizeof *view / 4];
	memcpy(words, view, sizeof words);
	uint32_t sum = 0;
	for (size_t i = 0; i < sizeof words / sizeof words[0]; i++)
		sum = sum * 31 + words[i];
	return sum;
}

// How it goes with a net that is wrong: the app finds that out at its start, and goes by the pictures alone.
static int test_wrong(void)
{
	char text[1024];
	sums_wrong = true;
	printf("with a wrong net, of which the app has to say FAIL:\n");
	player_watch_start();
	const PlayerTask task = { .move = MOVE_SQUAT, .side = LEFT, .turn = 1, .counting = true, .sight = true };
	player_watch_set(&task);
	check(player_watch_command("drawn", "on"), "somebody is drawn");
	const PlayerView *view = NULL;
	for (uint32_t i = 0; i < 600 && (!view || view->number < 245); i++) {
		(void)xsdk_thread_sleep(100);
		view = player_watch_see();
	}
	check(view && view->number >= 245 && view->stand == PLAYER_WELL && view->body.found && view->count > 0,
		"by a net that says something else than where it learnt nobody goes, and they are followed and counted");
	(void)player_watch_describe(text, sizeof text);
	check(strstr(text, "\"glance_us\":0,\"from_glance_mm\":-1,") != NULL, "it says that there is no net to go by");
	printf("%s\n", text);
	player_watch_stop();
	uint32_t good;
	uint32_t bad;
	app_check_counts(&good, &bad);
	check(bad == 1 && good == 2, "the app has found that out itself, and all else as it must be");
	printf("with a wrong net: %u passed, %u failed\n", passed, failed);
	return failed != 0;
}

int main(int count, char **words)
{
	if (count > 1 && strcmp(words[1], "wrong") == 0)
		return test_wrong();
	char text[1024];
	static Film film;
	draw_all(&film);
	check(player_watch_see() == NULL, "nobody is seen before it starts");
	check(!player_watch_command("drawn", "on"), "nor drawn");
	player_watch_start();
	(void)xsdk_thread_sleep(100);
	check(player_watch_see() == NULL, "nobody is seen without a picture");
	check(!player_watch_command("camera", "depth") && !player_watch_command("drawn", "maybe"), "it knows its own orders");

	// Somebody drawn does squats, and is counted.
	const double began = clock_seconds();
	check(player_watch_command("drawn", "on"), "somebody is drawn");
	PlayerTask task = { .move = MOVE_SQUAT, .side = LEFT, .turn = 1, .counting = true, .sight = true };
	player_watch_set(&task);
	const PlayerView *view = NULL;
	uint32_t looks = 0;
	uint32_t changed = 0;
	uint32_t last = 0;
	bool forward = true;
	for (uint32_t i = 0; i < 95; i++) {
		view = player_watch_see();
		if (view) {
			const uint32_t before = sum_of(view);
			forward = forward && view->number >= last;
			last = view->number;
			(void)xsdk_thread_sleep(100);
			looks++;
			changed += sum_of(view) != before;
		} else {
			(void)xsdk_thread_sleep(100);
		}
	}
	// At the 239th picture the app checks how far off somebody drawn has their joints: a busy machine may still be on its way there.
	for (uint32_t i = 0; i < 300 && last < 240; i++) {
		(void)xsdk_thread_sleep(100);
		view = player_watch_see();
		last = view ? view->number : last;
	}
	view = player_watch_see();
	check(view && view->stand == PLAYER_WELL && view->body.found, "they are seen");
	// It takes them 1.3 s to begin; and however long the machine has taken for all this, the last may not be counted yet.
	const float squats = (float)((clock_seconds() - began - 1.3) / (double)move_get(MOVE_SQUAT)->seconds);
	check(view && view->counts && view->turn == 1 && (float)view->count > squats - 1.3f && (float)view->count < squats + 0.5f,
		"and counted");
	const uint32_t done = view ? view->count : 0;
	check(looks > 80 && changed == 0 && forward && last >= 240, "what the coach looks at stands still");
	size_t length = player_watch_describe(text, sizeof text);
	check(length < 840 && strstr(text, "\"from\":\"drawing\"") && strstr(text, "\"stand\":\"well\"") && strstr(text, "\"floor\":true"),
		"it says how it goes");
	check(view && view->sight.found == SIGHT_PERSON && strstr(text, "\"sight\":\"person\",\"parts\":\"SSSSSS\""),
		"and that all of them is seen");
	check(view && view->side == PLAYER_FRONT && strstr(text, "\"side\":\"front\",\"turned\":") && !strstr(text, "\"glance_us\":0,") &&
		!strstr(text, "\"from_glance_mm\":-1,"), "from which side, and that the net says so");
	printf("%s\n", text);
	(void)player_watch_command("drawn", "off");
	(void)xsdk_thread_sleep(100);
	(void)player_watch_describe(text, sizeof text);
	check(strstr(text, "\"from\":\"drawing\"") != NULL, "what was drawn a moment ago isn't called the camera's");
	check(says("\"from\":\"nothing\"", false), "it says so once the pictures end");
	check(player_watch_see() == NULL, "and nobody is seen");
	// They come back within the same go at the squats.
	(void)player_watch_command("drawn", "on");
	check(says("\"from\":\"drawing\"", false), "they come back");
	(void)xsdk_thread_sleep(500);
	view = player_watch_see();
	check(view && view->turn == 1 && view->count >= done && view->count <= done + 1, "a gap in the pictures costs nobody what they have done");
	player_watch_forget_room();
	(void)player_watch_command("drawn", "off");

	// The camera's pictures, with the way up from the accelerometer.
	task.turn = 2;
	player_watch_set(&task);
	for (uint32_t i = 0; i < 75; i++) {
		take();
		(void)xsdk_thread_sleep(28);
	}
	check(says("\"from\":\"camera\"", true) && says("\"found\":true", true), "the camera's pictures are looked at");
	view = player_watch_see();
	check(view && view->stand == PLAYER_WELL && view->body.found && view->turn == 2 && view->count == 0, "somebody before the camera is seen");
	check(view && fabsf(view->away - film.scene.away) < 0.15f, "and where they are");
	length = player_watch_describe(text, sizeof text);
	check(length < 840 && strstr(text, "\"from\":\"camera\""), "it says that they are the camera's");
	check(!player_watch_drawn() && view && view->mirror.own == 0.0f, "and shows them as ever");
	// Four at once: it can only have a look at the last of them, or at one more.
	const uint32_t over = passed_over();
	for (uint32_t i = 0; i < 4; i++)
		take();
	(void)xsdk_thread_sleep(500);
	check(passed_over() - over >= 2 && passed_over() - over <= 3, "it says how many pictures it has passed over");

	// In their own colours, if somebody asks for that.
	check(times_asked() == 0, "nobody asks for the camera's colour pictures unless told to");
	check(player_watch_command("own-colours", "on") && !player_watch_command("own-colours", "maybe"), "now they are wanted");
	for (uint32_t i = 0; i < 1000 && times_asked() <= 5; i++) {
		take();
		(void)xsdk_thread_sleep(28);
	}
	check(times_asked() > 5, "so they are asked for");
	task = (PlayerTask){ .move = MOVE_JACKS, .side = LEFT, .turn = 3 };
	player_watch_set(&task);
	check(player_watch_command("drawn-colours", "on") && player_watch_command("drawn", "on"), "somebody drawn has colours, too");
	// Once it is found how the lens lies, however slow the machine.
	bool own = false;
	for (uint32_t i = 0; i < 450 && !own; i++) {
		(void)xsdk_thread_sleep(100);
		(void)player_watch_describe(text, sizeof text);
		own = strstr(text, "\"from\":\"drawing\"") && strstr(text, "\"own\":1.00,") && !strstr(text, "\"colour_us\":0,");
	}
	view = player_watch_see();
	check(own && view && view->mirror.own > 0.99f && view->mirror.coloured, "and is seen in them");
	check(view && player_watch_drawn(), "it is known that they are drawn");
	printf("%s\n", text);
	const uint32_t before_off = times_asked();
	check(player_watch_command("own-colours", "off"), "they are no longer wanted");
	for (uint32_t i = 0; i < 50 && own; i++) {
		(void)xsdk_thread_sleep(100);
		(void)player_watch_describe(text, sizeof text);
		own = !strstr(text, "\"own\":0.00,\"colour_us\":0,");
	}
	view = player_watch_see();
	check(!own && view && view->mirror.own < 0.01f && !view->mirror.coloured, "and they go");
	(void)player_watch_command("drawn", "off");
	check(says("\"from\":\"camera\"", true) && times_asked() == before_off, "nor is the camera asked for any");
	player_watch_stop();
	check(!twice && !lent, "each picture that was lent was given back");
	check(!strange, "and was asked for by the moment of its depth picture");
	uint32_t good;
	uint32_t bad;
	app_check_counts(&good, &bad);
	// What the net says of its picture; their joints, what their parts are marked as, and the lens they are seen through.
	check(bad == 0 && good == 4, "what the app checks of itself is right as well");
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
