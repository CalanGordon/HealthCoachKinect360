// Draws the exercises and the screens into pictures, on GitHub's machine, which publishes them beside the build
// (mac/previews.sh fetches them):
//   preview <folder>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "../src/coach.h"
#include "../src/draw.h"
#include "../src/figure.h"
#include "../src/film.h"
#include "../src/font.h"
#include "../src/font_data.h"
#include "../src/moves.h"
#include "../src/pad.h"
#include "../src/player.h"
#include "../src/put.h"
#include "../src/skin.h"
#include "picture.h"
#include "sitters.h"

static DrawList list;
static Picture picture;
static const char *folder;

static void save(const char *name)
{
	char path[256];
	(void)put(path, sizeof path, "%s/%s.png", folder, name);
	if (!stbi_write_png(path, DRAW_WIDTH, DRAW_HEIGHT, 3, picture.pixels, DRAW_WIDTH * 3)) {
		fprintf(stderr, "preview: couldn't write %s\n", path);
		exit(1);
	}
	if (list.dropped) {
		fprintf(stderr, "preview: %s dropped %u triangles\n", name, (unsigned)list.dropped);
		exit(1);
	}
	printf("%s: %u corners, %u letters, %u commands\n", name, (unsigned)list.corner_count, (unsigned)list.letter_count,
		(unsigned)list.command_count);
}

// Six moves to a picture, each at four times of its round.
static void gallery(void)
{
	enum { ACROSS = 2, DOWN = 3, TIMES = 4 };
	static const Look look = { 0xFFE8B793, 0xFF35C6A0, 0xFF33415C, 0xFFF2F5F9, 0xFF3A2A25 };
	uint32_t page = 0;
	uint32_t cell = 0;
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		if (cell == 0) {
			picture_clear(&picture, 0xFF1A2233);
			page++;
		}
		const Move *const move = move_get((MoveId)id);
		const float left = (float)(cell % ACROSS) * DRAW_WIDTH / ACROSS;
		const float top = (float)(cell / ACROSS) * DRAW_HEIGHT / DOWN;
		draw_start(&list);
		draw_rect(&list, left + 4, top + 4, DRAW_WIDTH / ACROSS - 8, DRAW_HEIGHT / DOWN - 8, 0xFF243049, 0xFF1F293D);
		(void)draw_text(&list, FONT_SMALL, left + 16, top + 26, DRAW_LEFT, 0xFFFFFFFF, move->name);
		for (uint32_t time = 0; time < TIMES; time++) {
			Pose pose;
			move_pose((MoveId)id, 0.02f + (float)time * (move->reps == 2 || move->seconds > 8.0f ? 0.25f : 0.155f), RIGHT, &pose);
			const View view = move_view((MoveId)id, RIGHT, left + 84.0f + (float)time * 157.0f, top + 206.0f, 92.0f);
			if (time == 0)
				move_scene(&list, (MoveId)id, &view, 0xFF35C6A0);
			figure_draw(&list, &pose, &view, &look);
		}
		picture_draw(&picture, &list);
		cell = (cell + 1) % (ACROSS * DOWN);
		if (cell == 0 || id + 1 == MOVES) {
			char name[32];
			(void)put(name, sizeof name, "moves-%u", (unsigned)page);
			save(name);
		}
	}
}

