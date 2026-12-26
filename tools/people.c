// The app's own eyes on real people whose joints are known: films of one person each, which tools/people.py makes of the ITOP pictures.
//   people follow <film> <rows> [<exercise>]: has src/player.c follow them, picture after picture as on the console, and writes a Row for
//     each; and count, as if the coach had them do that exercise.
//   people glance <film> <rows> <more rows>: the same by the net alone, each picture by itself: with the joints of the side that it takes
//     for the likeliest, and in `more rows` with those of the side that they truly show.
//   people samples <film> <samples> <more>: writes what src/glance.c makes of every picture whose joints people have checked, and where
//     those are (tools/sample.h): once with the player as src/outline.c has found them by then, and once more with the set's own mask. In
//     `more` are those of the other pictures whose labels can be believed, without elbows and hands: the net has a say in that.
// Beside a film lies its stance: which way is up in the lens's own directions, how high the lens stands, metres, and how big they are.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/player.h"
#ifndef FOLLOW_ONLY
#include "../src/glance.h"
#include "sample.h"
#endif

enum {
	// The set's joints, in its own order.
	HEAD, NECK, ONE_SHOULDER, OTHER_SHOULDER, ONE_ELBOW, OTHER_ELBOW, ONE_HAND, OTHER_HAND, TORSO, ONE_HIP, OTHER_HIP, ONE_KNEE,
	OTHER_KNEE, ONE_FOOT, OTHER_FOOT,
	TOLD,
	// Pictures a second (tools/people.py).
	RATE = 15,
};

// Places of the person that no bone of the set's explains: nearer to the arms, the head and the trunk, and nearer to the legs. With more
// than BARE_MOST of them an arm or a leg is elsewhere than the set has it.
enum { BARE_ABOVE, BARE_LEGS, BARE_PARTS, BARE_MOST = 12 };

// What is known of a picture's joints, bits of `valid`: people have checked them; and they have the person face another way than they do, with
// left for right (tools/people.py, WRONG_WAY).
enum { CHECKED = 1, WRONG_WAY = 2 };

// One picture of a film. Where the joints are is as the lens has it (src/depth.h), metres; `part` is 0, or 1 and the joint that the
// place belongs to by the set's own mask, if it has one; `marked` is whether that is of the whole person.
typedef struct {
	uint32_t person, number;
	uint32_t valid, marked;
	Vec joint[TOLD];
	uint8_t visible[16];
	uint16_t mm[OUTLINE_PLACES];
	uint8_t part[OUTLINE_PLACES];
} Taken;

_Static_assert(sizeof(Taken) == 16 + 12 * TOLD + 16 + 3 * OUTLINE_PLACES, "as tools/people.py writes it");

// What the tracker made of one, or the net alone, which has how likely its likeliest side is for `off` and how far off each joint is, in
// metres, for `sure`. All joints are in the room as the stance has it: metres, x to the player's right, y up from the floor, z
// towards the sensor.
typedef struct {
	uint32_t person, number;
	uint32_t valid, marked;
	Vec told[TOLD];
	uint32_t visible;
	// Whether the player is seen, and followed; how badly the figure fits, and how big it is.
	uint32_t seen, found;
	float off, size;
	Vec joint[JOINTS];
	float sure[JOINTS];
	// How high the app has the lens, how it knows that (FloorKnown), and by how much its way up is off, radians.
	float high;
	uint32_t floor;
	float lean;
	// The player's places by the app and by the set, and those that are both's; the skin that shows, and whether the picture's edge
	// cuts them off, 1 above and 2 below.
	uint32_t places, marks, both;
	float area;
	uint32_t cut;
	uint32_t bare[BARE_PARTS];
	// How many repetitions have been counted, how many tries haven't, and for how many seconds a pose has been held.
	uint32_t count, misses;
	float held;
	// Which places the app takes for the player, a bit each, the first the lowest.
	uint8_t player[OUTLINE_PLACES / 8];
} Row;

// The room's directions as the lens has them, and how high that stands; and how big the person is against one of 1.75 m, 0 if unknown.
typedef struct {
	Vec right, up, away;
	float high;
	float size;
} Stance;

static Player player;
static PlayerView view;
static Taken taken;

static void fail(const char *what, const char *which)
{
	fprintf(stderr, "people: %s %s\n", what, which);
	exit(1);
}

