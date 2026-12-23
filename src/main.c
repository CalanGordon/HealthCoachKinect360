// Kinect probe: the first step of finding out how an xsdk app can reach the Kinect sensor. xsdk has no call for it
// (xsdk:docs/PARITY.md, "Input"), so this asks the console's own system software, in three steps:
//
//   1. copies every system module as it is loaded (the kernel and XAM among them) to game:\dump, with each module's
//      .xex header, so how XAM asks the kernel's camera driver for frames can be read on the Mac (mac/pull.sh);
//   2. writes the address of every export of the kernel and XAM to game:\dump\exports.txt;
//   3. calls the few Kinect functions of XAM whose arguments Xenia Canary's notes give, twice a second, and logs
//      what they say while the sensor is unplugged and plugged back in.
//
// The copies are the console's own code: they stay on the console and the Mac, and never go into the repository.
// Nothing here is from Microsoft's SDK: the calls' shapes are from xenia-canary:src/xenia/kernel/xam/xam_nui.cc and
// src/xenia/kernel/nui.h (branch canary_experimental, read 2026-12-23), the ordinals from xenia's xam_table.inc and
// xboxkrnl_table.inc. Based on xsdk's samples/template (MIT licence, copyright (c) 2026 Mena; LICENSES/xsdk-MIT.txt).

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"
#include "xsdk/text.h"
#include "xsdk/texture.h"
#include "xsdk/xam.h"

enum {
	SPLASH_MS = 1500,
	BUFFERS = 2,
	SWAP_INTERVAL = 1,
	// The Guide's first opening held a frame up 2.7 s (xsdk:docs/HARDWARE.md, "The Guide, milestone 37").
	BEGIN_TIMEOUT_MS = 5000,
	FENCE_TIMEOUT_MS = 1000,
	MAX_WIDTH = 1280,
	CONTROLLERS = 4,
	EXIT_BUTTONS = INPUT_GAMEPAD_B | INPUT_GAMEPAD_BACK,
	TEXT_BYTES = 96,
	SCREEN_LINES = 9,
	PAGE_BYTES = 4096,
	// Copied a frame, so the screen keeps showing where the copy is.
	CHUNK_BYTES = 64 * PAGE_BYTES,
	MODULES_MAX = 48,
	MODULE_HOPS_MAX = 96,
	// FATX names hold 42 characters; ".bin" and ".hdr" follow this.
	NAME_BYTES = 32,
	XEX_HEADER_WORDS = 6,
	ORDINALS_A_FRAME = 512,
	POLL_EVERY_FRAMES = 30,
	TILT_LOG_EVERY_POLLS = 20,
	ANGLE_LOGS_MAX = 100,
	SCRATCH_BYTES = 256,
	STATUS_WORDS = 6,
	// X_NUI_TILT_STATUS (xenia-canary:src/xenia/kernel/nui.h): its size, then where its gravity vector and flags lie.
	TILT_BYTES = 0x50,
	TILT_WORDS = TILT_BYTES / 4,
	TILT_GRAVITY_WORD = 8,
	TILT_FLAGS_WORD = 11,
	CALIBRATION_WORDS = 12,
	SKIPS_MAX = 16,
	SKIP_BYTES = 48,
	MESSAGES_LOGGED_MAX = 200,
	// Xenia's highest version (xenia:src/xenia/kernel/xam/xam_notify.cc:21-28).
	NOTIFY_MAX_VERSION = 10,
	MB = 1 << 20,
};

// Values past INT_MAX stay out of the enum (xsdk:docs/PITFALLS.md, "Colours in an enum").
static const uint32_t BACKGROUND_ARGB = 0xFF102040;
static const uint32_t TITLE_ARGB = 0xFFFFFFFF;
static const uint32_t TEXT_ARGB = 0xFFE0E8F0;
static const uint32_t DIM_ARGB = 0xFFA0B4C8;
// Where the kernel loads modules: itself at 0x80040000, XAM in 0x81000000, system DLLs in 0x90000000.
static const uint32_t MODULE_FLOOR = 0x80000000;
static const uint32_t MODULE_CEILING = 0xA0000000;
static const uint32_t MODULE_BYTES_MAX = 64u << 20;
static const uint32_t COPY_BYTES_MAX = 160u << 20;
static const uint32_t XEX2 = 0x58455832;
// "XtSs", which XamNuiCameraTiltGetStatus wants in its buffer's second word.
static const uint32_t TILT_SIGNATURE = 0x58745373;
static const uint8_t SENTINEL = 0xA5;
static const uint64_t NOTIFY_ALL_AREAS = UINT64_MAX;

static const char TITLE[] = "Kinect probe";
static const char DUMP_FOLDER[] = "dump";
static const char EXPORTS_PATH[] = "dump/exports.txt";
// The calls a run was in when it stopped, one a line: the next run leaves them out, so one launch after a freeze
// gets everything else without a new build.
static const char SKIP_PATH[] = "probe_skip.txt";

typedef struct {
	uint32_t width;
	uint32_t height;
	uint32_t title_scale;
	uint32_t line_scale;
	int32_t margin_x;
	int32_t title_y;
	int32_t lines_y;
	int32_t line_step;
} Layout;

typedef enum { STEP_COPY, STEP_EXPORTS, STEP_SENSOR } Step;

typedef struct {
	uint32_t entry;
	uint32_t base;
	uint32_t size;
	uint32_t header;
	uint32_t holes;
	bool self;
	bool copied;
	char name[NAME_BYTES];
} Module;

typedef struct {
	const char *module;
	const char *tag;
	uint32_t limit;
	HANDLE handle;
	uint32_t found;
} ExportSet;

// Every call below takes at most two arguments; the rest go in as zeros, which a function taking fewer ignores.
typedef uint32_t (*Call)(uintptr_t first, uintptr_t second, uintptr_t third, uintptr_t fourth);

typedef enum {
	GET_STATUS,
	IS_READY,
	TILT_TYPE,
	TILT_STATUS,
	GET_ANGLE,
	DEPTH_CALIBRATION,
	HUD_VERSIONS,
	HUD_ENABLED,
	HUD_FLAGS,
	// Asked once more, now that status/tilt are understood: the static facts XAM will tell about this sensor, and the
	// one call that might turn a camera stream on. Shapes are guessed, so each is behind the skip file.
	SERIAL,
	LOADED_CALIBRATION,
	TRUE_COLOR_INFO,
	CAMERA_INTRINSICS,
	FAN_RATE,
	SUPPORT_STRING,
	HARDWARE_TYPE,
	SET_FLAGS,
	TARGET_COUNT,
} TargetId;

