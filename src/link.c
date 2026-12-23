#include "link.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "app_log.h"
#include "camera.h"
#include "clock.h"
#include "colour.h"
#include "depth.h"
#include "files.h"
#include "guard_watch.h"
#include "link_proto.h"
#include "pad.h"
#include "put.h"
#include "sensor.h"
#include "shot.h"
#include "threads.h"
#include "tune.h"
#include "update.h"
#include "xsdk/log.h"
#include "xsdk/net.h"
#include "xsdk/thread.h"

enum {
	BACKLOG = 4,
	LOOK_MS = 250,
	RETRY_MS = 1000,
	RECEIVE_SECONDS = 5,
	// A build is a megabyte, and a home's wireless network can stand still for seconds.
	BODY_SECONDS = 20,
	SEND_SECONDS = 15,
	HEAD_SECONDS = 10,
	RECEIVE_BUFFER = 255 * 1024,
	WORK_BYTES = 64 * 1024,
	STATE_BYTES = 8 * 1024,
	TRACE_BYTES = 256 * 1024,
	SHOT_WAIT_MS = 4000,
	CAMERA_WAIT_MS = 1500,
	// A start and a stop of the camera, but well before the guard ends an app that has been ending for 20 s.
	CAMERA_REST_MS = 13000,
	BMP_HEADER_BYTES = 54,
	PRESSES_MAX = 32,
	REFUSALS_LOGGED = 10,
};

static const char USER[] = "coach";
static const char REALM[] = "HealthCoach360";
static const char KEY_PATH[] = "link.key";

// Room for a picture's or a build's bytes; XAM's own 16 KB buffers would hold both up (xsdk:docs/GUIDE.md, "Sockets").
const XsdkNetworkLimits xsdk_network_limits = { .receive_kb = 63, .send_kb = 63 };

typedef struct {
	int fd;
	LinkRequest request;
	// The body's bytes that came with the head.
	const char *early;
	size_t early_bytes;
	uint32_t body_left;
	// Why the body broke off: 0 if the other side closed.
	int broke;
} Call;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static LinkState shared;
static uint32_t asked = LINK_ASKS_NOTHING;
static const char *new_image = GUARD_IMAGE;

static pthread_t thread;
static bool running;
static volatile uint32_t stop;
static volatile uint32_t ended;
static char key[LINK_KEY_MAX];
static const char *this_build = "";
static LinkHooks hook;
static LinkNonces nonces;
// The link's thread's own; one request is served at a time.
static char head[LINK_HEAD_MAX];
static uint8_t work[WORK_BYTES];
static char state_text[STATE_BYTES];

static bool send_all(int fd, const void *bytes, size_t count)
{
	const uint8_t *at = bytes;
	while (count > 0) {
		const ssize_t sent = send(fd, at, count, 0);
		if (sent <= 0)
			return false;
		at += sent;
		count -= (size_t)sent;
	}
	return true;
}

static const char *status_text(uint32_t status)
{
	switch (status) {
	case 200:
		return "OK";
	case 400:
		return "Bad Request";
	case 401:
		return "Unauthorized";
	case 404:
		return "Not Found";
	case 405:
		return "Method Not Allowed";
	case 409:
		return "Conflict";
	case 422:
		return "Unprocessable Content";
	default:
		return "Service Unavailable";
	}
}

// The head of an answer with a body of so many bytes.
static bool answer_head(int fd, uint32_t status, const char *type, uint32_t bytes, const char *more)
{
	char text[512];
	const size_t length = put(text, sizeof text,
		"HTTP/1.1 %u %s\r\nServer: %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nCache-Control: no-store\r\n"
		"Connection: close\r\n%s\r\n",
		(unsigned)status, status_text(status), REALM, type, (unsigned)bytes, more);
	return send_all(fd, text, length);
}

static bool answer(int fd, uint32_t status, const char *type, const void *body, size_t bytes)
{
	return answer_head(fd, status, type, (uint32_t)bytes, "") && send_all(fd, body, bytes);
}

static void answer_text(int fd, uint32_t status, const char *text)
{
	char line[256];
	const size_t length = put(line, sizeof line, "%s\n", text);
	(void)answer(fd, status, "text/plain; charset=utf-8", line, length);
}