static FILE *opened(const char *path, const char *how)
{
	FILE *const file = fopen(path, how);
	if (!file)
		fail("can't open", path);
	return file;
}

static void closed(FILE *file, const char *path)
{
	if (fclose(file))
		fail("can't write", path);
}

static Stance stance_of(const char *film)
{
	char path[1024];
	(void)snprintf(path, sizeof path, "%s.stance", film);
	FILE *const file = opened(path, "r");
	Stance stance;
	Vec up;
	if (fscanf(file, "%f %f %f %f %f", &up.x, &up.y, &up.z, &stance.high, &stance.size) != 5)
		fail("no stance in", path);
	(void)fclose(file);
	// As src/outline.c has them.
	stance.up = vec_unit(up, vec(0.0f, 1.0f, 0.0f));
	stance.away = vec_square(vec(0.0f, 0.0f, 1.0f), stance.up, vec(0.0f, 0.0f, 1.0f));
	stance.right = vec_cross(stance.up, stance.away);
	return stance;
}

static Vec in_room(Vec lens, Vec right, Vec up, Vec away, float high)
{
	return vec(vec_dot(lens, right), vec_dot(lens, up) + high, -vec_dot(lens, away));
}

// Where the set has the joints in the room as an outline has that.
static void told_in(const Outline *outline, Vec told[TOLD])
{
	for (uint32_t i = 0; i < TOLD; i++)
		told[i] = in_room(taken.joint[i], outline->right, outline->up, outline->away, outline->high);
}

// The next picture, taken as the app would take it. False at the film's end.
static bool take(FILE *film, const Stance *stance)
{
	static uint32_t last;
	if (fread(&taken, sizeof taken, 1, film) != 1)
		return false;
	const uint32_t passed = player.number ? taken.number - last : 1;
	last = taken.number;
	player_take(&player, taken.mm, stance->up, (float)passed / RATE, &view);
	return true;
}

static float from_bone(Vec at, Vec from, Vec to)
{
	const Vec along = vec_sub(to, from);
	const Vec off = vec_sub(at, from);
	const float share = vec_dot(off, along) / fmaxf(vec_dot(along, along), 1e-6f);
	return vec_length(vec_sub(off, vec_scale(along, fminf(fmaxf(share, 0.0f), 1.0f))));
}

static void find_bare(const Outline *outline, const Vec told[TOLD], uint32_t bare[BARE_PARTS])
{
	static const uint8_t bones[][2] = { { HEAD, NECK }, { NECK, TORSO }, { TORSO, ONE_HIP }, { TORSO, OTHER_HIP }, { ONE_HIP, OTHER_HIP },
		{ NECK, ONE_SHOULDER }, { NECK, OTHER_SHOULDER }, { ONE_SHOULDER, ONE_ELBOW }, { OTHER_SHOULDER, OTHER_ELBOW }, { ONE_ELBOW, ONE_HAND },
		{ OTHER_ELBOW, OTHER_HAND }, { ONE_HIP, ONE_KNEE }, { OTHER_HIP, OTHER_KNEE }, { ONE_KNEE, ONE_FOOT }, { OTHER_KNEE, OTHER_FOOT } };
	enum { BONES = sizeof bones / sizeof *bones, LEGS_FROM = BONES - 4 };
	const float far = 0.20f;
	const float foot = 0.08f;
	// Fingers go on beyond the hand's joint, and the crown beyond the head's.
	Vec end[TOLD];
	memcpy(end, told, sizeof end);
	const Vec none = vec(0.0f, 0.0f, 0.0f);
	end[HEAD] = vec_along(told[HEAD], vec_unit(vec_sub(told[HEAD], told[NECK]), none), 0.08f);
	for (uint32_t side = 0; side < 2; side++)
		end[ONE_HAND + side] = vec_along(told[ONE_HAND + side], vec_unit(vec_sub(told[ONE_HAND + side], told[ONE_ELBOW + side]), none), 0.10f);
	memset(bare, 0, sizeof *bare * BARE_PARTS);
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (!outline->player[place])
			continue;
		const Vec at = vec(outline->x[place], outline->y[place], outline->z[place]);
		float above = 9.0f;
		float legs = 9.0f;
		for (uint32_t i = 0; i < LEGS_FROM; i++)
			above = fminf(above, from_bone(at, end[bones[i][0]], end[bones[i][1]]));
		for (uint32_t i = LEGS_FROM; i < BONES; i++)
			legs = fminf(legs, from_bone(at, end[bones[i][0]], end[bones[i][1]]));
		for (uint32_t side = 0; side < 2; side++)
			legs = fminf(legs, vec_length(vec_sub(at, told[ONE_FOOT + side])) - foot);
		if (fminf(above, legs) > far)
			bare[above <= legs ? BARE_ABOVE : BARE_LEGS]++;
	}
}