typedef struct {
	uint32_t ordinal;
	const char *name;
	Call call;
	bool called;
	bool skipped;
} Target;

// XAM's Kinect functions this calls, each with the shape xenia-canary's xam_nui.cc gives it.
static Target targets[TARGET_COUNT] = {
	[GET_STATUS] = { .ordinal = 0x885, .name = "XamNuiGetDeviceStatus" },
	[IS_READY] = { .ordinal = 0x890, .name = "XamNuiIsDeviceReady" },
	[TILT_TYPE] = { .ordinal = 0x86F, .name = "XamNuiCameraGetTiltControllerType" },
	[TILT_STATUS] = { .ordinal = 0x870, .name = "XamNuiCameraTiltGetStatus" },
	[GET_ANGLE] = { .ordinal = 0x881, .name = "XamNuiCameraElevationGetAngle" },
	[DEPTH_CALIBRATION] = { .ordinal = 0x860, .name = "XamNuiGetDepthCalibration" },
	[HUD_VERSIONS] = { .ordinal = 0x888, .name = "XamNuiHudGetVersions" },
	[HUD_ENABLED] = { .ordinal = 0x86E, .name = "XamNuiHudIsEnabled" },
	[HUD_FLAGS] = { .ordinal = 0x87F, .name = "XamNuiHudGetInitializeFlags" },
	[SERIAL] = { .ordinal = 0x8DD, .name = "XamNuiGetDeviceSerialNumber" },
	[LOADED_CALIBRATION] = { .ordinal = 0x8DE, .name = "XamNuiGetLoadedDepthCalibration" },
	[TRUE_COLOR_INFO] = { .ordinal = 0x8DF, .name = "XamNuiGetTrueColorInfo" },
	[CAMERA_INTRINSICS] = { .ordinal = 0x8E0, .name = "XamNuiGetCameraIntrinsics" },
	[FAN_RATE] = { .ordinal = 0x8E1, .name = "XamNuiGetFanRate" },
	[SUPPORT_STRING] = { .ordinal = 0x8E2, .name = "XamNuiGetSupportString" },
	[HARDWARE_TYPE] = { .ordinal = 0x8E3, .name = "XamKinectGetHardwareType" },
	[SET_FLAGS] = { .ordinal = 0x864, .name = "XamNuiCameraSetFlags" },
};

typedef struct {
	bool kernel;
	uint32_t ordinal;
	const char *name;
} Watched;

// The exports that have to do with the sensor, logged with their addresses so the log says which this console has.
static const Watched WATCHED[] = {
	{ true, 0x2B1, "MicDeviceRequest" },
	{ true, 0x30D, "PsCamDeviceRequest" },
	{ true, 0x30E, "McaDeviceRequest" },
	{ true, 0x30F, "DetroitDeviceRequest" },
	{ true, 0x328, "DrvSetMicArrayStartCallback" },
	{ true, 0x372, "UsbdGetNatalHub" },
	{ true, 0x373, "UsbdGetNatalHardwareVersion" },
	{ true, 0x374, "UsbdNatalHubRegisterNotificationCallback" },
	{ true, 0x37F, "UsbdQueueIsochTransfer" },
	{ false, 0x318, "XamVoiceGetMicArrayStatus" },
	{ false, 0x3DC, "XamVoiceGetMicArrayAudio" },
	{ false, 0x490, "XamVoiceGetMicArrayAudioEx" },
	{ false, 0x40C, "XamIsNuiUIActive" },
	{ false, 0x686, "XamXStudioRequest" },
	{ false, 0x841, "XamSetupCameraPreviewStuff" },
	{ false, 0x843, "XamRenderCameraPreviewStuff" },
	{ false, 0x85C, "XamNuiIdentityGetColorTexture" },
	{ false, 0x860, "XamNuiGetDepthCalibration" },
	{ false, 0x864, "XamNuiCameraSetFlags" },
	{ false, 0x86D, "XamNuiCameraTiltSetCallback" },
	{ false, 0x86F, "XamNuiCameraGetTiltControllerType" },
	{ false, 0x870, "XamNuiCameraTiltGetStatus" },
	{ false, 0x87C, "XamNuiHudInterpretFrame" },
	{ false, 0x880, "XamNuiCameraElevationSetAngle" },
	{ false, 0x881, "XamNuiCameraElevationGetAngle" },
	{ false, 0x882, "XamNuiCameraElevationAutoTilt" },
	{ false, 0x885, "XamNuiGetDeviceStatus" },
	{ false, 0x888, "XamNuiHudGetVersions" },
	{ false, 0x890, "XamNuiIsDeviceReady" },
	{ false, 0x893, "XamNuiSkeletonGetBestSkeletonIndex" },
	{ false, 0x896, "XamNuiCameraAdjustTilt" },
	{ false, 0x8DD, "XamNuiGetDeviceSerialNumber" },
	{ false, 0x8DE, "XamNuiGetLoadedDepthCalibration" },
	{ false, 0x8E0, "XamNuiGetCameraIntrinsics" },
	{ false, 0x8E3, "XamKinectGetHardwareType" },
};

static ExportSet export_sets[] = {
	// Past the highest ordinals Xenia lists for each.
	{ .module = "xboxkrnl.exe", .tag = "krnl", .limit = 0x480 },
	{ .module = "xam.xex", .tag = "xam", .limit = 0xC00 },
};
enum { EXPORT_SETS = sizeof export_sets / sizeof export_sets[0], KERNEL_SET = 0, XAM_SET = 1 };

static Step step = STEP_COPY;
static time_t started_at;
static uint32_t frame_now;

static Module modules[MODULES_MAX];
static uint32_t module_count;
static uint32_t modules_to_copy;
static uint32_t modules_copied;
static uint32_t copy_total_bytes;
static uint32_t copy_done_bytes;
static uint32_t copy_index;
static uint32_t copy_offset;
static FILE *copy_file;
static uint8_t chunk[CHUNK_BYTES];

static FILE *exports_file;
static uint32_t exports_set;
static uint32_t exports_ordinal = 1;
static uint32_t exports_written;
static bool exports_closed;

static char skips[SKIPS_MAX][SKIP_BYTES];
static uint32_t skip_count;

static HANDLE listener;
static uint32_t message_count;

// What the sensor's calls last said, for the screen and to tell a change.
static bool status_known;
static uint32_t status_result;
static uint32_t status_words[STATUS_WORDS];
static uint32_t status_written;
static bool ready_known;
static uint32_t ready_value;
static bool tilt_type_known;
static uint32_t tilt_type_value;
static bool tilt_known;
static uint32_t tilt_result;
static uint32_t tilt_words[TILT_WORDS];
static bool angle_known;
static uint32_t angle_result;
static uint32_t angle_value;
static uint32_t angle_moving;
static uint32_t angle_logs;
static uint32_t change_count;
static uint32_t poll_count;
static bool asked_once;