static void answer_sign_in(int fd, bool stale)
{
	uint8_t random[LINK_NONCE_BYTES];
	if (getentropy(random, sizeof random) != 0) {
		answer_text(fd, 503, "no random numbers");
		return;
	}
	char nonce[LINK_NONCE_TEXT];
	link_nonce_make(&nonces, random, clock_seconds(), nonce);
	char more[256];
	(void)put(more, sizeof more,
		"WWW-Authenticate: Digest realm=\"%s\", qop=\"auth\", algorithm=SHA-256, nonce=\"%s\"%s\r\n", REALM, nonce,
		stale ? ", stale=true" : "");
	static const char text[] = "Sign in with this console's link key.\n";
	if (answer_head(fd, 401, "text/plain; charset=utf-8", sizeof text - 1, more))
		(void)send_all(fd, text, sizeof text - 1);
}

// The next bytes of the request's body, up to the working buffer's size; 0 at its end or when it breaks off.
static size_t next_body(Call *call, const uint8_t **bytes)
{
	if (call->body_left == 0)
		return 0;
	if (call->early_bytes > 0) {
		const size_t count = call->early_bytes < call->body_left ? call->early_bytes : call->body_left;
		*bytes = (const uint8_t *)call->early;
		call->early_bytes = 0;
		call->body_left -= (uint32_t)count;
		return count;
	}
	const size_t most = call->body_left < sizeof work ? call->body_left : sizeof work;
	const ssize_t got = recv(call->fd, work, most, 0);
	if (got <= 0) {
		call->broke = got < 0 ? errno : 0;
		return 0;
	}
	*bytes = work;
	call->body_left -= (uint32_t)got;
	return (size_t)got;
}

