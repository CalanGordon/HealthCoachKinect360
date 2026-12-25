// Tests of the app's parts that need no console, run by GitHub's machine on every push (.github/workflows/build.yml),
// with the machine's own compiler. Each check says what it tried.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/aim.h"
#include "../src/lead.h"
#include "../src/app_log.h"
#include "../src/files.h"
#include "../src/guard.h"
#include "../src/link_proto.h"
#include "../src/pad.h"
#include "../src/put.h"
#include "../src/sha256.h"
#include "../src/tune.h"

static uint32_t good_count;
static uint32_t bad_count;

#define CHECK(what) check((what), #what, __FILE__, __LINE__)

static void check(bool good, const char *what, const char *file, int line)
{
	good_count += good;
	bad_count += !good;
	if (!good)
		printf("%s:%d: not so: %s\n", file, line, what);
}

static void test_sha256(void)
{
	char hex[SHA256_HEX];
	Sha256 hash;
	// FIPS 180-4's examples.
	sha256_start(&hash);
	sha256_end(&hash, hex);
	CHECK(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
	sha256_start(&hash);
	sha256_add(&hash, "abc", 3);
	sha256_end(&hash, hex);
	CHECK(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
	sha256_start(&hash);
	for (uint32_t i = 0; i < 1000000; i += 7) {
		static const char letters[] = "aaaaaaa";
		sha256_add(&hash, letters, 1000000 - i < 7 ? 1000000 - i : 7);
	}
	sha256_end(&hash, hex);
	CHECK(strcmp(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") == 0);
}

// A request macOS's own curl 8.14.1 sent with --digest to a listener that had answered 401, on 2026-12-23.
static const char CURL_HEAD[] =
	"PUT /xex?size=11&sha256=abc HTTP/1.1\r\n"
	"Host: 127.0.0.1:48362\r\n"
	"Authorization: Digest username=\"coach\", realm=\"HealthCoach360\", "
	"nonce=\"7ypf/xlj9XXwfDPEoM4URrv/xwf94BcCAzFZH4GiTo0v\", uri=\"/xex?size=11&sha256=abc\", "
	"cnonce=\"EmOGFF1R+7IG6KBA\", nc=00000001, qop=auth, "
	"response=\"262ce0d791a481c8fe48e604323d331f1cd33cd8885ec9b88c175bd3d50c7458\", algorithm=SHA-256\r\n"
	"User-Agent: curl/8.14.1\r\n"
	"Accept: */*\r\n"
	"Content-Length: 11\r\n"
	"\r\n";
static const char CURL_NONCE[] = "7ypf/xlj9XXwfDPEoM4URrv/xwf94BcCAzFZH4GiTo0v";

static LinkNonces nonces_with(const char *nonce, double made)
{
	LinkNonces nonces = { .next = 1 };
	(void)put(nonces.nonces[0].text, sizeof nonces.nonces[0].text, "%s", nonce);
	nonces.nonces[0].made = made;
	return nonces;
}

static void test_link_parse(void)
{
	LinkRequest request;
	const size_t bytes = sizeof CURL_HEAD - 1;
	CHECK(link_head_bytes(CURL_HEAD, bytes) == bytes);
	CHECK(link_head_bytes(CURL_HEAD, bytes - 1) == 0);
	CHECK(link_head_bytes("a", 1) == 0);
	CHECK(link_parse(&request, CURL_HEAD, bytes));
	CHECK(strcmp(request.method, "PUT") == 0);
	CHECK(strcmp(request.target, "/xex?size=11&sha256=abc") == 0);
	CHECK(strcmp(request.path, "/xex") == 0);
	CHECK(request.content_bytes == 11);
	CHECK(!request.expects_continue);
	uint32_t size = 0;
	char text[16];
	CHECK(link_query_number(&request, "size", 1, 100, &size) && size == 11);
	CHECK(!link_query_number(&request, "size", 12, 100, &size));
	CHECK(link_query(&request, "sha256", text, sizeof text) && strcmp(text, "abc") == 0);
	CHECK(!link_query(&request, "sha", text, sizeof text));
	CHECK(!link_query(&request, "sha256", text, 3));

	static const char *const taken[] = {
		"GET / HTTP/1.1\r\n\r\n",
		"GET /a?b=%41+c%2B HTTP/1.1\r\nExpect: 100-continue\r\n\r\n",
	};
	CHECK(link_parse(&request, taken[0], strlen(taken[0])) && strcmp(request.path, "/") == 0);
	CHECK(link_parse(&request, taken[1], strlen(taken[1])) && request.expects_continue);
	CHECK(link_query(&request, "b", text, sizeof text) && strcmp(text, "A c+") == 0);

	static const char *const refused[] = {
		"\r\n\r\n",
		"GET\r\n\r\n",
		"GET /\r\n\r\n",
		"GET / HTTP/2\r\n\r\n",
		"GET a HTTP/1.1\r\n\r\n",
		"TOOLONGAMETHOD / HTTP/1.1\r\n\r\n",
		"GET / HTTP/1.1\r\nno colon\r\n\r\n",
		"GET / HTTP/1.1\r\nContent-Length: -1\r\n\r\n",
		"GET / HTTP/1.1\r\nContent-Length: 99999999999\r\n\r\n",
		"PUT / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n",
		"GET / HTTP/1.1\r\nAuthorization: a\r\nAuthorization: b\r\n\r\n",
	};
	for (uint32_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
		if (link_parse(&request, refused[i], strlen(refused[i])))
			printf("taken, and shouldn't be: %s", refused[i]);
		CHECK(!link_parse(&request, refused[i], strlen(refused[i])));
	}
	static const char *const bad_escapes[] = { "GET /?a=% HTTP/1.1\r\n\r\n", "GET /?a=%4 HTTP/1.1\r\n\r\n",
		"GET /?a=%zz HTTP/1.1\r\n\r\n", "GET /?a=%00 HTTP/1.1\r\n\r\n" };
	for (uint32_t i = 0; i < sizeof bad_escapes / sizeof bad_escapes[0]; i++) {
		CHECK(link_parse(&request, bad_escapes[i], strlen(bad_escapes[i])));
		CHECK(!link_query(&request, "a", text, sizeof text));
	}
}

static void test_link_sign_in(void)
{
	LinkRequest request;
	CHECK(link_parse(&request, CURL_HEAD, sizeof CURL_HEAD - 1));
	LinkNonces nonces = nonces_with(CURL_NONCE, 100.0);
	CHECK(link_sign_in(&nonces, &request, "coach", "HealthCoach360", "another-key", 101.0) == LINK_SIGN_IN_WRONG);
	CHECK(link_sign_in(&nonces, &request, "someone", "HealthCoach360", "not-a-real-key", 101.0) == LINK_SIGN_IN_WRONG);
	CHECK(link_sign_in(&nonces, &request, "coach", "HealthCoach360", "not-a-real-key", 101.0) == LINK_SIGN_IN_GOOD);
	// The same request again is a replay.
	CHECK(link_sign_in(&nonces, &request, "coach", "HealthCoach360", "not-a-real-key", 101.0) == LINK_SIGN_IN_STALE);
	// Too old, or a number this console never gave out.
	nonces = nonces_with(CURL_NONCE, 100.0);
	CHECK(link_sign_in(&nonces, &request, "coach", "HealthCoach360", "not-a-real-key", 100.0 + LINK_NONCE_SECONDS + 1.0) ==
		LINK_SIGN_IN_STALE);
	LinkNonces none = { .next = 0 };
	CHECK(link_sign_in(&none, &request, "coach", "HealthCoach360", "not-a-real-key", 1.0) == LINK_SIGN_IN_STALE);
	// Signed for one address, sent to another: a build's size and hash can't be changed on the way.
	nonces = nonces_with(CURL_NONCE, 100.0);
	LinkRequest changed = request;
	(void)put(changed.target, sizeof changed.target, "/xex?size=12&sha256=abc");
	CHECK(link_sign_in(&nonces, &changed, "coach", "HealthCoach360", "not-a-real-key", 101.0) == LINK_SIGN_IN_WRONG);
	changed = request;
	(void)put(changed.method, sizeof changed.method, "GET");
	CHECK(link_sign_in(&nonces, &changed, "coach", "HealthCoach360", "not-a-real-key", 101.0) == LINK_SIGN_IN_WRONG);
	changed = request;
	changed.authorization[0] = 0;
	CHECK(link_sign_in(&nonces, &changed, "coach", "HealthCoach360", "not-a-real-key", 101.0) == LINK_SIGN_IN_NONE);
	(void)put(changed.authorization, sizeof changed.authorization, "Basic Y29hY2g6bm90LWEtcmVhbC1rZXk=");
	CHECK(link_sign_in(&nonces, &changed, "coach", "HealthCoach360", "not-a-real-key", 101.0) == LINK_SIGN_IN_WRONG);
	// Headers cut anywhere are refused, not read past.
	for (size_t length = 0; length < strlen(request.authorization); length++) {
		changed = request;
		changed.authorization[length] = 0;
		CHECK(link_sign_in(&nonces, &changed, "coach", "HealthCoach360", "not-a-real-key", 101.0) != LINK_SIGN_IN_GOOD);
	}

	uint8_t random[LINK_NONCE_BYTES];
	for (uint32_t i = 0; i < sizeof random; i++)
		random[i] = (uint8_t)(i * 11);
	char text[LINK_NONCE_TEXT];
	LinkNonces made = { .next = LINK_NONCES - 1 };
	link_nonce_make(&made, random, 5.0, text);
	CHECK(strcmp(text, "000b16212c37424d58636e79848f9aa5b0bbc6d1dce7f2fd") == 0);
	CHECK(made.next == 0 && strcmp(made.nonces[LINK_NONCES - 1].text, text) == 0);
}

static void test_link_words(void)
{
	CHECK(link_address_private(0xC0A80132));
	CHECK(link_address_private(0x0A000001) && link_address_private(0xAC1F0001) && link_address_private(0xA9FE0001));
	CHECK(!link_address_private(0x08080808) && !link_address_private(0xAC200001) && !link_address_private(0xC0A90001));
	CHECK(link_file_allowed("default.log") && link_file_allowed("guard_1.dat"));
	CHECK(!link_file_allowed("link.key") && !link_file_allowed("LINK.KEY") && !link_file_allowed("link.key.part"));
	CHECK(!link_file_allowed("") && !link_file_allowed("..") && !link_file_allowed("a/b") && !link_file_allowed("a\\b"));
	CHECK(!link_file_allowed("hdd:") && !link_file_allowed("a b"));
	CHECK(link_buttons("a", 1) == PAD_A && link_buttons("UP", 2) == PAD_UP);
	CHECK(link_buttons("lb+rb", 5) == (PAD_LB | PAD_RB));
	CHECK(link_buttons("q", 1) == 0 && link_buttons("", 0) == 0 && link_buttons("a+", 2) == PAD_A);
	CHECK(link_buttons("+a", 2) == 0);
}

static void test_guard(void)
{
	CHECK(guard_judge(GUARD_DRAW, 1.0, false, false) == GUARD_WAIT);
	CHECK(guard_judge(GUARD_DRAW, 3.5, false, false) == GUARD_SAY);
	CHECK(guard_judge(GUARD_DRAW, 3.5, false, true) == GUARD_WAIT);
	CHECK(guard_judge(GUARD_DRAW, 10.5, false, true) == GUARD_RESTART);
	// Never under the Guide.
	CHECK(guard_judge(GUARD_DRAW, 500.0, true, true) == GUARD_WAIT);
	CHECK(guard_judge(GUARD_STARTING, 500.0, false, true) == GUARD_WAIT);
	CHECK(guard_judge(GUARD_LEAVING, GUARD_LEAVE_END_SECONDS + 1.0, false, true) == GUARD_END);
	CHECK(guard_judge(GUARD_ENDED, 500.0, false, false) == GUARD_WAIT);
	CHECK(guard_fault_fatal(0xC0000005, 0x82001000) && !guard_fault_fatal(0xC0000005, 0x80001000));
	CHECK(!guard_fault_fatal(0x40010006, 0x82001000));
	CHECK(guard_restarts_next(2, 5.0) == 3 && guard_restarts_next(2, GUARD_LASTING_SECONDS) == 1);
	CHECK(!guard_settled(5.0, 5000) && !guard_settled(60.0, 10) && guard_settled(60.0, 3000));
	CHECK(!guard_give_up(1, true) && !guard_give_up(2, true) && guard_give_up(3, true) && !guard_give_up(9, false));

	static GuardCarry carry;
	static GuardCarry read;
	carry.kind = CARRY_STOPPED;
	carry.caller_count = 2;
	carry.callers[0] = 0x82001234;
	carry.callers[1] = 0x82005678;
	(void)put(carry.reason, sizeof carry.reason, "a test");
	(void)put(carry.build, sizeof carry.build, "abc");
	guard_carry_seal(&carry);
	CHECK(guard_carry_read(&read, &carry, sizeof carry) && strcmp(read.reason, "a test") == 0);
	char line[GUARD_LINE_MAX];
	CHECK(guard_carry_describe(line, sizeof line, &read) > 0 && strstr(line, "a test"));
	CHECK(guard_carry_callers(line, sizeof line, &read) > 0 && strcmp(line, "called from 82001234 82005678") == 0);
	CHECK(!guard_carry_read(&read, &carry, sizeof carry - 1));
	carry.restarts++;
	CHECK(!guard_carry_read(&read, &carry, sizeof carry));

	GuardTrial trial = { .starts = 2 };
	GuardTrial trial_read;
	(void)put(trial.build, sizeof trial.build, "abc");
	guard_trial_seal(&trial);
	CHECK(guard_trial_read(&trial_read, &trial, sizeof trial) && trial_read.starts == 2);
	trial.build[0] = 'x';
	CHECK(!guard_trial_read(&trial_read, &trial, sizeof trial));
}

static void test_pad(void)
{
	static PadState state;
	Pad pad;
	PadRaw raw = { .buttons = PAD_B, .connected = true };
	// B is held as the app starts: it counts only once it has been let go.
	pad_step(&state, &raw, false, 0.0, &pad);
	CHECK(pad.pressed == 0 && pad.connected);
	raw.buttons = 0;
	pad_step(&state, &raw, false, 0.1, &pad);
	raw.buttons = PAD_B;
	pad_step(&state, &raw, false, 0.2, &pad);
	CHECK(pad.pressed == PAD_B && pad.down == PAD_B);
	pad_step(&state, &raw, false, 0.3, &pad);
	CHECK(pad.pressed == 0 && pad.down == PAD_B);
	raw.buttons = 0;
	pad_step(&state, &raw, false, 0.4, &pad);
	CHECK(pad.released == PAD_B && pad.down == 0);
	// The B that closes the Guide doesn't count either.
	raw.buttons = PAD_B;
	pad_step(&state, &raw, true, 0.5, &pad);
	CHECK(pad.pressed == 0);
	pad_step(&state, &raw, false, 0.6, &pad);
	CHECK(pad.pressed == 0 && pad.down == 0);
	raw.buttons = 0;
	pad_step(&state, &raw, false, 0.7, &pad);
	// A direction held repeats; the stick is one too.
	raw.left_y = -30000;
	uint32_t steps = 0;
	for (uint32_t i = 0; i < 60; i++) {
		pad_step(&state, &raw, false, 1.0 + i / 60.0, &pad);
		steps += pad.repeated == PAD_DOWN;
	}
	CHECK(steps == 6);
	raw.left_y = 0;
	pad_step(&state, &raw, false, 2.1, &pad);
	// The link's presses: held, let go, then the next.
	CHECK(pad_queue(&state, (PadPress){ .buttons = PAD_A, .hold_ms = 100, .gap_ms = 100 }));
	CHECK(pad_queue(&state, (PadPress){ .buttons = PAD_A, .hold_ms = 100, .gap_ms = 100 }));
	uint32_t pressed = 0;
	uint32_t released = 0;
	for (uint32_t i = 0; i < 60; i++) {
		// The Guide opens between the two presses and holds the second up.
		pad_step(&state, &raw, i >= 12 && i < 30, 3.0 + i / 60.0, &pad);
		pressed += pad.pressed == PAD_A;
		released += pad.released == PAD_A;
		CHECK(!pad.pressed || pad.from_link);
		if (i == 29)
			CHECK(pressed == 1 && released == 1);
	}
	CHECK(pressed == 2 && released == 2 && state.count == 0);
	for (uint32_t i = 0; i < PAD_QUEUE; i++)
		CHECK(pad_queue(&state, (PadPress){ .buttons = PAD_X }));
	CHECK(!pad_queue(&state, (PadPress){ .buttons = PAD_X }));
}

static void test_files(void)
{
	static const char path[] = "host_test.tmp";
	static const char copy[] = "host_test_copy.tmp";
	size_t bytes = 0;
	CHECK(files_keep(path, "hello", 5) && files_there(path));
	CHECK(files_copy(path, copy));
	uint8_t *const back = files_read(copy, 100, &bytes);
	CHECK(back && bytes == 5 && memcmp(back, "hello", 5) == 0);
	free(back);
	CHECK(!files_read(copy, 4, &bytes));
	CHECK(!files_copy("not there", copy));
	CHECK(remove(path) == 0 && remove(copy) == 0 && !files_there(path));
}

static void test_words(void)
{
	char text[8];
	CHECK(put(text, sizeof text, "%s", "0123456789") == 7 && strcmp(text, "0123456") == 0);
	size_t used = put(text, sizeof text, "ab");
	used = put_more(text, sizeof text, used, "%d", 12);
	CHECK(used == 4 && strcmp(text, "ab12") == 0);
	CHECK(put_more(text, sizeof text, used, "%s", "too long") == 7 && strcmp(text, "ab12too") == 0);
	CHECK(tune_set("speed", 5) && tune(TUNE_SPEED) == 5 && !tune_set("speed", 1000) && !tune_set("nothing", 1));
	CHECK(tune_set("speed", 1));
}

// The camera starts with the app if it is wanted, and a start that stops the console isn't made twice.
static void test_lead(void)
{
	Lead lead = { .going = false };
	CHECK(lead_next(&lead, false, true) == LEAD_NOTHING && lead_next(&lead, true, false) == LEAD_NOTHING);
	CHECK(lead_next(&lead, true, true) == LEAD_START && lead_next(&lead, true, true) == LEAD_NOTHING);
	// Pulled out and put back, it isn't started from here again: its own thread does that.
	CHECK(lead_next(&lead, true, false) == LEAD_NOTHING && lead_next(&lead, true, true) == LEAD_NOTHING);
	CHECK(lead_next(&lead, false, true) == LEAD_STOP && lead_next(&lead, false, true) == LEAD_NOTHING);
	CHECK(lead_next(&lead, true, true) == LEAD_START && lead_next(&lead, true, true) == LEAD_NOTHING);
	// It is stopped with the sensor out, too, and isn't started again before that is back.
	CHECK(lead_next(&lead, false, false) == LEAD_STOP && lead_next(&lead, true, false) == LEAD_NOTHING);
	CHECK(lead_next(&lead, true, true) == LEAD_START);
}

// Whether the coach is told this for each second from the one to the other, both of them included.
static bool tells(Lead *lead, LeadCamera camera, double from, double to, CoachCamera what)
{
	for (double now = from; now <= to; now += 1.0) {
		camera.now = now;
		if (lead_tell(lead, &camera) != what)
			return false;
	}
	return true;
}

// The app begins with the camera on in the settings and a sensor that has long been ready, on a console that has been on for an hour.
static void test_lead_begins(void)
{
	Lead lead = { .going = false };
	LeadCamera camera = { .wanted = true, .ready = true, .answers = true };
	CHECK(tells(&lead, camera, 3600.0, 3605.0, COACH_CAMERA_STARTING) && lead_next(&lead, true, true) == LEAD_START);
	camera.asked = true;
	CHECK(tells(&lead, camera, 3606.0, 3640.0, COACH_CAMERA_STARTING) && tells(&lead, camera, 3641.0, 3700.0, COACH_CAMERA_SILENT));
	// A kernel without the call, or a thread that never came to be: that isn't put down to the settings.
	lead = (Lead){ .going = false };
	camera.asked = false;
	camera.answers = false;
	CHECK(tells(&lead, camera, 3600.0, 3605.0, COACH_CAMERA_SILENT) && lead_next(&lead, true, true) == LEAD_START);
	camera.asked = true;
	CHECK(tells(&lead, camera, 3606.0, 3700.0, COACH_CAMERA_SILENT));
}

// What the coach is told while no picture comes, as it stands in a home's evening.
static void test_lead_tell(void)
{
	Lead lead = { .going = false };
	LeadCamera camera = { .ready = true, .answers = true };
	CHECK(tells(&lead, camera, 100.0, 200.0, COACH_CAMERA_OFF));
	// Turned on in the settings, it is starting from the first frame on, and until its pictures say something: 5 s after the start.
	camera.wanted = true;
	CHECK(tells(&lead, camera, 201.0, 201.0, COACH_CAMERA_STARTING) && lead_next(&lead, true, true) == LEAD_START);
	camera.asked = true;
	CHECK(tells(&lead, camera, 202.0, 204.0, COACH_CAMERA_STARTING));
	camera.sends = true;
	camera.open = true;
	CHECK(tells(&lead, camera, 205.0, 206.0, COACH_CAMERA_STARTING));
	// The first picture is counted a moment before what was made of it is there.
	camera.pictures = 2;
	CHECK(tells(&lead, camera, 207.0, 207.0, COACH_CAMERA_STARTING));
	camera.seen = true;
	camera.pictures = LEAD_FIRST_PICTURES - 1;
	CHECK(tells(&lead, camera, 208.0, 216.0, COACH_CAMERA_STARTING));
	// From then on one that says nothing isn't put down to that any longer, for however long it goes on.
	camera.pictures = LEAD_FIRST_PICTURES;
	CHECK(tells(&lead, camera, 217.0, 900.0, COACH_CAMERA_STOPPED));

	// They stop: for a while they may come back.
	camera.seen = false;
	CHECK(tells(&lead, camera, 901.0, 940.0, COACH_CAMERA_STOPPED) && tells(&lead, camera, 941.0, 990.0, COACH_CAMERA_SILENT));
	camera.seen = true;
	CHECK(tells(&lead, camera, 991.0, 1000.0, COACH_CAMERA_STOPPED));
	// The sensor is pulled out for some minutes, and then warms up and is started again by the camera's own thread. The pictures of
	// the start before are still counted, but it isn't open yet.
	camera.seen = false;
	camera.ready = false;
	camera.open = false;
	camera.sends = false;
	CHECK(tells(&lead, camera, 1001.0, 1300.0, COACH_CAMERA_STARTING));
	camera.ready = true;
	CHECK(tells(&lead, camera, 1301.0, 1340.0, COACH_CAMERA_STARTING) && tells(&lead, camera, 1341.0, 1342.0, COACH_CAMERA_SILENT));

	// Turned off, it is stopping until it has come to rest, and then off; and turned on again, starting, not stopped.
	camera.wanted = false;
	CHECK(lead_next(&lead, false, true) == LEAD_STOP);
	camera.asked = false;
	camera.sends = true;
	camera.stops = true;
	CHECK(tells(&lead, camera, 1343.0, 1346.0, COACH_CAMERA_STOPPING));
	camera.sends = false;
	camera.stops = false;
	CHECK(tells(&lead, camera, 1347.0, 1400.0, COACH_CAMERA_OFF));
	camera.wanted = true;
	CHECK(tells(&lead, camera, 1401.0, 1401.0, COACH_CAMERA_STARTING) && lead_next(&lead, true, true) == LEAD_START);
	camera.asked = true;
	camera.pictures = 9000;
	CHECK(tells(&lead, camera, 1402.0, 1440.0, COACH_CAMERA_STARTING) && tells(&lead, camera, 1441.0, 1443.0, COACH_CAMERA_SILENT));
	camera.open = true;
	camera.pictures = 40;
	camera.seen = true;
	CHECK(tells(&lead, camera, 1444.0, 1445.0, COACH_CAMERA_STARTING));

	// Stopped over the link since, it is off, though the settings want it; and one that is only being tried isn't.
	camera.asked = false;
	camera.open = false;
	camera.sends = false;
	camera.seen = false;
	CHECK(tells(&lead, camera, 1446.0, 1500.0, COACH_CAMERA_OFF));
	camera.sends = true;
	CHECK(tells(&lead, camera, 1501.0, 1600.0, COACH_CAMERA_IDLE));
	// A kernel that has no such call, or never came back from one, doesn't answer; but nobody asks while it is off.
	camera.answers = false;
	camera.sends = false;
	CHECK(tells(&lead, camera, 1601.0, 1601.0, COACH_CAMERA_OFF));
	camera.asked = true;
	CHECK(tells(&lead, camera, 1602.0, 1603.0, COACH_CAMERA_SILENT));
	// One that is turned off while the kernel keeps its thread never comes to rest; and turned on again it is no nearer to a start.
	camera.wanted = false;
	CHECK(lead_next(&lead, false, true) == LEAD_STOP);
	camera.asked = false;
	camera.stops = true;
	CHECK(tells(&lead, camera, 1604.0, 1700.0, COACH_CAMERA_SILENT));
	camera.wanted = true;
	camera.stops = false;
	CHECK(tells(&lead, camera, 1701.0, 1702.0, COACH_CAMERA_SILENT) && lead_next(&lead, true, true) == LEAD_START);
}

// Told over the link to start and to go no further, it is starting, and then it is on.
static void test_lead_link(void)
{
	Lead lead = { .going = false };
	LeadCamera camera = { .ready = true, .answers = true };
	CHECK(tells(&lead, camera, 100.0, 110.0, COACH_CAMERA_OFF));
	camera.starts = true;
	CHECK(tells(&lead, camera, 111.0, 130.0, COACH_CAMERA_STARTING));
	camera.answers = false;
	CHECK(tells(&lead, camera, 131.0, 140.0, COACH_CAMERA_SILENT));
	camera.answers = true;
	camera.sends = true;
	CHECK(tells(&lead, camera, 141.0, 142.0, COACH_CAMERA_IDLE));
	camera.starts = false;
	CHECK(tells(&lead, camera, 143.0, 200.0, COACH_CAMERA_IDLE));
	// Told to rest while it was still being started.
	camera = (LeadCamera){ .ready = true, .answers = true, .stops = true, .starts = true };
	CHECK(tells(&lead, camera, 201.0, 220.0, COACH_CAMERA_STOPPING));
}

// The Kinect's motor gets no more to do than its maker allows.
static void test_aim(void)
{
	Aim aim = { .moves = 0 };
	int32_t degrees = 99;
	CHECK(!aim_due(&aim, 5.0, &degrees) && degrees == 99);
	aim_at(&aim, 40);
	CHECK(aim_due(&aim, 5.0, &degrees) && degrees == 27);
	CHECK(!aim_due(&aim, 9.0, &degrees));
	// The last of several wishes counts, a second after the move before.
	aim_at(&aim, -5);
	aim_at(&aim, -90);
	CHECK(aim_due(&aim, 9.0, &degrees) && degrees == -27);
	aim_at(&aim, 3);
	CHECK(!aim_due(&aim, 9.5, &degrees) && !aim_due(&aim, 10.0, &degrees));
	CHECK(aim_due(&aim, 10.3, &degrees) && degrees == 3);
	// Fifteen without a rest, then none for 20 s, in which wishes wait.
	aim = (Aim){ .moves = 0 };
	uint32_t moves = 0;
	double last = 0.0;
	double longest = 0.0;
	uint32_t before_rest = 0;
	for (double now = 100.0; now < 160.0; now += 0.05) {
		aim_at(&aim, (int32_t)(moves % 20));
		if (!aim_due(&aim, now, &degrees))
			continue;
		if (moves && now - last > longest) {
			longest = now - last;
			before_rest = moves;
		}
		CHECK(!moves || now - last > 1.0);
		last = now;
		moves++;
	}
	CHECK(before_rest == 15 && longest >= 20.0 && longest < 20.2);
	CHECK(moves > 25 && moves < 32);
}

int main(void)
{
	test_lead();
	test_lead_begins();
	test_lead_tell();
	test_lead_link();
	test_aim();
	test_sha256();
	test_link_parse();
	test_link_sign_in();
	test_link_words();
	test_guard();
	test_pad();
	test_files();
	test_words();
	printf("host tests: %u passed, %u failed\n", (unsigned)good_count, (unsigned)bad_count);
	return bad_count ? 1 : 0;
}