static char screen[SCREEN_LINES][TEXT_BYTES];

static void check(const char *name, bool passed);
static void check_first_frame(uint32_t address, const Layout *layout);
static void log_checks(void);

// snprintf through a va_list, so GCC's truncation warnings, errors here, have nothing to measure.
static void put(char *text, size_t bytes, const char *format, ...) __attribute__((format(printf, 3, 4)));
static void put(char *text, size_t bytes, const char *format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	(void)vsnprintf(text, bytes, format, arguments);
	va_end(arguments);
}

static long seconds_in(void)
{
	return (long)(time(NULL) - started_at);
}

// Whether every page from address to address + bytes - 1 is mapped.
static bool readable(uint32_t address, uint32_t bytes)
{
	if (bytes == 0 || address + (bytes - 1) < address)
		return false;
	const uint32_t mask = ~(uint32_t)(PAGE_BYTES - 1);
	const uint32_t last = (address + (bytes - 1)) & mask;
	for (uint32_t page = address & mask;; page += PAGE_BYTES) {
		if (!MmIsAddressValid((const void *)(uintptr_t)page))
			return false;
		if (page == last)
			return true;
	}
}

// Flushes, syncs and closes a file this wrote; whether all of it reached the disk.
static bool finish_file(FILE *file, const char *path)
{
	bool good = !ferror(file);
	if (fflush(file) != 0)
		good = false;
	if (fsync(fileno(file)) != 0)
		good = false;
	if (fclose(file) != 0)
		good = false;
	if (!good)
		xsdk_log_write("probe: writing %s failed: errno %d", path, errno);
	return good;
}

// The modules -----------------------------------------------------------------------------------------------------

// A module's name as the kernel holds it, UTF-16 or bytes, kept to the characters FATX takes.
static void module_name(const LDR_DATA_TABLE_ENTRY *entry, char name[NAME_BYTES])
{
	const uint32_t length = entry->base_dll_name[0] >> 16;
	const uint32_t text = entry->base_dll_name[1];
	uint32_t count = 0;
	if (length > 0 && length <= 512 && readable(text, length)) {
		const uint8_t *bytes = (const uint8_t *)(uintptr_t)text;
		for (uint32_t i = 0; i < length && count < NAME_BYTES - 1; i++) {
			const uint8_t c = bytes[i];
			if (c == 0)
				continue;
			const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
				c == '.' || c == '_' || c == '-';
			name[count++] = plain ? (char)c : '_';
		}
	}
	name[count] = 0;
}

// Adds the module an entry of the kernel's list describes, if it is one: the list's own head isn't.
static void note_module(uint32_t at, HANDLE self)
{
	const LDR_DATA_TABLE_ENTRY *entry = (const LDR_DATA_TABLE_ENTRY *)(uintptr_t)at;
	const uint32_t *words = (const uint32_t *)(uintptr_t)at;
	const uint32_t base = entry->image_base;
	const uint32_t size = entry->image_size;
	char name[NAME_BYTES];
	module_name(entry, name);
	const bool is_module = base >= MODULE_FLOOR && base < MODULE_CEILING && base % PAGE_BYTES == 0 && size > 0 &&
		size <= MODULE_BYTES_MAX && name[0] != 0;
	if (!is_module) {
		xsdk_log_write("probe: list entry %08X is no module (the list's head?): %08X %08X %08X %08X", (unsigned)at,
			(unsigned)words[6], (unsigned)words[7], (unsigned)words[8], (unsigned)words[9]);
		return;
	}
	if (module_count == MODULES_MAX) {
		xsdk_log_write("probe: more than %d modules; %s left out", MODULES_MAX, name);
		return;
	}
	Module *module = &modules[module_count];
	for (uint32_t i = 0; i < module_count; i++) {
		if (strcmp(modules[i].name, name) == 0)
			put(name, sizeof name, "module_%08X", (unsigned)base);
	}
	module->entry = at;
	module->base = base;
	module->size = size;
	// The words after module_index: the original base, checksum, load flags, time stamp, imports and .xex header
	// (xenia:src/xenia/kernel/xmodule.h:24-52).
	module->header = words[0x58 / 4];
	module->self = at == (uint32_t)self;
	memcpy(module->name, name, sizeof module->name);
	module_count++;
	xsdk_log_write("probe: module %s: base %08X, %u bytes, entry %08X, flags %08X, stamp %08X, header %08X%s",
		module->name, (unsigned)base, (unsigned)size, (unsigned)entry->entry_point, (unsigned)entry->flags,
		(unsigned)words[0x50 / 4], (unsigned)module->header, module->self ? " (this app)" : "");
}

// Walks the kernel's list of loaded modules from XAM's entry round to it again.
static void list_modules(HANDLE start, HANDLE self)
{
	uint32_t at = (uint32_t)start;
	for (uint32_t hop = 0; hop < MODULE_HOPS_MAX; hop++) {
		if (!readable(at, 0x60)) {
			xsdk_log_write("probe: the module list leads to %08X, which isn't mapped", (unsigned)at);
			break;
		}
		note_module(at, self);
		at = ((const uint32_t *)(uintptr_t)at)[0];
		if (at == (uint32_t)start)
			break;
	}
	for (uint32_t i = 0; i < module_count; i++) {
		if (!modules[i].self && copy_total_bytes + modules[i].size <= COPY_BYTES_MAX) {
			modules_to_copy++;
			copy_total_bytes += modules[i].size;
		}
	}
	xsdk_log_write("probe: %u modules loaded; copying %u of them, %u bytes", (unsigned)module_count,
		(unsigned)modules_to_copy, (unsigned)copy_total_bytes);
}

