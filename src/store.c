#include "store.h"

#include <stdio.h>
#include <string.h>

#include "put.h"

static const char FIRST_LINE[] = "Health Coach 1";
static const char *const feel_names[FEELS] = { "none", "easy", "good", "hard" };

void store_reset(Store *store)
{
	memset(store, 0, sizeof *store);
	store->music = 2;
	store->sounds = 2;
	store->rumble = true;
	store->view = true;
}

// Room for one more at the end: the oldest goes when there is none.
void store_add_done(Store *store, const Done *done)
{
	if (store->done_count == STORE_DONE_MAX) {
		memmove(&store->done[0], &store->done[1], (STORE_DONE_MAX - 1) * sizeof store->done[0]);
		store->done_count--;
	}
	store->done[store->done_count++] = *done;
}

void store_add_pulse(Store *store, const Pulse *pulse)
{
	if (store->pulse_count == STORE_PULSES_MAX) {
		memmove(&store->pulses[0], &store->pulses[1], (STORE_PULSES_MAX - 1) * sizeof store->pulses[0]);
		store->pulse_count--;
	}
	store->pulses[store->pulse_count++] = *pulse;
}

// Howard Hinnant's days_from_civil and civil_from_days (public domain): a year runs from March, so that February's
// odd day comes last.
int32_t day_of(int year, int month, int day)
{
	year -= month <= 2;
	const int era = (year >= 0 ? year : year - 399) / 400;
	const int of_era = year - era * 400;
	const int of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
	return era * 146097 + of_era * 365 + of_era / 4 - of_era / 100 + of_year - 719468;
}

void day_date(int32_t day, int *year, int *month, int *date)
{
	const int32_t shifted = day + 719468;
	const int32_t era = (shifted >= 0 ? shifted : shifted - 146096) / 146097;
	const int32_t of_era = shifted - era * 146097;
	const int32_t years = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146096) / 365;
	const int32_t of_year = of_era - (365 * years + years / 4 - years / 100);
	const int32_t from_march = (5 * of_year + 2) / 153;
	*date = of_year - (153 * from_march + 2) / 5 + 1;
	*month = from_march < 10 ? from_march + 3 : from_march - 9;
	*year = years + era * 400 + (*month <= 2);
}

uint32_t day_weekday(int32_t day)
{
	// 1 January 1970 was a Thursday.
	return (uint32_t)((day % 7 + 7 + 3) % 7);
}

static size_t write_when(char *text, size_t bytes, size_t used, const char *what, When when)
{
	int year;
	int month;
	int date;
	day_date(when.day, &year, &month, &date);
	return put_more(text, bytes, used, "%s %04d-%02d-%02d %02u:%02u", what, year, month, date,
		(unsigned)(when.minute / 60), (unsigned)(when.minute % 60));
}

size_t store_write(const Store *store, char *text, size_t bytes)
{
	// The camera and its view have a line each, which builds from before them pass over.
	size_t used = put(text, bytes, "%s\nset music %u sounds %u rumble %u\nset camera %u\nset view %u\n", FIRST_LINE,
		(unsigned)store->music, (unsigned)store->sounds, store->rumble ? 1u : 0u, store->camera ? 1u : 0u, store->view ? 1u : 0u);
	for (int i = WORKOUT_NONE + 1; i < WORKOUTS; i++) {
		if (store->level[i] != 0)
			used = put_more(text, bytes, used, "level %s %d\n", workout_key((WorkoutId)i), store->level[i]);
	}
	for (uint32_t i = 0; i < store->done_count; i++) {
		const Done *const done = &store->done[i];
		used = write_when(text, bytes, used, "done", done->when);
		used = put_more(text, bytes, used, " %s level %d seconds %u moves %u %s %s\n", workout_key(done->workout),
			done->level, (unsigned)done->seconds, (unsigned)done->moves, done->whole ? "whole" : "part",
			feel_names[done->feel]);
	}
	for (uint32_t i = 0; i < store->pulse_count; i++) {
		used = write_when(text, bytes, used, "pulse", store->pulses[i].when);
		used = put_more(text, bytes, used, " %u %s\n", (unsigned)store->pulses[i].bpm,
			store->pulses[i].after ? "after" : "rest");
	}
	return used;
}