// How the figure gets from one move to another, in six steps.
static void between(void)
{
	static const MoveId pairs[6][2] = { { MOVE_SQUAT, MOVE_PUSH_UP }, { MOVE_BRIDGE, MOVE_SUPERMAN }, { MOVE_JACKS, MOVE_LUNGE },
		{ MOVE_CRUNCH, MOVE_COBRA }, { MOVE_CHILD, MOVE_FOLD }, { MOVE_PLANK, MOVE_SIDE_PLANK } };
	picture_clear(&picture, 0xFF1A2233);
	draw_start(&list);
	for (uint32_t pair = 0; pair < 6; pair++) {
		const float left = (float)(pair % 2) * DRAW_WIDTH / 2.0f;
		const float top = (float)(pair / 2) * DRAW_HEIGHT / 3.0f;
		for (uint32_t i = 0; i < 6; i++) {
			// A list holds a few figures at most.
			draw_start(&list);
			static Stage stage;
			stage = (Stage){ .started = false };
			stage_aim(&stage, left + 76.0f + (float)i * 100.0f, top + 200.0f, 82.0f, 0xFF35C6A0, true);
			stage_show(&stage, pairs[pair][0], LEFT);
			stage_pass(&stage, 0.4);
			stage_show(&stage, pairs[pair][1], LEFT);
			stage_pass(&stage, 0.55 * (double)i / 5.0);
			stage_draw(&stage, &list);
			picture_draw(&picture, &list);
		}
	}
	save("between");
}

static Coach coach;
static CoachInput input;
// Somebody drawn before the Kinect, who does what the coach shows, if `filmed`.
static bool filmed;
static Film film;
static Player player;
static PlayerView view;
// Whether the pictures say nothing, as a sensor's first ones do, or with something over its lens.
static bool dark;
// Whether two who sit behind a table and wave are there instead, and for how many pictures they have been.
static bool sitting;
static uint32_t sat;
// And in their own colours, if `coloured`.
static bool coloured;
static SceneEye eye;
static Skin skin;

static void see_sitting(uint16_t mm[OUTLINE_PLACES], Skeleton *placed)
{
	const float seconds = (float)sat++ / 30.0f;
	Pose pose;
	Skeleton figure;
	sitters_two(&film.scene, seconds, (Waves){ 1.0f, 60.0f }, (Waves){ 1.3f, 60.0f }, 0.0f, &pose);
	figure_solve(&pose, &figure);
	scene_place(&film.scene, &figure, placed);
	film.scene.seed = ++film.pictures;
	scene_see(&film.scene, placed, mm, NULL);
}

// The Kinect's next picture.
static void see(const CoachOutput *output)
{
	static uint16_t mm[OUTLINE_PLACES];
	static uint8_t colours[COLOUR_BYTES];
	Skeleton placed;
	player_set(&player, &output->task);
	film_show(&film, output->task.move, output->task.side);
	if (sitting)
		see_sitting(mm, &placed);
	else
		film_next(&film, 1.0 / 30.0, mm, &placed);
	if (dark)
		memset(mm, 0, sizeof mm);
	player_take(&player, mm, scene_up(&film.scene), 1.0f / 30.0f, &view);
	if (coloured)
		scene_colours(&film.scene, &placed, &eye, false, colours);
	skin_take(&skin, &player.outline, coloured ? colours : NULL, 1.0f / 30.0f, false, &view.mirror);
	input.player = &view;
}

static void pass(double seconds)
{
	static uint32_t frame;
	CoachOutput output;
	for (double left = seconds; left > 0.0; left -= 1.0 / 60.0) {
		input.passed = 1.0 / 60.0;
		input.now += input.passed;
		coach_step(&coach, &input, &output);
		input.pressed = 0;
		input.repeated = 0;
		if (filmed && frame++ % 2 == 0)
			see(&output);
	}
}

static void press(uint16_t buttons, double then)
{
	input.pressed = buttons;
	input.repeated = buttons & PAD_DIRECTIONS;
	pass(then);
}

static void order(const char *name, const char *value, double then)
{
	CoachOutput output = { .sounds = 0 };
	if (!coach_command(&coach, name, value, &output)) {
		fprintf(stderr, "preview: %s %s was refused\n", name, value);
		exit(1);
	}
	pass(then);
}

static void shoot(const char *name)
{
	screens_draw(&coach, &list);
	picture_clear(&picture, 0xFF000000);
	picture_draw(&picture, &list);
	save(name);
}