// A module's .xex header, which lies outside its image, into dump/<name>.hdr.
static void copy_header(const Module *module)
{
	const uint32_t header = module->header;
	if (!readable(header, XEX_HEADER_WORDS * 4))
		return;
	const uint32_t *words = (const uint32_t *)(uintptr_t)header;
	if (words[0] != XEX2) {
		xsdk_log_write("probe: %s's header at %08X starts %08X, not XEX2", module->name, (unsigned)header,
			(unsigned)words[0]);
		return;
	}
	// The third word is where the image's data starts in the file, so the header's length.
	uint32_t bytes = words[2];
	if (bytes > CHUNK_BYTES)
		bytes = CHUNK_BYTES;
	uint32_t holes = 0;
	for (uint32_t at = 0; at < bytes;) {
		const uint32_t address = header + at;
		uint32_t part = PAGE_BYTES - address % PAGE_BYTES;
		if (part > bytes - at)
			part = bytes - at;
		if (MmIsAddressValid((const void *)(uintptr_t)address)) {
			memcpy(chunk + at, (const void *)(uintptr_t)address, part);
		} else {
			memset(chunk + at, 0, part);
			holes++;
		}
		at += part;
	}
	char path[TEXT_BYTES];
	put(path, sizeof path, "%s/%s.hdr", DUMP_FOLDER, module->name);
	FILE *file = fopen(path, "wb");
	if (!file) {
		xsdk_log_write("probe: fopen(%s) failed: errno %d", path, errno);
		return;
	}
	const size_t written = fwrite(chunk, 1, bytes, file);
	const bool good = finish_file(file, path) && written == bytes;
	xsdk_log_write("probe: %s: %u bytes of header%s, %u pages unmapped", path, (unsigned)written,
		good ? "" : " (FAILED)", (unsigned)holes);
}

// Copies the next chunk of the next module into dump/<name>.bin; true once every module is done.
static bool copy_step(void)
{
	char path[TEXT_BYTES];
	while (!copy_file) {
		if (copy_index >= module_count)
			return true;
		Module *next = &modules[copy_index];
		if (next->self || copy_done_bytes + next->size > COPY_BYTES_MAX) {
			copy_index++;
			continue;
		}
		put(path, sizeof path, "%s/%s.bin", DUMP_FOLDER, next->name);
		copy_file = fopen(path, "wb");
		if (!copy_file) {
			xsdk_log_write("probe: fopen(%s) failed: errno %d", path, errno);
			copy_index++;
			continue;
		}
		copy_offset = 0;
	}
	Module *module = &modules[copy_index];
	put(path, sizeof path, "%s/%s.bin", DUMP_FOLDER, module->name);
	uint32_t bytes = module->size - copy_offset;
	if (bytes > CHUNK_BYTES)
		bytes = CHUNK_BYTES;
	// The base is a multiple of a page, so each part lies in one page.
	for (uint32_t at = 0; at < bytes; at += PAGE_BYTES) {
		const uint32_t address = module->base + copy_offset + at;
		const uint32_t part = bytes - at < PAGE_BYTES ? bytes - at : PAGE_BYTES;
		if (MmIsAddressValid((const void *)(uintptr_t)address)) {
			memcpy(chunk + at, (const void *)(uintptr_t)address, part);
		} else {
			memset(chunk + at, 0, part);
			module->holes++;
		}
	}
	const size_t written = fwrite(chunk, 1, bytes, copy_file);
	copy_offset += (uint32_t)written;
	copy_done_bytes += (uint32_t)written;
	if (written == bytes && copy_offset < module->size)
		return false;
	const bool whole = finish_file(copy_file, path) && copy_offset == module->size;
	copy_file = NULL;
	module->copied = whole;
	modules_copied += whole;
	xsdk_log_write("probe: %s: %u of %u bytes%s, %u pages unmapped", path, (unsigned)copy_offset,
		(unsigned)module->size, whole ? "" : " (FAILED)", (unsigned)module->holes);
	if (whole)
		copy_header(module);
	copy_index++;
	return false;
}

// The exports -----------------------------------------------------------------------------------------------------

static void *export_address(HANDLE module, uint32_t ordinal)
{
	void *address = NULL;
	if (!module || !NT_SUCCESS(XexGetProcedureAddress(module, ordinal, &address)))
		return NULL;
	return address;
}

// Writes the next ordinals' addresses to dump/exports.txt, a line each: krnl or xam, the ordinal, the address. True
// once both modules are done.
static bool exports_step(void)
{
	if (exports_closed)
		return true;
	if (!exports_file) {
		exports_file = fopen(EXPORTS_PATH, "w");
		if (!exports_file) {
			xsdk_log_write("probe: fopen(%s) failed: errno %d", EXPORTS_PATH, errno);
			exports_closed = true;
			return true;
		}
	}
	for (uint32_t i = 0; i < ORDINALS_A_FRAME && exports_set < EXPORT_SETS; i++) {
		ExportSet *set = &export_sets[exports_set];
		const void *address = export_address(set->handle, exports_ordinal);
		if (address) {
			(void)fprintf(exports_file, "%s %03X %08X\n", set->tag, (unsigned)exports_ordinal,
				(unsigned)(uintptr_t)address);
			set->found++;
			exports_written++;
		}
		if (++exports_ordinal >= set->limit) {
			exports_ordinal = 1;
			exports_set++;
		}
	}
	if (exports_set < EXPORT_SETS)
		return false;
	const bool good = finish_file(exports_file, EXPORTS_PATH);
	exports_file = NULL;
	exports_closed = true;
	if (!good)
		exports_written = 0;
	xsdk_log_write("probe: %s: %u exports of the kernel, %u of XAM%s", EXPORTS_PATH,
		(unsigned)export_sets[KERNEL_SET].found, (unsigned)export_sets[XAM_SET].found, good ? "" : " (FAILED)");
	return true;
}

// The calls -------------------------------------------------------------------------------------------------------

static void skips_load(void)
{
	FILE *file = fopen(SKIP_PATH, "r");
	if (!file)
		return;
	while (skip_count < SKIPS_MAX && fgets(skips[skip_count], SKIP_BYTES, file)) {
		skips[skip_count][strcspn(skips[skip_count], "\r\n")] = 0;
		if (skips[skip_count][0] != 0)
			skip_count++;
	}
	(void)fclose(file);
}

// Writes the calls to leave out, with the one about to be made if there is one, so a freeze in it is on the disk.
static void skips_save(const char *pending)
{
	FILE *file = fopen(SKIP_PATH, "w");
	if (!file) {
		xsdk_log_write("probe: fopen(%s) failed: errno %d", SKIP_PATH, errno);
		return;
	}
	for (uint32_t i = 0; i < skip_count; i++)
		(void)fprintf(file, "%s\n", skips[i]);
	if (pending)
		(void)fprintf(file, "%s\n", pending);
	(void)finish_file(file, SKIP_PATH);
}