static void count_places(Row *row)
{
	const Outline *const outline = &player.outline;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (outline->player[place]) {
			row->places++;
			row->player[place / 8] |= (uint8_t)(1u << place % 8);
		}
		row->marks += taken.part[place] != 0;
		row->both += outline->player[place] && taken.part[place];
	}
	Vec told[TOLD];
	told_in(outline, told);
	find_bare(outline, told, row->bare);
}

// What is known of a picture without a look at the player's joints.
static void start_row(const Stance *stance, Row *row)
{
	const Outline *const outline = &player.outline;
	*row = (Row){ .person = taken.person, .number = taken.number, .valid = taken.valid, .marked = taken.marked, .seen = outline->seen,
		.high = outline->high, .floor = outline->floor, .area = outline->area, .cut = outline->top_cut + 2u * outline->low_cut };
	row->lean = acosf(fminf(vec_dot(outline->up, stance->up), 1.0f));
	for (uint32_t i = 0; i < TOLD; i++) {
		row->told[i] = in_room(taken.joint[i], stance->right, stance->up, stance->away, stance->high);
		row->visible |= (uint32_t)(taken.visible[i] != 0) << i;
	}
	count_places(row);
}

// And where the joints are said to be, in the room as the app has it.
static void write_row(const Stance *stance, Row *row, const Vec joint[JOINTS], const float sure[JOINTS], FILE *rows)
{
	for (uint32_t i = 0; i < JOINTS; i++) {
		row->joint[i] = in_room(outline_to_lens(&player.outline, joint[i]), stance->right, stance->up, stance->away, stance->high);
		row->sure[i] = sure[i];
	}
	if (fwrite(row, sizeof *row, 1, rows) != 1)
		fail("can't write", "a row");
}

static void follow(const char *path, const char *to, const char *exercise)
{
	const Stance stance = stance_of(path);
	FILE *const film = opened(path, "rb");
	FILE *const rows = opened(to, "wb");
	player_start(&player);
	if (exercise) {
		const PlayerTask task = { .move = move_find(exercise), .side = LEFT, .turn = 1, .counting = true };
		if (task.move == MOVE_NONE)
			fail("there is no exercise", exercise);
		player_set(&player, &task);
	}
	while (take(film, &stance)) {
		const Body *const body = &player.follower.body;
		Row row;
		start_row(&stance, &row);
		row.found = body->found;
		row.off = body->off;
		row.size = body->size;
		row.count = view.count;
		row.misses = view.misses;
		row.held = view.held;
		write_row(&stance, &row, body->joint, body->seen, rows);
	}
	(void)fclose(film);
	closed(rows, to);
}

#ifndef FOLLOW_ONLY
// What a film's labels say, before its pictures are looked at.
typedef struct {
	// In the lens's own directions, as in the film.
	Vec joint[TOLD];
	// Checked, and the right way round; and the wrong way round, checked or not.
	bool checked, wrong;
	// Which way they face (glance_facing), and how far that way each knee is from the line between hip and ankle: knees bend forward.
	float turned;
	float before[2];
	// Goes up by one where they would have turned by more than JUMP between two pictures.
	uint32_t run;
} Label;

enum { FILM_MOST = 4096 };
static Label label[FILM_MOST];
static uint32_t labels;

static const float JUMP = 0.7f;