static void screens(void)
{
	input = (CoachInput){ .now = 1000.0, .speed = 1, .when = { day_of(2026, 12, 23), 21 * 60 + 12 }, .pad_connected = true,
		.link_on = true, .link_used = true };
	input.kinect = (CoachKinect){ .known = true, .plugged = true, .ready = true, .threshold = 4.0f };
	coach_open(&coach, NULL, NULL, &input);
	pass(1.4);
	shoot("screen-01-first");
	// Three weeks of someone doing their best.
	static const struct {
		int ago;
		WorkoutId workout;
		uint32_t seconds;
		Feel feel;
	} past[] = { { 24, WORKOUT_WAKE_UP, 300, FEEL_EASY }, { 22, WORKOUT_FULL_BODY, 620, FEEL_HARD }, { 21, WORKOUT_STRETCH, 330, FEEL_GOOD },
		{ 18, WORKOUT_CARDIO, 480, FEEL_GOOD }, { 17, WORKOUT_CORE, 400, FEEL_GOOD }, { 16, WORKOUT_BREAK, 100, FEEL_NONE },
		{ 13, WORKOUT_FULL_BODY, 640, FEEL_GOOD }, { 11, WORKOUT_GENTLE, 290, FEEL_EASY }, { 10, WORKOUT_CARDIO, 500, FEEL_HARD },
		{ 8, WORKOUT_CORE, 420, FEEL_GOOD }, { 5, WORKOUT_FULL_BODY, 650, FEEL_GOOD }, { 3, WORKOUT_CARDIO, 520, FEEL_GOOD },
		{ 2, WORKOUT_CORE, 430, FEEL_EASY }, { 1, WORKOUT_GENTLE, 300, FEEL_GOOD } };
	store_reset(&coach.store);
	for (uint32_t i = 0; i < sizeof past / sizeof past[0]; i++)
		store_add_done(&coach.store, &(Done){ .when = { input.when.day - past[i].ago, 1100 }, .workout = past[i].workout,
			.seconds = past[i].seconds, .moves = 9, .whole = i != 5, .feel = past[i].feel });
	static const uint32_t pulses[] = { 74, 72, 75, 71, 70, 68, 69, 66 };
	for (uint32_t i = 0; i < 8; i++)
		store_add_pulse(&coach.store, &(Pulse){ { input.when.day - 16 + (int32_t)i * 2, 500 }, pulses[i], false });
	input.when.minute = 16 * 60 + 5;
	static char text[STORE_BYTES];
	(void)store_write(&coach.store, text, sizeof text);
	coach_open(&coach, text, NULL, &input);
	pass(2.2);
	shoot("screen-02-home");
	press(PAD_DOWN, 0.10);
	press(PAD_DOWN, 1.6);
	shoot("screen-03-home-other");
	press(PAD_B, 0.5);
	shoot("screen-04-leaving");
	press(PAD_A, 0.5);
	shoot("screen-04-leaving-soon");
	press(PAD_B, 0.5);
	order("open", "full-body", 1.0);
	press(PAD_DOWN, 0.2);
	press(PAD_DOWN, 1.7);
	shoot("screen-05-detail");
	press(PAD_A, 3.4);
	shoot("screen-06-ready");
	order("step", "5", 9.3);
	shoot("screen-07-work");
	order("step", "8", 4.0);
	shoot("screen-08-rest");
	order("step", "9", 32.2);
	shoot("screen-09-last-seconds");
	press(PAD_A, 0.6);
	shoot("screen-10-paused");
	order("start", "cardio", 0.5);
	order("step", "5", 6.4);
	input.kinect.thuds += 9;
	pass(0.1);
	shoot("screen-11-jumping");
	order("start", "breathe", 0.5);
	order("step", "1", 33.6);
	shoot("screen-12-breathe");
	order("start", "stretch", 0.5);
	order("step", "8", 2.6);
	shoot("screen-13-side");
	order("start", "break", 0.5);
	input.speed = 20;
	pass(9.0);
	input.speed = 1;
	pass(2.0);
	shoot("screen-14-done");
	press(PAD_A, 1.2);
	shoot("screen-15-home-after");
	press(PAD_Y, 1.0);
	shoot("screen-16-pulse");
	for (int i = 0; i < 9; i++)
		press(PAD_A, 0.85);
	press(PAD_A, 0.04);
	shoot("screen-17-pulse-counting");
	for (int i = 0; i < 8; i++)
		press(PAD_A, 0.85);
	shoot("screen-18-pulse-kept");
	press(PAD_B, 0.4);
	press(PAD_X, 1.0);
	shoot("screen-19-progress");
	press(PAD_B, 0.4);
	press(PAD_START, 1.0);
	shoot("screen-20-settings");
	press(PAD_UP, 0.4);
	press(PAD_A, 0.6);
	static float strays[180];
	for (int i = 0; i < 180; i++) {
		const int since = i % 44;
		strays[i] = 0.6f + 0.5f * (float)(i * 7 % 5) / 5.0f + (since < 14 ? 11.0f * powf(0.78f, (float)since) : 0.0f);
	}
	input.kinect.strays = strays;
	input.kinect.stray_count = 180;
	input.kinect.thuds += 4;
	pass(0.1);
	shoot("screen-21-kinect");
	input.pad_connected = false;
	order("screen", "home", 1.0);
	shoot("screen-22-controller-off");
}