// The first thing asked stands until the drawing thread takes it: a new build must not be forgotten for a plain
// restart that is asked for in the same frame.
static void ask(LinkAsk what)
{
	uint32_t nothing = LINK_ASKS_NOTHING;
	(void)__atomic_compare_exchange_n(&asked, &nothing, (uint32_t)what, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

// GET /state -------------------------------------------------------------------------------------------------------

// Text as a JSON string's inside: quotes, backslashes and control characters become spaces or are escaped.
static void json_text(char *to, size_t bytes, const char *from)
{
	size_t used = 0;
	for (; *from && used + 3 < bytes; from++) {
		if (*from == '"' || *from == '\\')
			to[used++] = '\\';
		to[used++] = (unsigned char)*from < 0x20 ? ' ' : *from;
	}
	to[used] = 0;
}

static void serve_state(Call *call)
{
	GuardCounts guard;
	guard_counts(&guard);
	SensorState sensor;
	sensor_read(&sensor);
	LinkState link;
	link_read(&link);
	uint32_t passed;
	uint32_t failed;
	app_check_counts(&passed, &failed);
	size_t used = put(state_text, sizeof state_text,
		"{\"app\":\"%s\",\"build\":\"%s\",\"image\":\"%s\",\"address\":\"%s\",\"ran_s\":%.1f,\"frames\":%u,"
		"\"stage\":\"%s\",\"stood_ms\":%u,\"guide_open\":%s,\"on_trial\":%s,\"settled\":%s,\"free_mb\":%u,"
		"\"lowest_mb\":%u,\"stood_often\":%u,\"faults_passed_on\":%u,\"checks_passed\":%u,\"checks_failed\":%u,"
		"\"requests\":%u,\"refused\":%u",
		REALM, this_build, guard_image(), link.address, guard.ran_seconds, (unsigned)guard.frames,
		guard_stage_name(guard.stage), (unsigned)(guard.stood_seconds * 1000.0), guard.guide_open ? "true" : "false",
		guard.on_trial ? "true" : "false", guard.settled ? "true" : "false", (unsigned)guard.free_mb,
		(unsigned)guard.lowest_mb, (unsigned)guard.said, (unsigned)guard.passed_on, (unsigned)passed, (unsigned)failed,
		(unsigned)link.requests, (unsigned)link.refused);
	static GuardCarry carry;
	if (guard_started_by(&carry)) {
		char why[GUARD_REASON_MAX * 2];
		json_text(why, sizeof why, carry.reason);
		used = put_more(state_text, sizeof state_text, used,
			",\"started_by\":%u,\"started_because\":\"%s\",\"build_before\":\"%s\",\"restarts\":%u", (unsigned)carry.kind,
			why, carry.build, (unsigned)carry.restarts);
	}
	used = put_more(state_text, sizeof state_text, used,
		",\"sensor\":{\"plugged\":%s,\"ready\":%s,\"camera\":\"%08X\",\"tilt\":\"%08X\",\"microphones\":\"%08X\","
		"\"bits\":\"%08X\",\"x\":%d,\"y\":%d,\"z\":%d,\"motor\":%u,\"angle\":%d,\"reads\":%u,\"changes\":%u,"
		"\"read_us\":%u,\"slowest_us\":%u,\"shake\":%.2f,\"plug_changes\":%u,\"tilt_result\":\"%08X\",\"thuds\":%u,"
		"\"stray\":%.1f,\"threshold\":%.1f,\"strength\":%.1f},\"tune\":{",
		sensor.plugged ? "true" : "false", sensor.ready ? "true" : "false", (unsigned)sensor.camera_status,
		(unsigned)sensor.tilt_status, (unsigned)sensor.microphone_status, (unsigned)sensor.bits, (int)sensor.gravity[0],
		(int)sensor.gravity[1], (int)sensor.gravity[2], (unsigned)sensor.motor_flags, (int)sensor.angle,
		(unsigned)sensor.reads, (unsigned)sensor.changes, (unsigned)sensor.read_us, (unsigned)sensor.slowest_us,
		(double)sensor.shake, (unsigned)sensor.plug_changes, (unsigned)sensor.tilt_result, (unsigned)sensor.thuds,
		(double)sensor.stray, (double)sensor.threshold, (double)sensor.strength);
	for (uint32_t i = 0; i < TUNES; i++)
		used = put_more(state_text, sizeof state_text, used, "%s\"%s\":%u", i ? "," : "", tune_name((Tune)i),
			(unsigned)tune((Tune)i));
	used = put_more(state_text, sizeof state_text, used, "}");
	used = put_more(state_text, sizeof state_text, used, ",\"camera\":{");
	if (used < sizeof state_text)
		used += camera_describe(state_text + used, sizeof state_text - used);
	used = put_more(state_text, sizeof state_text, used, "}");
	if (hook.state && used < sizeof state_text)
		used += hook.state(state_text + used, sizeof state_text - used);
	used = put_more(state_text, sizeof state_text, used, "}\n");
	(void)answer(call->fd, 200, "application/json", state_text, used);
}

// GET /log, /files and /file ----------------------------------------------------------------------------------------

// Sends a file from `from` to where it ends now; a log may grow meanwhile.
static void serve_file(Call *call, const char *path, uint32_t from, uint32_t tail)
{
	const int file = files_there(path) ? open(path, O_RDONLY) : -1;
	if (file < 0) {
		answer_text(call->fd, 404, "no such file");
		return;
	}
	const off_t end = lseek(file, 0, SEEK_END);
	if (tail != 0 && end > (off_t)tail)
		from = (uint32_t)(end - (off_t)tail);
	if (end < 0 || (off_t)from > end)
		from = end < 0 ? 0 : (uint32_t)end;
	uint32_t left = end < 0 ? 0 : (uint32_t)(end - (off_t)from);
	char more[64];
	(void)put(more, sizeof more, "X-Next: %u\r\n", (unsigned)(from + left));
	bool good = lseek(file, (off_t)from, SEEK_SET) >= 0 &&
		answer_head(call->fd, 200, "application/octet-stream", left, more);
	while (good && left > 0) {
		const ssize_t got = read(file, work, left < sizeof work ? left : sizeof work);
		good = got > 0 && send_all(call->fd, work, (size_t)got);
		left -= good ? (uint32_t)got : 0;
	}
	(void)close(file);
}

static void serve_log(Call *call)
{
	uint32_t from = 0;
	uint32_t tail = 0;
	(void)link_query_number(&call->request, "from", 0, UINT32_MAX, &from);
	(void)link_query_number(&call->request, "tail", 1, UINT32_MAX, &tail);
	const char *const path = xsdk_log_path();
	if (path)
		serve_file(call, path, from, tail);
	else
		answer_text(call->fd, 404, "this run has no log");
}

static void serve_files(Call *call)
{
	DIR *const folder = opendir(".");
	if (!folder) {
		answer_text(call->fd, 503, "couldn't list the folder");
		return;
	}
	size_t used = 0;
	state_text[0] = 0;
	const struct dirent *entry;
	while ((entry = readdir(folder)) != NULL) {
		struct stat info;
		if (link_file_allowed(entry->d_name) && stat(entry->d_name, &info) == 0 && S_ISREG(info.st_mode))
			used = put_more(state_text, sizeof state_text, used, "%10u %s\n", (unsigned)info.st_size, entry->d_name);
	}
	(void)closedir(folder);
	(void)answer(call->fd, 200, "text/plain; charset=utf-8", state_text, used);
}

static void serve_one_file(Call *call)
{
	char name[64];
	if (!link_query(&call->request, "name", name, sizeof name) || !link_file_allowed(name))
		answer_text(call->fd, 400, "name must be that of a file beside the app");
	else
		serve_file(call, name, 0, 0);
}

// Pictures ----------------------------------------------------------------------------------------------------------

static void put_le32(uint8_t *at, uint32_t value)
{
	at[0] = (uint8_t)value;
	at[1] = (uint8_t)(value >> 8);
	at[2] = (uint8_t)(value >> 16);
	at[3] = (uint8_t)(value >> 24);
}

// Row y of a picture, blue, green and red for each of its pixels.
typedef void (*FillRow)(const void *from, uint32_t y, uint32_t width, uint8_t *bgr);

// A picture as a .bmp of 24 bits a pixel.
static void answer_picture(int fd, uint32_t width, uint32_t height, FillRow fill, const void *from)
{
	const uint32_t row_bytes = (width * 3 + 3) & ~3u;
	const uint32_t bytes = BMP_HEADER_BYTES + row_bytes * height;
	uint8_t header[BMP_HEADER_BYTES] = { 'B', 'M' };
	put_le32(header + 2, bytes);
	put_le32(header + 10, BMP_HEADER_BYTES);
	put_le32(header + 14, 40);
	put_le32(header + 18, width);
	put_le32(header + 22, height);
	header[26] = 1;
	header[28] = 24;
	put_le32(header + 34, row_bytes * height);
	bool good = answer_head(fd, 200, "image/bmp", bytes, "") && send_all(fd, header, sizeof header);
	const uint32_t rows_at_once = sizeof work / row_bytes;
	uint32_t filled = 0;
	for (uint32_t y = 0; good && y < height; y++) {
		uint8_t *const at = work + (size_t)filled * row_bytes;
		memset(at + row_bytes - 4, 0, 4);
		// A .bmp's rows go from the bottom up.
		fill(from, height - 1 - y, width, at);
		if (++filled == rows_at_once || y == height - 1) {
			good = send_all(fd, work, (size_t)filled * row_bytes);
			filled = 0;
		}
	}
}

typedef struct {
	Shot shot;
	uint32_t step;
} ScreenPicture;

static void fill_screen(const void *from, uint32_t y, uint32_t width, uint8_t *bgr)
{
	const ScreenPicture *const screen = from;
	const uint32_t *const row = screen->shot.pixels + (size_t)y * screen->step * screen->shot.width;
	for (uint32_t x = 0; x < width; x++) {
		const uint32_t pixel = row[x * screen->step];
		*bgr++ = (uint8_t)(pixel >> 24);
		*bgr++ = (uint8_t)(pixel >> 16);
		*bgr++ = (uint8_t)(pixel >> 8);
	}
}

// Every `step`-th pixel of every `step`-th row of the television's picture.
static void serve_screen(Call *call)
{
	ScreenPicture screen = { .step = 1 };
	(void)link_query_number(&call->request, "step", 1, 4, &screen.step);
	if (!shot_take(&screen.shot, SHOT_WAIT_MS)) {
		answer_text(call->fd, 503, "no frame came: is the drawing thread standing? See /state");
		return;
	}
	answer_picture(call->fd, screen.shot.width / screen.step, screen.shot.height / screen.step, fill_screen, &screen);
	shot_done();
}

typedef struct {
	const uint8_t *bytes;
	uint32_t length;
	DepthTable table;
} DepthPicture;

static void fill_depth(const void *from, uint32_t y, uint32_t width, uint8_t *bgr)
{
	const DepthPicture *const picture = from;
	uint16_t raw[DEPTH_WIDTH];
	depth_row(picture->bytes, picture->length, y, raw);
	for (uint32_t x = 0; x < width; x++) {
		const uint32_t rgb = depth_rgb(picture->table.mm[raw[x]]);
		*bgr++ = (uint8_t)rgb;
		*bgr++ = (uint8_t)(rgb >> 8);
		*bgr++ = (uint8_t)(rgb >> 16);
	}
}

static void fill_colour(const void *from, uint32_t y, uint32_t width, uint8_t *bgr)
{
	uint8_t red[COLOUR_COLUMNS];
	uint8_t green[COLOUR_COLUMNS];
	uint8_t blue[COLOUR_COLUMNS];
	colour_row(from, y, red, green, blue);
	for (uint32_t x = 0; x < width; x++) {
		*bgr++ = blue[x];
		*bgr++ = green[x];
		*bgr++ = red[x];
	}
}

// What the Kinect's cameras see: depth in colours, near ones warm; colour; or either as the sensor sent it.
static void serve_camera(Call *call)
{
	char what[16];
	if (!link_query(&call->request, "what", what, sizeof what))
		what[0] = 0;
	const bool colour = strcmp(what, "colour") == 0 || strcmp(what, "colour-raw") == 0;
	const bool raw = strcmp(what, "depth-raw") == 0 || strcmp(what, "colour-raw") == 0;
	if (!colour && !raw && strcmp(what, "depth") != 0) {
		answer_text(call->fd, 400, "what=depth, colour, depth-raw or colour-raw");
		return;
	}
	static DepthPicture picture;
	if (!camera_look(colour ? CAMERA_LOOK_COLOUR : CAMERA_LOOK_DEPTH, CAMERA_WAIT_MS, &picture.bytes, &picture.length,
			&picture.table)) {
		answer_text(call->fd, 503, "no picture came from the camera; see /state");
		return;
	}
	if (raw)
		(void)answer(call->fd, 200, "application/octet-stream", picture.bytes, picture.length);
	else if (colour ? picture.length != COLOUR_BYTES : picture.length != DEPTH_BYTES && picture.length != DEPTH_SPREAD_BYTES)
		answer_text(call->fd, 503, "a picture came that isn't of the size this knows");
	else if (colour)
		answer_picture(call->fd, COLOUR_COLUMNS, COLOUR_ROWS, fill_colour, picture.bytes);
	else
		answer_picture(call->fd, DEPTH_WIDTH, DEPTH_HEIGHT, fill_depth, &picture);
	camera_look_done();
}

static void serve_trace(Call *call)
{
	uint32_t since = 0;
	(void)link_query_number(&call->request, "since", 0, UINT32_MAX, &since);
	char *const text = malloc(TRACE_BYTES);
	if (!text) {
		answer_text(call->fd, 503, "no memory");
		return;
	}
	(void)answer(call->fd, 200, "text/csv", text, sensor_trace(text, TRACE_BYTES, since));
	free(text);
}

// POST /press, /set, /do and the ends -------------------------------------------------------------------------------

// buttons=a,down,lb+rb: each pressed in turn, for hold ms with gap ms after it.
static void serve_press(Call *call)
{
	char names[160];
	uint32_t hold = 90;
	uint32_t gap = 110;
	if (!link_query(&call->request, "buttons", names, sizeof names)) {
		answer_text(call->fd, 400, "buttons=a,b,x,y,up,down,left,right,start,back,lb,rb, a + between two at once");
		return;
	}
	(void)link_query_number(&call->request, "hold", 20, 20000, &hold);
	(void)link_query_number(&call->request, "gap", 0, 20000, &gap);
	uint16_t presses[PRESSES_MAX];
	uint32_t count = 0;
	for (const char *at = names; *at;) {
		const size_t length = strcspn(at, ",");
		// A plus in an address is a space.
		for (size_t i = 0; i < length; i++) {
			if (at[i] == ' ')
				names[(at - names) + (ptrdiff_t)i] = '+';
		}
		const uint16_t bits = link_buttons(at, length);
		if (bits == 0 || count == PRESSES_MAX) {
			answer_text(call->fd, 400, "a button it doesn't know, or too many");
			return;
		}
		presses[count++] = bits;
		at += length + (at[length] == ',');
	}
	for (uint32_t i = 0; i < count; i++) {
		if (!pad_send((PadPress){ .buttons = presses[i], .hold_ms = (uint16_t)hold, .gap_ms = (uint16_t)gap })) {
			answer_text(call->fd, 409, "too many presses are waiting");
			return;
		}
	}
	answer_text(call->fd, 200, "pressed");
}

static void serve_set(Call *call)
{
	uint32_t taken = 0;
	for (uint32_t i = 0; i < TUNES; i++) {
		uint32_t value;
		if (link_query_number(&call->request, tune_name((Tune)i), 0, UINT32_MAX, &value)) {
			if (!tune_set(tune_name((Tune)i), value)) {
				answer_text(call->fd, 422, "out of the setting's range");
				return;
			}
			app_log("link: %s is now %u", tune_name((Tune)i), (unsigned)value);
			taken++;
		}
	}
	answer_text(call->fd, taken ? 200 : 404, taken ? "set" : "no setting of that name");
}

static void serve_command(Call *call)
{
	char name[32];
	char value[96];
	if (!link_query(&call->request, "name", name, sizeof name))
		name[0] = 0;
	if (!link_query(&call->request, "value", value, sizeof value))
		value[0] = 0;
	const bool taken = name[0] && hook.command && hook.command(name, value);
	answer_text(call->fd, taken ? 200 : 404, taken ? "done" : "the app has no such command, or wouldn't take it");
}

static void serve_end(Call *call, LinkAsk what, const char *text)
{
	uint32_t force = 0;
	(void)link_query_number(&call->request, "force", 0, 1, &force);
	answer_text(call->fd, 200, text);
	if (force && what == LINK_ASKS_RELAUNCH) {
		(void)close(call->fd);
		call->fd = -1;
		// The kernel stops the Kinect's pictures when a title ends, but whether it then forgets the requests for them, whose
		// memory goes with the title, isn't known. So they are ended here if they can be.
		camera_go(CAMERA_OFF);
		for (uint32_t waited = 0; !camera_off() && waited < CAMERA_REST_MS; waited += 10)
			(void)xsdk_thread_sleep(10);
		guard_restart("asked to over the live link, at once");
		return;
	}
	ask(what);
}

// PUT /xex?size=<bytes>&sha256=<hex>: the new build itself.
static void serve_update(Call *call)
{
	char sha256[SHA256_HEX + 1];
	uint32_t size = 0;
	if (!link_query_number(&call->request, "size", 1, UINT32_MAX, &size) ||
		!link_query(&call->request, "sha256", sha256, sizeof sha256) || size != call->request.content_bytes) {
		answer_text(call->fd, 400, "PUT /xex?size=<bytes>&sha256=<hex>, with that many bytes");
		return;
	}
	static Update update;
	const char *wrong = update_begin(&update, size, sha256);
	if (wrong) {
		answer_text(call->fd, 422, wrong);
		return;
	}
	app_log("link: a new build of %u bytes is arriving", (unsigned)size);
	const struct timeval patience = { .tv_sec = BODY_SECONDS };
	(void)setsockopt(call->fd, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof patience);
	const double began = clock_seconds();
	if (call->request.expects_continue) {
		static const char go_on[] = "HTTP/1.1 100 Continue\r\n\r\n";
		(void)send_all(call->fd, go_on, sizeof go_on - 1);
	}
	const uint8_t *bytes = NULL;
	size_t count;
	while (!wrong && (count = next_body(call, &bytes)) > 0)
		wrong = update_add(&update, bytes, count);
	bool kept = false;
	if (wrong)
		update_abandon(&update);
	else
		wrong = update_finish(&update, &new_image, &kept);
	if (wrong) {
		char why[160];
		if (call->body_left > 0)
			(void)put(why, sizeof why, "%s: %u of %u after %.1f s, errno %d", wrong, (unsigned)(size - call->body_left),
				(unsigned)size, clock_seconds() - began, call->broke);
		else
			(void)put(why, sizeof why, "%s", wrong);
		app_log("link: the new build isn't taken: %s", why);
		answer_text(call->fd, 422, why);
		return;
	}
	char text[128];
	(void)put(text, sizeof text, "in place as %s after %.1f s; starting it%s", new_image, clock_seconds() - began,
		kept ? "" : " (the build before it couldn't be kept)");
	answer_text(call->fd, 200, text);
	ask(LINK_ASKS_UPDATE);
}

// Requests ----------------------------------------------------------------------------------------------------------

static const char HELP[] =
	"HealthCoach360's live link\n"
	"GET  /state                       what the app is doing, as JSON\n"
	"GET  /log[?from=<byte>|tail=<n>]  its log; X-Next says where it ended\n"
	"GET  /screen[?step=2]             the picture, as a .bmp\n"
	"GET  /files, /file?name=<name>    the files beside the app\n"
	"GET  /camera?what=depth|colour     what the Kinect sees, as a .bmp; depth-raw, colour-raw: as sent\n"
	"GET  /trace[?since=<ms>]          the Kinect's accelerometer, as CSV\n"
	"POST /press?buttons=a,down,lb+rb  presses buttons in turn; &hold=<ms>&gap=<ms>\n"
	"POST /set?speed=<n>&tilt_hz=<n>   changes a setting for this run\n"
	"POST /do?name=<name>&value=<v>    a command of the app's own\n"
	"PUT  /xex?size=<n>&sha256=<hex>   a new build, which it starts\n"
	"POST /relaunch[?force=1], /exit   starts the app again, or ends it\n"
	"POST /try?what=fault|stall        tries the guard\n";

typedef struct {
	const char *method;
	const char *path;
	void (*serve)(Call *call);
} Route;

static void serve_help(Call *call)
{
	(void)answer(call->fd, 200, "text/plain; charset=utf-8", HELP, sizeof HELP - 1);
}

static void serve_relaunch(Call *call)
{
	serve_end(call, LINK_ASKS_RELAUNCH, "starting again");
}

static void serve_exit(Call *call)
{
	serve_end(call, LINK_ASKS_EXIT, "ending");
}

static void serve_try(Call *call)
{
	char what[8];
	if (!link_query(&call->request, "what", what, sizeof what))
		what[0] = 0;
	if (strcmp(what, "fault") == 0)
		serve_end(call, LINK_ASKS_FAULT, "faulting");
	else if (strcmp(what, "stall") == 0)
		serve_end(call, LINK_ASKS_STALL, "standing still");
	else
		answer_text(call->fd, 400, "what=fault or what=stall");
}

static const Route routes[] = {
	{ "GET", "/", serve_help },
	{ "GET", "/state", serve_state },
	{ "GET", "/log", serve_log },
	{ "GET", "/screen", serve_screen },
	{ "GET", "/files", serve_files },
	{ "GET", "/file", serve_one_file },
	{ "GET", "/camera", serve_camera },
	{ "GET", "/trace", serve_trace },
	{ "POST", "/press", serve_press },
	{ "POST", "/set", serve_set },
	{ "POST", "/do", serve_command },
	{ "PUT", "/xex", serve_update },
	{ "POST", "/relaunch", serve_relaunch },
	{ "POST", "/exit", serve_exit },
	{ "POST", "/try", serve_try },
};

static void serve(Call *call)
{
	bool path_known = false;
	for (uint32_t i = 0; i < sizeof routes / sizeof routes[0]; i++) {
		if (strcmp(routes[i].path, call->request.path) != 0)
			continue;
		path_known = true;
		if (strcmp(routes[i].method, call->request.method) == 0) {
			routes[i].serve(call);
			return;
		}
	}
	answer_text(call->fd, path_known ? 405 : 404, path_known ? "not that way: see /" : "nothing there: see /");
}

static void count_request(bool good)
{
	pthread_mutex_lock(&lock);
	shared.requests += good;
	shared.refused += !good;
	if (good)
		shared.last_at = clock_seconds();
	const uint32_t refused = shared.refused;
	pthread_mutex_unlock(&lock);
	if (!good && refused <= REFUSALS_LOGGED)
		app_log("link: a request signed with another key was refused%s",
			refused == REFUSALS_LOGGED ? "; further ones are only counted" : "");
}

// Reads one request's head, checks who asks, and serves it.
static void take_call(int fd)
{
	const struct timeval receive = { .tv_sec = RECEIVE_SECONDS };
	const struct timeval sending = { .tv_sec = SEND_SECONDS };
	const int buffer = RECEIVE_BUFFER;
	(void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &receive, sizeof receive);
	(void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &sending, sizeof sending);
	(void)setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &buffer, sizeof buffer);
	const double began = clock_seconds();
	size_t used = 0;
	size_t head_bytes = 0;
	while (head_bytes == 0) {
		const ssize_t got = used < sizeof head && clock_seconds() - began < HEAD_SECONDS
			? recv(fd, head + used, sizeof head - used, 0)
			: 0;
		if (got <= 0) {
			(void)close(fd);
			return;
		}
		used += (size_t)got;
		head_bytes = link_head_bytes(head, used);
	}
	static Call call;
	call = (Call){ .fd = fd, .early = head + head_bytes, .early_bytes = used - head_bytes };
	if (!link_parse(&call.request, head, head_bytes)) {
		answer_text(fd, 400, "that isn't a request this takes");
	} else {
		call.body_left = call.request.content_bytes;
		const LinkSignIn who = link_sign_in(&nonces, &call.request, USER, REALM, key, clock_seconds());
		if (who == LINK_SIGN_IN_GOOD) {
			count_request(true);
			serve(&call);
		} else {
			if (who == LINK_SIGN_IN_WRONG)
				count_request(false);
			answer_sign_in(fd, who == LINK_SIGN_IN_STALE);
		}
	}
	if (call.fd < 0)
		return;
	// What is left of the body is read and dropped, a little of it, as closing on unread bytes can take the answer
	// back; then the other side closes first.
	(void)shutdown(fd, SHUT_WR);
	const struct timeval soon = { .tv_usec = 300000 };
	(void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &soon, sizeof soon);
	for (uint32_t i = 0; i < 16 && recv(fd, work, sizeof work, 0) > 0; i++)
		;
	(void)close(fd);
}

static int listen_here(void)
{
	const int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	const struct sockaddr_in any = {
		.sin_family = AF_INET, .sin_port = htons(LINK_PORT), .sin_addr = { htonl(INADDR_ANY) }
	};
	// A run started by the one before it finds that one's connections still winding down.
	const int reuse = 1;
	(void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse);
	if (bind(fd, (const struct sockaddr *)&any, sizeof any) != 0 || listen(fd, BACKLOG) != 0) {
		const int error = errno;
		(void)close(fd);
		errno = error;
		return -1;
	}
	return fd;
}

// The console's address as text, once XAM has one.
static bool find_address(void)
{
	struct in_addr address;
	if (xsdk_net_address(&address) != 0)
		return false;
	char text[INET_ADDRSTRLEN];
	if (!inet_ntop(AF_INET, &address, text, sizeof text))
		return false;
	pthread_mutex_lock(&lock);
	const bool changed = strcmp(shared.address, text) != 0;
	(void)put(shared.address, sizeof shared.address, "%s", text);
	pthread_mutex_unlock(&lock);
	if (changed)
		app_log("link: listening at port %u of the console's own address", (unsigned)LINK_PORT);
	return true;
}

static void set_listening(bool listening)
{
	pthread_mutex_lock(&lock);
	shared.listening = listening;
	pthread_mutex_unlock(&lock);
}

static void *serve_all(void *context)
{
	(void)context;
	threads_move(THREAD_LINK, "the live link's");
	int listener = -1;
	bool told = false;
	double address_at = 0.0;
	while (!stop) {
		if (listener < 0) {
			listener = listen_here();
			if (listener < 0) {
				if (!told)
					app_log("link: can't listen yet: errno %d; trying again each second", errno);
				told = true;
				(void)xsdk_thread_sleep(RETRY_MS);
				continue;
			}
			set_listening(true);
		}
		if (clock_seconds() >= address_at)
			address_at = clock_seconds() + (find_address() ? 30.0 : 1.0);
		struct pollfd waiting = { .fd = listener, .events = POLLIN };
		const int ready = poll(&waiting, 1, LOOK_MS);
		if (ready == 0)
			continue;
		struct sockaddr_in from = { .sin_family = AF_INET };
		socklen_t from_bytes = sizeof from;
		const int fd = ready > 0 ? accept(listener, (struct sockaddr *)&from, &from_bytes) : -1;
		if (fd < 0) {
			// The cable was pulled, or XAM's network went: listen afresh.
			app_log("link: poll or accept failed: errno %d; listening afresh", errno);
			(void)close(listener);
			listener = -1;
			set_listening(false);
			(void)xsdk_thread_sleep(RETRY_MS);
			continue;
		}
		if (link_address_private(ntohl(from.sin_addr.s_addr)))
			take_call(fd);
		else
			(void)close(fd);
	}
	if (listener >= 0)
		(void)close(listener);
	set_listening(false);
	ended = 1;
	return NULL;
}

// The key beside the .xex: one line of printable characters.
static bool read_key(void)
{
	size_t bytes = 0;
	uint8_t *const file = files_read(KEY_PATH, 1024, &bytes);
	if (!file) {
		app_log("link: off, as there is no %s beside the app (mac/live.sh setup puts one there)", KEY_PATH);
		return false;
	}
	size_t length = 0;
	while (length < bytes && file[length] > ' ' && file[length] < 0x7F)
		length++;
	const bool good = length >= LINK_KEY_MIN && length < sizeof key;
	if (good) {
		memcpy(key, file, length);
		key[length] = 0;
	} else {
		app_log("link: off, as %s holds no key of %d to %d characters", KEY_PATH, LINK_KEY_MIN, LINK_KEY_MAX - 1);
	}
	memset(file, 0, bytes);
	free(file);
	return good;
}

void link_start(const char *build, const LinkHooks *hooks)
{
	this_build = build;
	hook = *hooks;
	if (!read_key())
		return;
	running = pthread_create(&thread, NULL, serve_all, NULL) == 0;
	if (!running)
		app_log("link: pthread_create failed");
	pthread_mutex_lock(&lock);
	shared.on = running;
	pthread_mutex_unlock(&lock);
}

void link_stop(void)
{
	if (!running)
		return;
	stop = 1;
	for (uint32_t waited = 0; !ended && waited < 3000; waited += 10)
		(void)xsdk_thread_sleep(10);
	if (ended)
		(void)pthread_join(thread, NULL);
	else
		app_log("link: a request is still being served; its thread is left behind");
	running = false;
	LinkState state;
	link_read(&state);
	app_log("link: %u requests served, %u refused", (unsigned)state.requests, (unsigned)state.refused);
}

void link_read(LinkState *state)
{
	pthread_mutex_lock(&lock);
	*state = shared;
	pthread_mutex_unlock(&lock);
}

LinkAsk link_asked(void)
{
	return (LinkAsk)__atomic_exchange_n(&asked, (uint32_t)LINK_ASKS_NOTHING, __ATOMIC_ACQ_REL);
}

const char *link_image(void)
{
	return new_image;
}