// The set's joints in their own places, as those of ours that they are. What it calls the right is at the picture's left, and the
// picture is a looking-glass's, which tools/people.py turns round: of somebody who faces the sensor that is at lesser x, our left. Its
// torso is nothing but the middle between neck and hips, which isn't our waist: that isn't known, nor are the toes, nor what the set
// calls hidden: there it only supposes, and often beside the body.
static void tell(const Vec told[TOLD], Vec joint[JOINTS], bool known[JOINTS])
{
	static const struct {
		uint8_t ours, theirs;
	} singles[] = { { JOINT_HEAD, HEAD }, { JOINT_CHEST, NECK } },
		pairs[] = { { JOINT_SHOULDER, ONE_SHOULDER }, { JOINT_ELBOW, ONE_ELBOW }, { JOINT_HAND, ONE_HAND }, { JOINT_HIP, ONE_HIP },
			{ JOINT_KNEE, ONE_KNEE }, { JOINT_ANKLE, ONE_FOOT } };
	memset(known, 0, sizeof *known * JOINTS);
	memset(joint, 0, sizeof *joint * JOINTS);
	for (uint32_t i = 0; i < sizeof singles / sizeof *singles; i++) {
		joint[singles[i].ours] = told[singles[i].theirs];
		known[singles[i].ours] = taken.visible[singles[i].theirs];
	}
	for (uint32_t i = 0; i < sizeof pairs / sizeof *pairs; i++) {
		for (uint32_t side = LEFT; side <= RIGHT; side++) {
			joint[pairs[i].ours + side] = told[pairs[i].theirs + side];
			known[pairs[i].ours + side] = taken.visible[pairs[i].theirs + side];
		}
	}
	joint[JOINT_HIPS] = vec_mix(told[ONE_HIP], told[OTHER_HIP], 0.5f);
	known[JOINT_HIPS] = taken.visible[ONE_HIP] && taken.visible[OTHER_HIP];
}

static void read_labels(const char *path, const Stance *stance)
{
	FILE *const film = opened(path, "rb");
	for (labels = 0; fread(&taken, sizeof taken, 1, film) == 1; labels++) {
		if (labels == FILM_MOST)
			fail("too long a film:", path);
		Label *const one = &label[labels];
		Vec told[TOLD];
		for (uint32_t i = 0; i < TOLD; i++)
			told[i] = in_room(taken.joint[i], stance->right, stance->up, stance->away, stance->high);
		Vec joint[JOINTS];
		bool known[JOINTS];
		tell(told, joint, known);
		const bool faces = glance_facing(joint, &one->turned);
		memcpy(one->joint, taken.joint, sizeof one->joint);
		one->checked = taken.valid == CHECKED;
		one->wrong = taken.valid & WRONG_WAY;
		const Label *const last = labels ? one - 1 : one;
		one->run = last->run + (!faces || fabsf(remainderf(one->turned - last->turned, 6.2831853f)) > JUMP);
		const Vec ahead = vec(sinf(one->turned), 0.0f, cosf(one->turned));
		for (uint32_t side = 0; side < 2; side++) {
			const Vec hip = joint[JOINT_HIP + side];
			const Vec along = vec_unit(vec_sub(joint[JOINT_ANKLE + side], hip), vec(0.0f, -1.0f, 0.0f));
			const Vec off = vec_sub(joint[JOINT_KNEE + side], hip);
			one->before[side] = vec_dot(vec_sub(off, vec_scale(along, vec_dot(off, along))), ahead);
		}
	}
	(void)fclose(film);
}

// Whether they face the way that the labels of an unchecked picture say. Where the labels have somebody the wrong way round, knees bend
// backwards; and where they run on from a picture that people have checked, and to another, without a jump, they are right.
static bool believed(uint32_t at)
{
	enum { JOINED = 30, VOTERS = 15, VOTES_LEAST = 5, VOTES_SHARE = 9 };
	const float bent = 0.06f;
	const Label *const one = &label[at];
	if (one->checked || one->wrong || one->before[0] < -bent || one->before[1] < -bent)
		return false;
	bool since = false;
	bool until = false;
	uint32_t forward = 0;
	uint32_t backward = 0;
	for (uint32_t i = at < JOINED ? 0 : at - JOINED; i < labels && i <= at + JOINED; i++) {
		const Label *const other = &label[i];
		if (other->run != one->run)
			continue;
		since = since || (i < at && other->checked);
		until = until || (i > at && other->checked);
		for (uint32_t side = 0; side < 2 && i + VOTERS >= at && i <= at + VOTERS; side++) {
			forward += other->before[side] > bent;
			backward += other->before[side] < -bent;
		}
	}
	return (since && until && backward <= forward) || (forward >= VOTES_LEAST && forward >= VOTES_SHARE * backward);
}