// The same while the Kinect's microphones listen for claps.
static void heard(void)
{
	input.pad_connected = true;
	input.claps.on = true;
	order("open", "cardio", 1.0);
	shoot("claps-01-detail");
	order("start", "full-body", 0.5);
	order("step", "5", 6.0);
	shoot("claps-02-work");
	press(PAD_A, 0.6);
	shoot("claps-03-paused");
	order("start", "cardio", 0.5);
	order("step", "5", 6.0);
	input.pad_connected = false;
	pass(0.1);
	shoot("claps-04-jacks-controller-off");
	input.pad_connected = true;
	input.claps.on = false;
}

// Has them walk there in two seconds.
static void step_to(float aside, float away)
{
	const float from_aside = film.scene.aside;
	const float from_away = film.scene.away;
	for (int i = 1; i <= 60; i++) {
		film.scene.aside = from_aside + (aside - from_aside) * (float)i / 60.0f;
		film.scene.away = from_away + (away - from_away) * (float)i / 60.0f;
		pass(1.0 / 30.0);
	}
}

// The same with the Kinect's cameras on.
// Waits for the coach to say what is wrong with it, and for the words to be all there.
static void until_said(const char *name)
{
	float share = 0.0f;
	for (int i = 0; i < 40 && (!coach_says(&coach, &share) || share < 1.0f); i++)
		pass(0.25);
	pass(0.3);
	if (!coach_says(&coach, &share))
		printf("preview: nothing was said for %s\n", name);
	shoot(name);
}