static bool sane_when(int year, int month, int date, unsigned hour, unsigned minute, When *when)
{
	if (year < 1990 || year > 2200 || month < 1 || month > 12 || date < 1 || date > 31 || hour > 23 || minute > 59)
		return false;
	when->day = day_of(year, month, date);
	when->minute = hour * 60 + minute;
	return true;
}

static void parse_done(Store *store, const char *line)
{
	int year;
	int month;
	int date;
	unsigned hour;
	unsigned minute;
	char key[24];
	char whole[8];
	char feel[8];
	Done done = { .feel = FEEL_NONE };
	unsigned seconds;
	unsigned moves;
	if (sscanf(line, "done %d-%d-%d %u:%u %23s level %d seconds %u moves %u %7s %7s", &year, &month, &date, &hour, &minute,
			key, &done.level, &seconds, &moves, whole, feel) != 11 ||
		!sane_when(year, month, date, hour, minute, &done.when) || seconds > 24 * 3600 || moves > 1000)
		return;
	done.workout = workout_find(key);
	done.seconds = seconds;
	done.moves = moves;
	done.whole = strcmp(whole, "whole") == 0;
	for (int i = 0; i < FEELS; i++) {
		if (strcmp(feel, feel_names[i]) == 0)
			done.feel = (Feel)i;
	}
	if (done.workout != WORKOUT_NONE)
		store_add_done(store, &done);
}

static void parse_line(Store *store, const char *line)
{
	unsigned first;
	unsigned second;
	unsigned third;
	char key[24];
	char kind[8];
	int year;
	int month;
	int date;
	int level;
	if (sscanf(line, "set music %u sounds %u rumble %u", &first, &second, &third) == 3) {
		store->music = first <= 3 ? first : 3;
		store->sounds = second <= 3 ? second : 3;
		store->rumble = third != 0;
	} else if (sscanf(line, "set camera %u", &first) == 1) {
		store->camera = first != 0;
	} else if (sscanf(line, "set view %u", &first) == 1) {
		store->view = first != 0;
	} else if (sscanf(line, "level %23s %d", key, &level) == 2) {
		const WorkoutId id = workout_find(key);
		if (id != WORKOUT_NONE && level >= LEVEL_LOWEST && level <= LEVEL_HIGHEST)
			store->level[id] = level;
	} else if (sscanf(line, "pulse %d-%d-%d %u:%u %u %7s", &year, &month, &date, &first, &second, &third, kind) == 7) {
		Pulse pulse = { .bpm = third, .after = strcmp(kind, "after") == 0 };
		if (sane_when(year, month, date, first, second, &pulse.when) && third >= 30 && third <= 240)
			store_add_pulse(store, &pulse);
	} else {
		parse_done(store, line);
	}
}

bool store_parse(Store *store, const char *text)
{
	store_reset(store);
	const size_t first = sizeof FIRST_LINE - 1;
	if (strncmp(text, FIRST_LINE, first) != 0 || (text[first] != '\n' && text[first] != '\r' && text[first] != 0))
		return false;
	while (*text) {
		char line[160];
		size_t length = 0;
		while (*text && *text != '\n') {
			if (length + 1 < sizeof line)
				line[length++] = *text;
			text++;
		}
		line[length] = 0;
		if (*text)
			text++;
		parse_line(store, line);
	}
	return true;
}

uint32_t store_seconds_on(const Store *store, int32_t day)
{
	uint32_t seconds = 0;
	for (uint32_t i = store->done_count; i-- > 0;) {
		if (store->done[i].when.day == day)
			seconds += store->done[i].seconds;
	}
	return seconds;
}

uint32_t store_streak(const Store *store, int32_t today)
{
	uint32_t days = 0;
	int32_t day = store_seconds_on(store, today) > 0 ? today : today - 1;
	while (store_seconds_on(store, day) > 0) {
		days++;
		day--;
	}
	return days;
}

uint32_t store_longest_streak(const Store *store)
{
	uint32_t longest = 0;
	for (uint32_t i = 0; i < store->done_count; i++) {
		// Only where a streak ends.
		if (store_seconds_on(store, store->done[i].when.day + 1) > 0)
			continue;
		const uint32_t days = store_streak(store, store->done[i].when.day);
		longest = days > longest ? days : longest;
	}
	return longest;
}