static void find_targets(void)
{
	const HANDLE kernel = export_sets[KERNEL_SET].handle;
	const HANDLE xam = export_sets[XAM_SET].handle;
	for (uint32_t i = 0; i < sizeof WATCHED / sizeof WATCHED[0]; i++) {
		const Watched *watched = &WATCHED[i];
		xsdk_log_write("probe: export %s %03X %s at %08X", watched->kernel ? "krnl" : "xam",
			(unsigned)watched->ordinal, watched->name,
			(unsigned)(uintptr_t)export_address(watched->kernel ? kernel : xam, watched->ordinal));
	}
	for (uint32_t i = 0; i < TARGET_COUNT; i++) {
		Target *target = &targets[i];
		target->call = (Call)export_address(xam, target->ordinal);
		for (uint32_t s = 0; s < skip_count; s++)
			target->skipped |= strcmp(skips[s], target->name) == 0;
		if (target->skipped)
			xsdk_log_write("probe: leaving out %s: the last run stopped in it", target->name);
		else if (!target->call)
			xsdk_log_write("probe: XAM has no %s", target->name);
	}
}

// Calls a target with two arguments; false if XAM lacks it or the last run stopped in it. A target's first call is
// logged before it is made and marked on the disk, as the log is all that is left of a call that never returns.
static bool invoke(TargetId id, uintptr_t first, uintptr_t second, uint32_t *result)
{
	Target *target = &targets[id];
	if (!target->call || target->skipped)
		return false;
	const bool first_call = !target->called;
	if (first_call) {
		xsdk_log_write("probe: calling %s", target->name);
		skips_save(target->name);
	}
	*result = target->call(first, second, 0, 0);
	if (first_call) {
		skips_save(NULL);
		target->called = true;
		xsdk_log_write("probe: %s returned %08X", target->name, (unsigned)*result);
	}
	return true;
}

// How many bytes of a buffer filled with the sentinel a call wrote: up to the last one that changed.
static uint32_t bytes_written(const uint8_t *buffer, uint32_t bytes)
{
	while (bytes > 0 && buffer[bytes - 1] == SENTINEL)
		bytes--;
	return bytes;
}

// XamNuiGetDeviceStatus(status *): by Xenia Canary four words, the camera's, the tilt motor's and the microphones'
// status and the status bits; by Xenia six. The buffer is larger than either, to see how many it writes.
static void poll_status(void)
{
	static uint8_t buffer[SCRATCH_BYTES] __attribute__((aligned(8)));
	memset(buffer, SENTINEL, sizeof buffer);
	uint32_t result = 0;
	if (!invoke(GET_STATUS, (uintptr_t)buffer, 0, &result))
		return;
	uint32_t words[STATUS_WORDS];
	memcpy(words, buffer, sizeof words);
	const uint32_t written = bytes_written(buffer, sizeof buffer);
	if (status_known && result == status_result && written == status_written &&
		memcmp(words, status_words, sizeof words) == 0)
		return;
	xsdk_log_write("probe: %ld s, frame %u: status %08X: camera %08X, tilt %08X, mic %08X, bits %08X, then %08X %08X; "
				   "%u bytes written",
		seconds_in(), (unsigned)frame_now, (unsigned)result, (unsigned)words[0], (unsigned)words[1],
		(unsigned)words[2], (unsigned)words[3], (unsigned)words[4], (unsigned)words[5], (unsigned)written);
	change_count += status_known;
	status_known = true;
	status_result = result;
	status_written = written;
	memcpy(status_words, words, sizeof status_words);
}

// A call that takes nothing and returns a number; logged when the number changes. The buffer is there in case the
// call takes a pointer after all.
static void poll_number(TargetId id, bool *known, uint32_t *held)
{
	static uint8_t buffer[SCRATCH_BYTES] __attribute__((aligned(8)));
	memset(buffer, SENTINEL, sizeof buffer);
	uint32_t result = 0;
	if (!invoke(id, (uintptr_t)buffer, 0, &result))
		return;
	const uint32_t written = bytes_written(buffer, sizeof buffer);
	if (*known && result == *held && written == 0)
		return;
	xsdk_log_write("probe: %ld s, frame %u: %s gives %08X%s", seconds_in(), (unsigned)frame_now, targets[id].name,
		(unsigned)result, written ? ", and wrote to its first argument" : "");
	change_count += *known;
	*known = true;
	*held = result;
}

// XamNuiCameraTiltGetStatus(X_NUI_TILT_STATUS *): the caller gives the size and "XtSs"; back come the gravity vector
// and the motor's flags (1 and 2 moving, 4 stalled, 8 error).
static void poll_tilt(void)
{
	static uint32_t buffer[SCRATCH_BYTES / 4];
	memset(buffer, 0, TILT_BYTES);
	memset((uint8_t *)buffer + TILT_BYTES, SENTINEL, sizeof buffer - TILT_BYTES);
	buffer[0] = TILT_BYTES;
	buffer[1] = TILT_SIGNATURE;
	uint32_t result = 0;
	if (!invoke(TILT_STATUS, (uintptr_t)buffer, 0, &result))
		return;
	const bool changed = !tilt_known || result != tilt_result || buffer[TILT_FLAGS_WORD] != tilt_words[TILT_FLAGS_WORD];
	if (changed || poll_count % TILT_LOG_EVERY_POLLS == 0) {
		xsdk_log_write("probe: %ld s, frame %u: tilt status %08X: flags %08X, gravity %d %d %d", seconds_in(),
			(unsigned)frame_now, (unsigned)result, (unsigned)buffer[TILT_FLAGS_WORD],
			(int)buffer[TILT_GRAVITY_WORD], (int)buffer[TILT_GRAVITY_WORD + 1], (int)buffer[TILT_GRAVITY_WORD + 2]);
	}
	if (changed) {
		for (uint32_t i = 0; i < TILT_WORDS; i += 4)
			xsdk_log_write("probe:   tilt +%02X: %08X %08X %08X %08X", (unsigned)(i * 4), (unsigned)buffer[i],
				(unsigned)buffer[i + 1], (unsigned)buffer[i + 2], (unsigned)buffer[i + 3]);
		const uint32_t past = bytes_written((const uint8_t *)buffer + TILT_BYTES, sizeof buffer - TILT_BYTES);
		if (past)
			xsdk_log_write("probe:   and %u bytes past the %u asked for", (unsigned)past, (unsigned)TILT_BYTES);
		change_count += tilt_known;
	}
	tilt_known = true;
	tilt_result = result;
	memcpy(tilt_words, buffer, sizeof tilt_words);
}