static void seen(void)
{
	input.pad_connected = true;
	filmed = true;
	film_start(&film);
	player_start(&player);
	skin_start(&skin);
	order("screen", "home", 0.6);
	order("screen", "kinect", 1.3);
	shoot("seen-01-kinect");
	pass(3.0);
	shoot("seen-02-kinect-squat");
	step_to(1.2f, 2.7f);
	shoot("seen-03-kinect-aside");
	step_to(0.05f, 2.7f);
	order("screen", "settings", 0.6);
	shoot("seen-04-settings");
	order("start", "full-body", 0.5);
	order("step", "5", 8.0);
	shoot("seen-05-squats");
	order("step", "3", 5.0);
	shoot("seen-06-arms");
	order("step", "7", 7.5);
	shoot("seen-07-push-ups");
	order("step", "8", 4.0);
	shoot("seen-08-rest");
	order("step", "1", 0.5);
	step_to(0.05f, 1.4f);
	pass(1.0);
	shoot("seen-09-near");
	step_to(0.05f, 2.7f);
	order("start", "breathe", 0.5);
	order("step", "1", 8.0);
	shoot("seen-10-breathe");
	order("start", "core", 0.5);
	order("step", "3", 6.0);
	shoot("seen-11-core");
	order("start", "cardio", 0.5);
	order("step", "3", 6.0);
	shoot("seen-12-cardio");
	order("start", "core", 0.5);
	order("step", "5", 6.0);
	shoot("seen-13-plank");
	order("step", "9", 6.0);
	shoot("seen-14-side-plank");
	order("step", "11", 6.0);
	shoot("seen-15-side-plank-right");
	order("screen", "kinect", 0.5);
	film.scene.down = -0.11f;
	pass(4.0);
	shoot("seen-16-kinect-looks-up");
	film_start(&film);
	// Done badly: what the coach says to that.
	film.far = 0.40f;
	order("screen", "home", 0.5);
	order("screen", "kinect", 0.5);
	until_said("seen-17-kinect-too-high");
	press(PAD_A, 0.5);
	until_said("seen-18-kinect-mirror-too-high");
	press(PAD_A, 0.5);
	order("start", "full-body", 0.5);
	order("step", "5", 4.0);
	until_said("seen-19-squats-too-high");
	order("step", "9", 4.0);
	until_said("seen-20-lunges-too-high");
	order("step", "7", 4.0);
	until_said("seen-21-push-ups-too-high");
	order("start", "stretch", 0.5);
	order("step", "5", 4.0);
	until_said("seen-22-stretch-too-little");
	// A sensor on a low shelf that looks down a little: heads are out of its picture.
	film_start(&film);
	player_start(&player);
	film.scene.high = 0.6f;
	film.scene.down = 0.025f;
	order("screen", "home", 0.5);
	order("screen", "kinect", 6.0);
	shoot("seen-23-kinect-looks-down");
	order("start", "full-body", 0.5);
	order("step", "5", 7.0);
	shoot("seen-24-squats-looks-down");
	// Seen from their left side and from behind, in what people wear.
	static const struct {
		const char *kinect, *squats;
		float turned;
		uint32_t dress;
	} sides[] = {
		{ "seen-25-kinect-left-side", "seen-26-squats-left-side", 0.5f * 3.14159265f, 4 },
		{ "seen-27-kinect-behind", "seen-28-squats-behind", 3.14159265f, 7 },
		{ "seen-29-kinect-half-right", "seen-30-squats-half-right", -0.25f * 3.14159265f, 11 },
	};
	for (uint32_t i = 0; i < sizeof sides / sizeof *sides; i++) {
		film_start(&film);
		player_start(&player);
		scene_dress(&film.scene, sides[i].dress);
		order("screen", "home", 0.5);
		order("screen", "kinect", 1.5);
		// They are seen to turn, as anybody is who doesn't come in backwards.
		for (uint32_t k = 1; k <= 25; k++) {
			film.faces = sides[i].turned * (float)k / 25.0f;
			order("screen", "kinect", 0.04);
		}
		order("screen", "kinect", 3.5);
		shoot(sides[i].kinect);
		order("start", "full-body", 0.5);
		order("step", "5", 7.0);
		shoot(sides[i].squats);
	}
	film_start(&film);
	player_start(&player);
}

// Somebody else, who stands there, or walks across the room, so tall, so far off and so far to the player's right.
static void place_other(bool walks, float tall, float away, float aside)
{
	static Skeleton other;
	Pose pose;
	Skeleton figure;
	Scene there = film.scene;
	if (walks)
		move_pose(MOVE_MARCH, 0.3f, LEFT, &pose);
	else
		pose_stand(&pose);
	figure_solve(&pose, &figure);
	there.away = away;
	there.aside = aside;
	there.turned = walks ? 1.5708f : 0.0f;
	there.tall = tall;
	scene_place(&there, &figure, &other);
	film.scene.other = &other;
	film.scene.other_tall = tall;
}

