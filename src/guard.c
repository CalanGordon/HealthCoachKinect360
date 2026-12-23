#include "guard.h"

#include <string.h>

#include "put.h"

// Titles load at 0x82000000 (xsdk:src/xsdk.ld); the kernel and XAM are below it.
static const uint32_t IMAGE_FIRST = 0x82000000u;
static const uint32_t IMAGE_END = 0x8C000000u;
// "HCC1" and "HCT1".
static const uint32_t CARRY_MAGIC = 0x48434331u;
static const uint32_t TRIAL_MAGIC = 0x48435431u;

static const char *const stage_names[GUARD_STAGES] = {
	[GUARD_STARTING] = "starting up",
	[GUARD_INPUT] = "reading the controllers",
	[GUARD_THINK] = "working out the screen",
	[GUARD_PRESENT] = "waiting for the display",
	[GUARD_DRAW] = "drawing",
	[GUARD_CHECK] = "reading a frame back",
	[GUARD_PRESENT_END] = "handing the frame over",
	[GUARD_LEAVING] = "ending",
	[GUARD_ENDED] = "ended",
};

const char *guard_stage_name(GuardStage stage)
{
	return (uint32_t)stage < GUARD_STAGES ? stage_names[stage] : "somewhere unknown";
}

GuardVerdict guard_judge(GuardStage stage, double stood_seconds, bool guide_open, bool said)
{
	if (stage == GUARD_ENDED || (uint32_t)stage >= GUARD_STAGES)
		return GUARD_WAIT;
	double say = GUARD_SAY_SECONDS;
	double act = GUARD_RESTART_SECONDS;
	GuardVerdict then = GUARD_RESTART;
	if (stage == GUARD_STARTING) {
		say = GUARD_START_SAY_SECONDS;
		then = GUARD_WAIT;
	} else if (stage == GUARD_LEAVING) {
		say = GUARD_LEAVE_SAY_SECONDS;
		act = GUARD_LEAVE_END_SECONDS;
		then = GUARD_END;
	}
	if (then != GUARD_WAIT && stood_seconds >= act && !guide_open)
		return then;
	return stood_seconds >= say && !said ? GUARD_SAY : GUARD_WAIT;
}

bool guard_fault_fatal(uint32_t code, uint32_t at)
{
	// An error (the code's top two bits), or a store or load the CPU can't make where it was asked to.
	const bool error = code >> 30 == 3 || code == 0x80000002u;
	return error && at >= IMAGE_FIRST && at < IMAGE_END;
}

const char *guard_fault_name(uint32_t code)
{
	switch (code) {
	case 0xC0000005u:
		return "memory that isn't there";
	case 0x80000002u:
		return "a number at an address it can't be at";
	case 0xC000001Du:
		return "no instruction";
	case 0xC0000096u:
		return "an instruction a title may not run";
	case 0xC00000FDu:
		return "the stack ran out";
	default:
		return "a fault";
	}
}

uint32_t guard_restarts_next(uint32_t before, double ran_seconds)
{
	return ran_seconds >= GUARD_LASTING_SECONDS ? 1 : before + 1;
}

bool guard_settled(double ran_seconds, uint32_t frames)
{
	return ran_seconds >= GUARD_SETTLED_SECONDS && frames >= GUARD_SETTLED_FRAMES;
}

bool guard_give_up(uint32_t starts, bool have_previous)
{
	return have_previous && starts > 2;
}

// FNV-1a over the bytes of a record before its sum.
static uint32_t sum_of(const void *record, size_t bytes)
{
	const uint8_t *const at = record;
	uint32_t sum = 2166136261u;
	for (size_t i = 0; i < bytes; i++)
		sum = (sum ^ at[i]) * 16777619u;
	return sum;
}

void guard_carry_seal(GuardCarry *carry)
{
	carry->magic = CARRY_MAGIC;
	carry->bytes = sizeof *carry;
	carry->reason[GUARD_REASON_MAX - 1] = 0;
	carry->build[GUARD_BUILD_MAX - 1] = 0;
	if (carry->caller_count > GUARD_CALLERS_MAX)
		carry->caller_count = GUARD_CALLERS_MAX;
	if (carry->resume_bytes > GUARD_RESUME_MAX)
		carry->resume_bytes = 0;
	carry->sum = sum_of(carry, offsetof(GuardCarry, sum));
}

bool guard_carry_read(GuardCarry *carry, const void *bytes, size_t size_bytes)
{
	if (size_bytes < sizeof *carry)
		return false;
	memcpy(carry, bytes, sizeof *carry);
	return carry->magic == CARRY_MAGIC && carry->bytes == sizeof *carry &&
		carry->sum == sum_of(carry, offsetof(GuardCarry, sum)) && carry->caller_count <= GUARD_CALLERS_MAX &&
		carry->resume_bytes <= GUARD_RESUME_MAX && carry->kind > CARRY_NONE && carry->kind < CARRY_KINDS;
}

void guard_trial_seal(GuardTrial *trial)
{
	trial->magic = TRIAL_MAGIC;
	trial->bytes = sizeof *trial;
	trial->build[GUARD_BUILD_MAX - 1] = 0;
	trial->sum = sum_of(trial, offsetof(GuardTrial, sum));
}

bool guard_trial_read(GuardTrial *trial, const void *bytes, size_t size_bytes)
{
	if (size_bytes < sizeof *trial)
		return false;
	memcpy(trial, bytes, sizeof *trial);
	return trial->magic == TRIAL_MAGIC && trial->bytes == sizeof *trial &&
		trial->sum == sum_of(trial, offsetof(GuardTrial, sum));
}

size_t guard_carry_describe(char *line, size_t line_bytes, const GuardCarry *carry)
{
	static const char *const how[CARRY_KINDS] = {
		[CARRY_NONE] = "nothing",
		[CARRY_STOPPED] = "the guard started this run after one that stopped",
		[CARRY_ASKED] = "started again over the live link",
		[CARRY_UPDATE] = "a new build's first run, sent over the live link",
		[CARRY_ROLLED_BACK] = "the build from before is back, as the new one stopped before it had settled",
	};
	return put(line, line_bytes, "%s: %s; that was build %s, which had run %u s, its drawing thread %s, %u MB free and "
		"%u at the least; restarts in a row: %u", how[carry->kind], carry->reason, carry->build,
		(unsigned)carry->ran_seconds, guard_stage_name((GuardStage)carry->stage), (unsigned)carry->free_mb,
		(unsigned)carry->lowest_mb, (unsigned)carry->restarts);
}

size_t guard_carry_callers(char *line, size_t line_bytes, const GuardCarry *carry)
{
	size_t used = put(line, line_bytes, "%s", "");
	for (uint32_t i = 0; i < carry->caller_count && i < GUARD_CALLERS_MAX; i++)
		used = put_more(line, line_bytes, used, "%s%08X", i == 0 ? "called from " : " ", (unsigned)carry->callers[i]);
	return used;
}