// XamNuiCameraElevationGetAngle(angle *, moving *).
static void poll_angle(void)
{
	static uint32_t angle[8];
	static uint32_t moving[8];
	memset(angle, SENTINEL, sizeof angle);
	memset(moving, SENTINEL, sizeof moving);
	uint32_t result = 0;
	if (!invoke(GET_ANGLE, (uintptr_t)angle, (uintptr_t)moving, &result))
		return;
	if (angle_known && result == angle_result && angle[0] == angle_value && moving[0] == angle_moving)
		return;
	if (angle_logs < ANGLE_LOGS_MAX) {
		angle_logs++;
		xsdk_log_write("probe: %ld s, frame %u: angle call %08X: angle %08X %08X, moving %08X %08X", seconds_in(),
			(unsigned)frame_now, (unsigned)result, (unsigned)angle[0], (unsigned)angle[1], (unsigned)moving[0],
			(unsigned)moving[1]);
	}
	angle_known = true;
	angle_result = result;
	angle_value = angle[0];
	angle_moving = moving[0];
}

// Logs a buffer a call filled: how many bytes changed from the sentinel, then those words, and the printable ASCII,
// so a serial or a support string can be read straight from the log.
static void dump_buffer(const char *name, const uint8_t *buffer, uint32_t bytes)
{
	const uint32_t written = bytes_written(buffer, bytes);
	xsdk_log_write("probe: %s wrote %u bytes:", name, (unsigned)written);
	const uint32_t rounded = (written + 15) & ~15u;
	const uint32_t *words = (const uint32_t *)(const void *)buffer;
	for (uint32_t i = 0; i < rounded / 4 && i < bytes / 4; i += 4)
		xsdk_log_write("probe:   %s +%02X: %08X %08X %08X %08X", name, (unsigned)(i * 4), (unsigned)words[i],
			(unsigned)words[i + 1], (unsigned)words[i + 2], (unsigned)words[i + 3]);
	char ascii[65];
	uint32_t n = 0;
	for (uint32_t i = 0; i < written && n < sizeof ascii - 1; i++)
		if (buffer[i] >= 0x20 && buffer[i] < 0x7F)
			ascii[n++] = (char)buffer[i];
	ascii[n] = 0;
	if (n >= 3)
		xsdk_log_write("probe:   %s as text: \"%s\"", name, ascii);
}

// Asks a get-call once with a sentinel-filled buffer and logs what it wrote. Two arguments, the second for a length or
// a second pointer; the skip file guards the first call, as the shape is guessed.
static void ask_buffer(TargetId id, uintptr_t second)
{
	// Twice the length ever passed as the second argument, so a call that reads it as a count of 16-bit characters
	// still can't write past the buffer.
	static uint32_t buffer[SCRATCH_BYTES / 2] __attribute__((aligned(8)));
	memset(buffer, SENTINEL, sizeof buffer);
	uint32_t result = 0;
	if (!invoke(id, (uintptr_t)buffer, second, &result))
		return;
	xsdk_log_write("probe: %s returned %08X", targets[id].name, (unsigned)result);
	dump_buffer(targets[id].name, (const uint8_t *)buffer, sizeof buffer);
}

// The calls made once: the depth camera's calibration, 48 bytes by Xenia Canary, and the versions and flags a Kinect
// title's library would have registered, which should be zero as this app has registered none.
static void ask_once(void)
{
	static uint32_t first[SCRATCH_BYTES / 4];
	static uint32_t second[SCRATCH_BYTES / 4];
	uint32_t result = 0;
	memset(first, SENTINEL, sizeof first);
	if (invoke(DEPTH_CALIBRATION, (uintptr_t)first, 0, &result)) {
		xsdk_log_write("probe: depth calibration %08X, %u bytes written:", (unsigned)result,
			(unsigned)bytes_written((const uint8_t *)first, sizeof first));
		for (uint32_t i = 0; i < CALIBRATION_WORDS; i += 4)
			xsdk_log_write("probe:   calibration +%02X: %08X %08X %08X %08X", (unsigned)(i * 4), (unsigned)first[i],
				(unsigned)first[i + 1], (unsigned)first[i + 2], (unsigned)first[i + 3]);
	}
	memset(first, SENTINEL, sizeof first);
	memset(second, SENTINEL, sizeof second);
	if (invoke(HUD_VERSIONS, (uintptr_t)first, (uintptr_t)second, &result))
		xsdk_log_write("probe: versions: XAM's %08X %08X, the title library's %08X %08X", (unsigned)first[0],
			(unsigned)first[1], (unsigned)second[0], (unsigned)second[1]);
	bool known = false;
	uint32_t held = 0;
	poll_number(HUD_ENABLED, &known, &held);
	known = false;
	poll_number(HUD_FLAGS, &known, &held);

	// The static facts about this sensor. The length argument (256) is harmless for the calls that ignore it, and the
	// room a serial or support string needs for the ones that use it.
	ask_buffer(SERIAL, SCRATCH_BYTES);
	ask_buffer(SUPPORT_STRING, SCRATCH_BYTES);
	ask_buffer(HARDWARE_TYPE, 0);
	ask_buffer(FAN_RATE, 0);
	ask_buffer(TRUE_COLOR_INFO, 0);
	ask_buffer(CAMERA_INTRINSICS, 0);
	ask_buffer(LOADED_CALIBRATION, 0);
	// XamNuiCameraSetFlags(flags, unk): asked with zero, to read what it returns without guessing flag bits.
	if (invoke(SET_FLAGS, 0, 0, &result))
		xsdk_log_write("probe: XamNuiCameraSetFlags(0, 0) returned %08X", (unsigned)result);
}

// Every system notification, the Kinect's hardware status (0x00060019) among them.
static void take_messages(void)
{
	if (!listener) {
		listener = XamNotifyCreateListener(NOTIFY_ALL_AREAS, NOTIFY_MAX_VERSION);
		if (!listener)
			return;
	}
	uint32_t id = 0;
	uint32_t value = 0;
	while (XNotifyGetNext(listener, 0, &id, &value)) {
		if (message_count < MESSAGES_LOGGED_MAX)
			xsdk_log_write("probe: %ld s, frame %u: system message %08X, value %08X", seconds_in(),
				(unsigned)frame_now, (unsigned)id, (unsigned)value);
		message_count++;
	}
}

// The probe -------------------------------------------------------------------------------------------------------

static void probe_start(void)
{
	started_at = time(NULL);
	xsdk_log_write("probe: kernel %u.%u.%u.%u", (unsigned)XboxKrnlVersion->major, (unsigned)XboxKrnlVersion->minor,
		(unsigned)XboxKrnlVersion->build, (unsigned)XboxKrnlVersion->qfe);
	for (uint32_t i = 0; i < EXPORT_SETS; i++) {
		const uint32_t error = XexGetModuleHandle(export_sets[i].module, &export_sets[i].handle);
		if (error != 0) {
			xsdk_log_write("probe: XexGetModuleHandle(%s) failed: 0x%08X", export_sets[i].module, (unsigned)error);
			export_sets[i].handle = 0;
		}
	}
	HANDLE self = 0;
	if (XexGetModuleHandle(NULL, &self) != 0)
		self = 0;
	if (mkdir(DUMP_FOLDER, 0777) != 0 && errno != EEXIST)
		xsdk_log_write("probe: mkdir(%s) failed: errno %d", DUMP_FOLDER, errno);
	skips_load();
	if (export_sets[XAM_SET].handle)
		list_modules(export_sets[XAM_SET].handle, self);
	find_targets();
}