// Has the picture's joints be those of half a picture later: the set's are so late, held against a net that sees each picture by itself.
static void put_later(uint32_t at)
{
	const float leap = 0.40f;
	const Label *const one = &label[at];
	const Label *const next = one + 1;
	if (at + 1 == labels || next->checked != one->checked || next->run != one->run)
		return;
	for (uint32_t i = 0; i < TOLD; i++) {
		if (vec_length(vec_sub(next->joint[i], one->joint[i])) < leap)
			taken.joint[i] = vec_mix(one->joint[i], next->joint[i], 0.5f);
	}
}

// How many of the joints are where the player's places are, or hardly beside them.
static uint32_t joints_on(const Outline *outline, const Vec told[TOLD])
{
	enum { BESIDE = 3 };
	uint32_t on = 0;
	for (uint32_t i = 0; i < TOLD; i++) {
		float column;
		float row;
		float far;
		if (!outline_seen_at(outline, told[i], &column, &row, &far))
			continue;
		bool here = false;
		for (int32_t y = (int32_t)row - BESIDE; y <= (int32_t)row + BESIDE; y++) {
			for (int32_t x = (int32_t)column - BESIDE; x <= (int32_t)column + BESIDE; x++)
				here = here || (x >= 0 && y >= 0 && x < DEPTH_COLUMNS && y < DEPTH_ROWS && outline->player[y * DEPTH_COLUMNS + x]);
		}
		on += here;
	}
	return on;
}

static void glance(const char *path, const char *to, const char *truly_to)
{
	static GlanceView look;
	static Glance said;
	const Stance stance = stance_of(path);
	FILE *const film = opened(path, "rb");
	FILE *const rows = opened(to, "wb");
	FILE *const truly = opened(truly_to, "wb");
	const char *const wrong = glance_open();
	if (wrong)
		fail("the net:", wrong);
	player_start(&player);
	while (take(film, &stance)) {
		Row row;
		start_row(&stance, &row);
		Vec joint[JOINTS] = { 0 };
		float off[JOINTS] = { 0 };
		row.found = player.outline.seen && glance_look(&player.outline, &look);
		if (!row.found) {
			write_row(&stance, &row, joint, off, rows);
			write_row(&stance, &row, joint, off, truly);
			continue;
		}
		glance_think(&look, &said);
		row.size = said.size;
		uint32_t likeliest = 0;
		for (uint32_t i = 1; i < GLANCE_TURNS; i++) {
			if (said.turn[i] > said.turn[likeliest])
				likeliest = i;
		}
		row.off = said.turn[likeliest];
		glance_joints(&said, (float)likeliest * 6.2831853f / GLANCE_TURNS, joint, off);
		write_row(&stance, &row, joint, off, rows);
		Vec told[TOLD];
		bool known[JOINTS];
		float turned = 0.0f;
		told_in(&player.outline, told);
		tell(told, joint, known);
		(void)glance_facing(joint, &turned);
		glance_joints(&said, turned, joint, off);
		write_row(&stance, &row, joint, off, truly);
	}
	(void)fclose(film);
	closed(rows, to);
	closed(truly, truly_to);
}

// Whether the net takes it for possible that they face so. It isn't asked about what people have checked; but where it says something else
// of the other pictures, that is nearly always the set's figure, which has lost somebody who turns.
static bool likely(const GlanceView *look, float turned)
{
	const float near = 1.05f;
	const float least = 0.2f;
	static Glance said;
	float sum = 0.0f;
	glance_think(look, &said);
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		if (fabsf(remainderf((float)i * 6.2831853f / GLANCE_TURNS - turned, 6.2831853f)) < near)
			sum += said.turn[i];
	}
	return sum > least;
}

// Whether one leg goes over to the other's side, though both thighs hang down. People do so now and then; the set's figure does it where
// they stand with their legs close together, and wrongly.
static bool crossed(const Vec joint[JOINTS], float turned)
{
	const float hangs = 0.25f;
	const float over = 0.03f;
	const Vec right = vec(cosf(turned), 0.0f, -sinf(turned));
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		if (joint[JOINT_HIP + side].y - joint[JOINT_KNEE + side].y < hangs)
			return false;
	}
	return vec_dot(vec_sub(joint[JOINT_KNEE + RIGHT], joint[JOINT_KNEE + LEFT]), right) < -over ||
		vec_dot(vec_sub(joint[JOINT_ANKLE + RIGHT], joint[JOINT_ANKLE + LEFT]), right) < -over;
}