// What the Kinect sees, in its corner and on its own page, in all that can become of it.
static void viewed(void)
{
	input.pad_connected = true;
	film_start(&film);
	order("open", "full-body", 3.0);
	shoot("view-01-detail");
	press(PAD_Y, 1.0);
	shoot("view-02-detail-without");
	order("start", "full-body", 0.5);
	order("step", "5", 8.0);
	shoot("view-03-squats-without");
	press(PAD_Y, 1.0);
	press(PAD_A, 0.8);
	shoot("view-04-paused");
	press(PAD_A, 0.5);
	step_to(1.15f, 2.7f);
	pass(0.6);
	shoot("view-05-aside");
	step_to(0.05f, 2.7f);
	place_other(false, 0.95f, 3.1f, 0.95f);
	pass(1.5);
	shoot("view-06-somebody-else");
	for (int i = 0; i <= 30; i++) {
		place_other(true, 0.97f, 1.5f, -1.5f + 1.45f * (float)i / 30.0f);
		pass(1.0 / 30.0);
	}
	pass(0.5);
	shoot("view-07-in-the-way");
	film.scene.other = NULL;
	pass(1.5);
	film.scene.nobody = true;
	pass(1.5);
	shoot("view-08-nobody");
	film.scene.nobody = false;
	order("screen", "settings", 0.5);
	while (coach.setting != SETTING_VIEW)
		press(PAD_DOWN, 0.1);
	pass(2.0);
	shoot("view-09-settings");
	order("screen", "home", 1.0);
	shoot("view-10-home");
	order("screen", "kinect", 1.0);
	shoot("view-11-kinect");
	press(PAD_A, 0.6);
	shoot("view-12-kinect-mirror");
	input.link_on = !input.link_on;
	press(PAD_A, 0.6);
	shoot("view-28-kinect-no-link");
	input.link_on = !input.link_on;
	press(PAD_A, 0.3);
	press(PAD_A, 0.3);
	step_to(0.05f, 1.3f);
	pass(1.0);
	shoot("view-13-kinect-near");
	step_to(0.05f, 2.7f);
	// In a room as people have them: a bookcase, a table, a chair, a box on the floor, and the wall farther off.
	static const SceneBox things[] = { { { -2.2f, 0.0f, 3.2f }, { -1.3f, 2.0f, 3.6f } }, { { 0.9f, 0.0f, 3.0f }, { 2.0f, 0.75f, 3.7f } },
		{ { -1.15f, 0.0f, 2.3f }, { -0.7f, 0.45f, 2.8f } }, { { 1.2f, 0.75f, 3.3f }, { 1.6f, 1.25f, 3.5f } },
		{ { 0.75f, 0.0f, 1.9f }, { 1.05f, 0.3f, 2.2f } } };
	film_start(&film);
	film.scene.wall = 4.8f;
	film.scene.boxes = sizeof things / sizeof things[0];
	memcpy(film.scene.box, things, sizeof things);
	player_start(&player);
	pass(3.0);
	shoot("view-19-kinect-furnished");
	order("start", "full-body", 0.5);
	order("step", "3", 5.0);
	shoot("view-20-arms-furnished");
	order("step", "9", 6.0);
	shoot("view-21-lunges-furnished");
	// Two who sit behind a table, on the page and in the corner.
	film_start(&film);
	sitters_room(&film.scene);
	player_start(&player);
	sitting = true;
	order("screen", "kinect", 0.3);
	pass(4.0);
	shoot("view-30-kinect-sitting");
	order("start", "full-body", 0.5);
	order("step", "5", 2.0);
	shoot("view-31-squats-sitting");
	sitting = false;
	film_start(&film);
	// The first pictures after the camera's start, in which there is nothing; and something over the lens.
	player_start(&player);
	dark = true;
	input.camera = COACH_CAMERA_STARTING;
	pass(1.0);
	shoot("view-22-first-pictures");
	order("screen", "kinect", 1.0);
	shoot("view-23-kinect-first-pictures");
	input.camera = COACH_CAMERA_STOPPED;
	order("start", "full-body", 0.5);
	order("step", "5", 2.0);
	shoot("view-24-covered");
	dark = false;
	player_start(&player);
	// While no picture comes, for one reason or another.
	filmed = false;
	input.player = NULL;
	order("start", "full-body", 0.5);
	order("step", "5", 5.0);
	static const char *const names[COACH_CAMERAS] = {
		[COACH_CAMERA_OFF] = "view-14-camera-off",
		[COACH_CAMERA_IDLE] = "view-25-camera-idle",
		[COACH_CAMERA_STOPPING] = "view-29-camera-stopping",
		[COACH_CAMERA_STARTING] = "view-15-camera-starting",
		[COACH_CAMERA_STOPPED] = "view-16-camera-stopped",
		[COACH_CAMERA_SILENT] = "view-17-camera-silent",
	};
	for (uint32_t i = 0; i < COACH_CAMERAS; i++) {
		input.camera = (CoachCamera)i;
		pass(0.1);
		shoot(names[i]);
	}
	input.camera = COACH_CAMERA_OFF;
	input.kinect.plugged = false;
	pass(0.1);
	shoot("view-18-not-plugged-in");
	input.kinect.plugged = true;
	// It is off as it may have stopped the console.
	coach.camera_blamed = true;
	pass(0.1);
	shoot("view-26-camera-blamed");
	order("screen", "settings", 0.5);
	while (coach.setting != SETTING_CAMERA)
		press(PAD_DOWN, 0.1);
	pass(1.0);
	shoot("view-27-settings-blamed");
	coach.camera_blamed = false;
	filmed = true;
}