// One frame's share of the work, before the frame is drawn.
static void probe_frame(uint32_t frame)
{
	frame_now = frame;
	take_messages();
	switch (step) {
	case STEP_COPY:
		if (copy_step()) {
			xsdk_log_write("probe: step 1 done after %ld s: %u of %u modules copied", seconds_in(),
				(unsigned)modules_copied, (unsigned)modules_to_copy);
			step = STEP_EXPORTS;
		}
		break;
	case STEP_EXPORTS:
		if (exports_step()) {
			xsdk_log_write("probe: step 2 done after %ld s; now asking XAM about the sensor", seconds_in());
			step = STEP_SENSOR;
		}
		break;
	case STEP_SENSOR:
		if (frame % POLL_EVERY_FRAMES != 0)
			break;
		poll_status();
		poll_number(IS_READY, &ready_known, &ready_value);
		poll_number(TILT_TYPE, &tilt_type_known, &tilt_type_value);
		poll_tilt();
		poll_angle();
		if (!asked_once) {
			asked_once = true;
			ask_once();
		}
		poll_count++;
		break;
	}
}

static void probe_finish(void)
{
	char path[TEXT_BYTES];
	if (copy_file) {
		put(path, sizeof path, "%s/%s.bin", DUMP_FOLDER, modules[copy_index].name);
		(void)finish_file(copy_file, path);
		copy_file = NULL;
	}
	if (exports_file) {
		(void)finish_file(exports_file, EXPORTS_PATH);
		exports_file = NULL;
		exports_written = 0;
	}
	xsdk_log_write("probe: ended after %ld s in step %d: %u polls, %u changes, %u system messages", seconds_in(),
		(int)step + 1, (unsigned)poll_count, (unsigned)change_count, (unsigned)message_count);
	check("probe: the kernel and XAM were found", export_sets[KERNEL_SET].handle && export_sets[XAM_SET].handle);
	check("probe: every system module was copied whole", modules_to_copy >= 2 && modules_copied == modules_to_copy);
	check("probe: the kernel's and XAM's exports were written", export_sets[KERNEL_SET].found > 100 &&
		export_sets[XAM_SET].found > 100 && exports_written > 0);
	check("probe: XamNuiGetDeviceStatus was called and returned", targets[GET_STATUS].called);
}

// The screen ------------------------------------------------------------------------------------------------------

static Layout layout_for(uint32_t width, uint32_t height)
{
	Layout layout = { .width = width, .height = height };
	layout.line_scale = width >= MAX_WIDTH ? 2 : 1;
	layout.title_scale = layout.line_scale * 2;
	const int32_t line_height = (int32_t)(XSDK_TEXT_CELL_HEIGHT * layout.line_scale);
	// A twentieth of the width at each side stays clear, for televisions that cut the edges off: 57 columns are left.
	layout.margin_x = (int32_t)(width / 20);
	layout.title_y = line_height;
	layout.lines_y = line_height * 4;
	layout.line_step = line_height + line_height / 8;
	return layout;
}

// One line, centred across the frame, its cells' top at y.
static void draw_centred(const Layout *layout, int32_t y, uint32_t scale, uint32_t argb, const char *text)
{
	uint32_t text_width = 0;
	uint32_t text_height = 0;
	xsdk_text_measure(text, scale, &text_width, &text_height);
	const int32_t x = text_width < layout->width ? (int32_t)((layout->width - text_width) / 2) : 0;
	xsdk_text_draw(x, y, scale, argb, text);
}

// The screen's lines, each 56 characters at most.
static void write_screen(void)
{
	for (uint32_t i = 0; i < SCREEN_LINES; i++)
		screen[i][0] = 0;
	switch (step) {
	case STEP_COPY:
		put(screen[0], TEXT_BYTES, "Step 1 of 3: copying system code, %u of %u MB", (unsigned)(copy_done_bytes / MB),
			(unsigned)(copy_total_bytes / MB));
		break;
	case STEP_EXPORTS:
		put(screen[0], TEXT_BYTES, "Step 2 of 3: listing exports, %u so far", (unsigned)exports_written);
		break;
	case STEP_SENSOR:
		put(screen[0], TEXT_BYTES, "Step 3 of 3: watching the sensor, %ld s in", seconds_in());
		break;
	}
	if (status_known) {
		put(screen[1], TEXT_BYTES, "Sensor  camera %08X  tilt %08X  mic %08X", (unsigned)status_words[0],
			(unsigned)status_words[1], (unsigned)status_words[2]);
		put(screen[2], TEXT_BYTES, "        bits %08X  ready %u  result %08X", (unsigned)status_words[3],
			(unsigned)ready_value, (unsigned)status_result);
	} else {
		put(screen[1], TEXT_BYTES, "Sensor  not asked yet");
	}
	if (tilt_known) {
		put(screen[3], TEXT_BYTES, "Tilt    result %08X  flags %08X  type %u", (unsigned)tilt_result,
			(unsigned)tilt_words[TILT_FLAGS_WORD], (unsigned)tilt_type_value);
		put(screen[4], TEXT_BYTES, "        gravity %d %d %d  angle %d", (int)tilt_words[TILT_GRAVITY_WORD],
			(int)tilt_words[TILT_GRAVITY_WORD + 1], (int)tilt_words[TILT_GRAVITY_WORD + 2], (int)angle_value);
	}
	put(screen[5], TEXT_BYTES, "Seen    %u changes, %u system messages", (unsigned)change_count,
		(unsigned)message_count);
	if (step == STEP_SENSOR) {
		put(screen[7], TEXT_BYTES, "Now unplug the Kinect, count to 10, plug it back in,");
		put(screen[8], TEXT_BYTES, "count to 20, then press B.");
	} else {
		put(screen[7], TEXT_BYTES, "Wait for step 3. Don't press anything yet.");
	}
}