// One sample, if that is the person whose joints are known. Returns whether it is.
static bool write_sample(const Outline *outline, const Stance *stance, FILE *samples)
{
	// So many of the joints must lie on whoever is seen.
	enum { ON_LEAST = 10 };
	static GlanceView look;
	static Sample sample;
	Vec told[TOLD];
	told_in(outline, told);
	if (!glance_look(outline, &look) || joints_on(outline, told) < ON_LEAST)
		return false;
	uint32_t bare[BARE_PARTS];
	find_bare(outline, told, bare);
	Vec joint[JOINTS];
	bool known[JOINTS];
	float turned = 0.0f;
	tell(told, joint, known);
	const bool faces = glance_facing(joint, &turned);
	const bool checked = taken.valid == CHECKED;
	const bool legs = bare[BARE_LEGS] <= BARE_MOST && !crossed(joint, turned);
	const bool arms = bare[BARE_ABOVE] <= BARE_MOST && checked;
	if (!checked && (!legs || !likely(&look, turned)))
		return false;
	for (uint32_t side = 0; side < 2; side++) {
		known[JOINT_ELBOW + side] = known[JOINT_ELBOW + side] && arms;
		known[JOINT_HAND + side] = known[JOINT_HAND + side] && arms;
		known[JOINT_KNEE + side] = known[JOINT_KNEE + side] && legs;
		known[JOINT_ANKLE + side] = known[JOINT_ANKLE + side] && legs;
	}
	sample_look(&look, &sample);
	sample_tell(&look, joint, known, &sample);
	// Which way they face is right even where a shoulder is hidden.
	sample.turned = turned;
	sample.turned_known = faces ? 1.0f : 0.0f;
	sample.size = stance->size;
	sample.source = SAMPLE_REAL;
	sample.who = taken.person;
	sample.what = !checked;
	if (fwrite(&sample, sizeof sample, 1, samples) != 1)
		fail("can't write", "a sample");
	return true;
}

static void make_samples(const char *path, const char *to, const char *more_to)
{
	static Outline given;
	static bool theirs[OUTLINE_PLACES];
	const Stance stance = stance_of(path);
	read_labels(path, &stance);
	FILE *const film = opened(path, "rb");
	FILE *const samples = opened(to, "wb");
	FILE *const more = opened(more_to, "wb");
	uint32_t valid = 0;
	uint32_t by_app = 0;
	uint32_t marked = 0;
	uint32_t by_set = 0;
	uint32_t others = 0;
	player_start(&player);
	for (uint32_t at = 0; take(film, &stance); at++) {
		put_later(at);
		if (taken.valid != CHECKED) {
			// There are enough from before.
			const bool wanted = fabsf(label[at].turned) > 0.785f || at % 3 == 0;
			others += wanted && player.outline.seen && believed(at) && write_sample(&player.outline, &stance, more);
			continue;
		}
		valid++;
		by_app += player.outline.seen && write_sample(&player.outline, &stance, samples);
		if (!taken.marked)
			continue;
		marked++;
		for (uint32_t place = 0; place < OUTLINE_PLACES; place++)
			theirs[place] = taken.part[place] != 0;
		outline_given(&given, taken.mm, stance.up, stance.high, FLOOR_SEEN, theirs);
		by_set += write_sample(&given, &stance, samples);
	}
	(void)fclose(film);
	closed(samples, to);
	closed(more, more_to);
	printf("%s: %u pictures whose joints are checked, %u samples with the app's outline; %u with a mask, %u samples with that; %u of the other %u\n",
		path, (unsigned)valid, (unsigned)by_app, (unsigned)marked, (unsigned)by_set, (unsigned)others, (unsigned)(labels - valid));
}
#endif

int main(int argc, char **argv)
{
	if ((argc == 4 || argc == 5) && !strcmp(argv[1], "follow"))
		follow(argv[2], argv[3], argc == 5 ? argv[4] : NULL);
#ifndef FOLLOW_ONLY
	else if (argc == 5 && !strcmp(argv[1], "glance"))
		glance(argv[2], argv[3], argv[4]);
	else if (argc == 5 && !strcmp(argv[1], "samples"))
		make_samples(argv[2], argv[3], argv[4]);
#endif
	else
		fail("follow <film> <rows> [<exercise>], glance <film> <rows> <more rows>, or samples <film> <samples> <more>", "");
	return 0;
}