// Lets the colours come up, as the lens is known, and go again.
static void shoot_coloured(const char *name)
{
	coloured = true;
	pass(0.7);
	shoot(name);
	coloured = false;
	pass(0.1);
}

// The same with the player in their own colours.
static void in_colour(void)
{
	film.scene.down = 0.01f;
	scene_eye_usual(&eye);
	eye.lamp = vec(-0.6f, 2.3f, -1.4f);
	eye.shade = 0.3f;
	skin.lens = eye.lens;
	skin.next = eye.lens;
	skin.found = true;
	order("screen", "kinect", 0.5);
	press(PAD_A, 3.5);
	shoot_coloured("own-01-kinect");
	order("start", "full-body", 0.5);
	order("step", "5", 8.0);
	shoot_coloured("own-02-squats");
	order("step", "3", 5.0);
	shoot_coloured("own-03-arms");
	order("step", "7", 7.5);
	shoot_coloured("own-04-push-ups");
	order("step", "1", 3.5);
	step_to(0.05f, 1.6f);
	shoot_coloured("own-05-near");
	step_to(0.05f, 2.7f);
	// In what people do wear.
	static const char *const names[DRESSES] = { NULL, "own-06-grey", "own-07-light", "own-08-black" };
	order("screen", "kinect", 0.5);
	press(PAD_A, 0.5);
	for (uint32_t i = 1; i < DRESSES; i++) {
		eye.dress = (SceneDress)i;
		eye.light = 0.7f;
		shoot_coloured(names[i]);
	}
	eye.light = 0.3f;
	shoot_coloured("own-09-dim");
	order("start", "full-body", 0.5);
	order("step", "5", 8.0);
	shoot_coloured("own-10-squats-black");
	// Just as one is counted; and lying down, where the coach's arms reach up to them.
	eye.dress = DRESS_GREY;
	eye.light = 0.8f;
	coloured = true;
	pass(0.7);
	const uint32_t had = coach.reps;
	for (int i = 0; i < 600 && coach.reps == had; i++)
		pass(1.0 / 60.0);
	shoot("own-11-squats-counted");
	coloured = false;
	order("start", "core", 0.5);
	order("step", "3", 6.0);
	shoot_coloured("own-12-dead-bug");
}

int main(int argc, char **argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: preview <folder>\n");
		return 1;
	}
	folder = argv[1];
	if (!font_open(font_data, font_data_bytes())) {
		fprintf(stderr, "preview: the lettering doesn't read\n");
		return 1;
	}
	gallery();
	between();
	screens();
	heard();
	seen();
	in_colour();
	viewed();
	return 0;
}