static void draw_screen(const Layout *layout)
{
	draw_centred(layout, layout->title_y, layout->title_scale, TITLE_ARGB, TITLE);
	for (uint32_t i = 0; i < SCREEN_LINES; i++) {
		if (screen[i][0] != 0)
			xsdk_text_draw(layout->margin_x, layout->lines_y + (int32_t)i * layout->line_step, layout->line_scale,
				i >= 7 ? DIM_ARGB : TEXT_ARGB, screen[i]);
	}
}

// The buttons down on any of the four controllers; 0 with none connected.
static uint16_t buttons_down(void)
{
	uint16_t down = 0;
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		INPUT_STATE state = { 0 };
		if (XamInputGetState(i, 0, &state) == ERROR_SUCCESS)
			down |= state.gamepad.buttons;
	}
	return down;
}

// Whether B or Back was pressed to end the app. A button counts only once it has been seen up with the Guide closed,
// so the B that closes the Guide, or one held as the app starts, doesn't end it: a title that ends while the Guide is
// open hangs (xsdk:docs/PITFALLS.md, "Ending under the Guide").
static bool exit_pressed(void)
{
	static bool armed;
	const bool guide_open = xsdk_system_ui_open();
	const bool down = buttons_down() & EXIT_BUTTONS;
	if (guide_open || !down) {
		armed = !guide_open;
		return false;
	}
	return armed;
}

// Each frame: read the controllers, do a share of the probe's work, draw the text into eDRAM, then resolve eDRAM into
// the next front buffer and show it. A resolve undoes the target and the text's state, so both are set again every
// frame.
static void run(const Layout *layout)
{
	for (uint32_t frame = 0;; frame++) {
		if (exit_pressed()) {
			xsdk_log_write("app: B or Back pressed");
			return;
		}
		probe_frame(frame);
		write_screen();
		uint32_t address;
		const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("app: xsdk_present_begin failed: 0x%08X", (unsigned)status);
			return;
		}
		xsdk_gpu_set_target(layout->width, layout->height);
		draw_screen(layout);
		// The resolve copies eDRAM into the front buffer, then clears eDRAM for the next frame.
		xsdk_gpu_resolve(address, layout->width, layout->height, BACKGROUND_ARGB);
		// Frame 0's text lands on whatever eDRAM held; frame 1's, on the first clear.
		if (frame == 1)
			check_first_frame(address, layout);
		xsdk_present_end();
	}
}

int main(void)
{
	xsdk_log_write("app: %s; press B or Back to end", TITLE);
	const NTSTATUS splash = xsdk_splash_show(SPLASH_MS);
	if (!NT_SUCCESS(splash))
		xsdk_log_write("app: xsdk_splash_show failed: 0x%08X", (unsigned)splash);
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("app: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
		return 1;
	}
	// From here the title's exit gives back whatever is still open.
	status = xsdk_text_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("app: xsdk_text_open failed: 0x%08X", (unsigned)status);
		return 1;
	}
	uint32_t width = 0;
	uint32_t height = 0;
	status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &width, &height);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("app: xsdk_present_open failed: 0x%08X", (unsigned)status);
		return 1;
	}
	xsdk_log_write("app: the display is %ux%u", (unsigned)width, (unsigned)height);
	const Layout layout = layout_for(width, height);
	probe_start();
	run(&layout);
	probe_finish();
	xsdk_present_close();
	xsdk_text_close();
	status = xsdk_gpu_close();
	if (!NT_SUCCESS(status))
		xsdk_log_write("app: xsdk_gpu_close failed: 0x%08X", (unsigned)status);
	xsdk_log_write("app: done");
	log_checks();
	return 0;
}

// The checks: what the app can tell of itself from the log, as nobody building it can see the screen.

static uint32_t passed_count;
static uint32_t failed_count;

static void check(const char *name, bool passed)
{
	xsdk_log_write("%s: %s", passed ? "PASS" : "FAIL", name);
	passed_count += passed;
	failed_count += !passed;
}

static void log_checks(void)
{
	xsdk_log_write("checks: %u passed, %u failed", (unsigned)passed_count, (unsigned)failed_count);
}

// Row y of a frame the GPU has resolved into row, each pixel as 0xAARRGGBB. The frame lies in memory as a tiled texture
// does, so a download untiles it, and holds each pixel's bytes B, G, R, then A (xsdk:docs/HARDWARE.md, "A title's
// buffer on screen").
static bool frame_row(uint32_t address, const Layout *layout, uint32_t y, uint32_t row[MAX_WIDTH])
{
	XsdkTexture frame;
	if (layout->width > MAX_WIDTH || y >= layout->height ||
		!NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, layout->width, layout->height, 1, true)))
		return false;
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	xsdk_texture_download_rows(&frame, 0, y, 1, row, MAX_WIDTH * sizeof row[0]);
	for (uint32_t x = 0; x < layout->width; x++)
		row[x] = __builtin_bswap32(row[x]);
	return true;
}

// Once the GPU has finished the frame: the row above the title holds the background alone, and a row through the
// middle of the title holds the title's colour on the background.
static void check_first_frame(uint32_t address, const Layout *layout)
{
	const NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	if (!NT_SUCCESS(status))
		xsdk_log_write("app: xsdk_gpu_wait failed: 0x%08X", (unsigned)status);
	static uint32_t row[MAX_WIDTH];

	const uint32_t empty_y = (uint32_t)layout->title_y / 2;
	uint32_t background = 0;
	bool got = NT_SUCCESS(status) && frame_row(address, layout, empty_y, row);
	for (uint32_t x = 0; got && x < layout->width; x++)
		background += row[x] == BACKGROUND_ARGB;
	if (got && background != layout->width)
		xsdk_log_write("app: row %u held the background in %u of %u pixels, its first %08X", (unsigned)empty_y,
			(unsigned)background, (unsigned)layout->width, (unsigned)row[0]);
	check("app: the first resolved frame holds the background above the title", got && background == layout->width);

	const uint32_t title_y = (uint32_t)layout->title_y + XSDK_TEXT_CELL_HEIGHT * layout->title_scale / 2;
	uint32_t title = 0;
	background = 0;
	got = NT_SUCCESS(status) && frame_row(address, layout, title_y, row);
	for (uint32_t x = 0; got && x < layout->width; x++) {
		// The colour alone: what blending leaves in a pixel's alpha isn't the text's to say.
		title += (row[x] & 0x00FFFFFF) == (TITLE_ARGB & 0x00FFFFFF);
		background += row[x] == BACKGROUND_ARGB;
	}
	xsdk_log_write("app: row %u held the title's colour in %u pixels and the background in %u", (unsigned)title_y,
		(unsigned)title, (unsigned)background);
	check("app: the first resolved frame holds the title on the background", got && title > 0 && background > 0);
}