const Pulse *store_resting_pulse(const Store *store)
{
	for (uint32_t i = store->pulse_count; i-- > 0;) {
		if (!store->pulses[i].after)
			return &store->pulses[i];
	}
	return NULL;
}

int level_after(int level, Feel feel, bool whole)
{
	if (feel == FEEL_EASY && whole)
		level++;
	else if (feel == FEEL_HARD)
		level--;
	return level < LEVEL_LOWEST ? LEVEL_LOWEST : level > LEVEL_HIGHEST ? LEVEL_HIGHEST : level;
}

// Days since a workout was last done, or a lot.
static int32_t days_since(const Store *store, WorkoutId workout, int32_t today)
{
	for (uint32_t i = store->done_count; i-- > 0;) {
		if (store->done[i].workout == workout && store->done[i].when.day <= today)
			return today - store->done[i].when.day;
	}
	return 9999;
}

// The most any workout of that day asked.
static uint32_t effort_on(const Store *store, int32_t day)
{
	uint32_t most = 0;
	for (uint32_t i = 0; i < store->done_count; i++) {
		const uint32_t effort = workout_get(store->done[i].workout)->effort;
		if (store->done[i].when.day == day && effort > most)
			most = effort;
	}
	return most;
}

static void advise(Advice *advice, WorkoutId workout, const char *why)
{
	advice->workout = workout;
	(void)put(advice->why, sizeof advice->why, "%s", why);
}

void advice_for(const Store *store, When now, Advice *advice)
{
	const uint32_t hour = now.minute / 60;
	const bool late = hour >= 21 || hour < 4;
	const bool any = store->done_count > 0;
	const bool today = store_seconds_on(store, now.day) > 0;
	int32_t away = 9999;
	for (uint32_t i = 0; i < store->done_count; i++) {
		if (store->done[i].when.day <= now.day && now.day - store->done[i].when.day < away)
			away = now.day - store->done[i].when.day;
	}
	if (!any) {
		advise(advice, WORKOUT_WAKE_UP, "Your first one. Start soft and see how it feels.");
	} else if (today && effort_on(store, now.day) >= 2 && days_since(store, WORKOUT_STRETCH, now.day) > 0) {
		advise(advice, WORKOUT_STRETCH, "You've worked hard today. Stretch it out.");
	} else if (late) {
		advise(advice, days_since(store, WORKOUT_STRETCH, now.day) > 0 ? WORKOUT_STRETCH : WORKOUT_BREATHE,
			"It's late, so something quiet before bed.");
	} else if (today) {
		advise(advice, days_since(store, WORKOUT_BREATHE, now.day) > 0 ? WORKOUT_BREATHE : WORKOUT_BREAK,
			"Today is done already. This one is a bonus.");
	} else if (away >= 5) {
		advise(advice, WORKOUT_GENTLE, "Good to see you again. We'll ease back in.");
	} else if (effort_on(store, now.day - 1) >= 3) {
		advise(advice, days_since(store, WORKOUT_CORE, now.day) >= 3 ? WORKOUT_CORE : WORKOUT_GENTLE,
			"Yesterday was a hard one, so easier legs today.");
	} else {
		// Whichever of the main ones has waited longest.
		static const WorkoutId main_ones[] = { WORKOUT_FULL_BODY, WORKOUT_CARDIO, WORKOUT_CORE };
		WorkoutId pick = main_ones[0];
		int32_t longest = -1;
		for (uint32_t i = 0; i < sizeof main_ones / sizeof main_ones[0]; i++) {
			const int32_t since = days_since(store, main_ones[i], now.day);
			if (since > longest) {
				longest = since;
				pick = main_ones[i];
			}
		}
		advice->workout = pick;
		if (longest > 60)
			(void)put(advice->why, sizeof advice->why, "You haven't tried this one yet. Today's a good day.");
		else if (longest > 1)
			(void)put(advice->why, sizeof advice->why, "You last did this %d days ago.", (int)longest);
		else
			(void)put(advice->why, sizeof advice->why, "You did well yesterday. Again?");
	}
}
