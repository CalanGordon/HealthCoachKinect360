// What the kernel's own camera driver for the Kinect takes: one call, PsCamDeviceRequest, with a block of memory whose
// first word says what is asked. Games' Kinect library uses it for every picture it gets. No xsdk call in here.
//
// The blocks' shapes were worked out by the people who taught Xenia to answer them, and agree with one another where
// they overlap (read 2026-12-23). The first of them checked his against what kernel 2.0.17559, this console's, does:
//   github.com/davicarlos/kixenia         src/xenia/kernel/xboxkrnl/xboxkrnl_pscam.cc,
//                                         docs/kixenia/kinect/windows-runtime-1.8.md, sections 7 to 9
//   github.com/ryantimjohn/xenia-canary   branch kinect, docs/nui.md, "Frame transport", from Kinect Adventures; also in
//                                         github.com/orbz22/xenia-edge-kinect
//   github.com/xenia-canary/xenia-canary  pull request 1274, by knuckleslee, from Sonic Free Riders; also in
//                                         github.com/JacoMur05/kinect_DanceCentral
// Addresses are 32-bit words, as on the console, so that GitHub's machine can check the shapes too.

#ifndef APP_PSCAM_H
#define APP_PSCAM_H

#include <stddef.h>
#include <stdint.h>

enum {
	// Its number among xboxkrnl.exe's exports.
	PSCAM_ORDINAL = 0x30D,

	// What a block's first word asks for. START, STOP and READ are finished later, by a call of the block's routine;
	// the rest are answered by the time the call returns.
	PSCAM_STATE = 0,
	PSCAM_STOP = 2,
	PSCAM_READ = 5,
	PSCAM_COUNTS = 8,
	PSCAM_VERSION = 13,
	PSCAM_REGISTRATION = 14,
	PSCAM_DEPTH_TABLE = 24,
	PSCAM_TIMING = 25,
	PSCAM_START = 27,
	PSCAM_EVENT = 29,
	PSCAM_PACKED = 33,

	// What STATE answers: nothing there, sending pictures, or there and to be started. Anything else is on its way to one
	// of these: 5 is stopping, 8 waits for xam, 1 is in the games as "not there yet".
	PSCAM_ABSENT = 0,
	PSCAM_STREAMING = 2,
	PSCAM_READY = 4,

	// What START takes: 640 x 480 colour as the sensor sees it, a byte a place, or two bytes a place of YUV at half as
	// many pictures a second. Depth comes with either.
	PSCAM_COLOUR_BAYER = 1,
	PSCAM_COLOUR_YUV = 3,

	// Which picture a READ is for.
	PSCAM_COLOUR = 2,
	PSCAM_DEPTH = 4,

	// The room a depth READ gives, whether the picture comes packed or not, and what the pictures hold. A colour READ has
	// to give exactly its picture's room: the driver finishes it once that many bytes have come.
	PSCAM_DEPTH_ROOM = 0x96000,
	PSCAM_DEPTH_PACKED_BYTES = 0x67200,
	PSCAM_BAYER_BYTES = 0x4B000,
	PSCAM_YUV_BYTES = 0x96000,

	// How many entries DEPTH_TABLE wants, and the mode that leaves pictures as raw numbers; with any other the driver
	// makes millimetres of those it spreads.
	PSCAM_TABLE_ENTRIES = 0x2000,
	PSCAM_TABLE_RAW = 1,
};

// The begin of every block that is finished later.
typedef struct {
	uint32_t code;
	uint32_t unused[3];
	// The caller's own.
	uint32_t context;
	// Called as (block, status, bytes) once a request that answered STATUS_PENDING is finished.
	uint32_t routine;
} PscamHeader;
_Static_assert(sizeof(PscamHeader) == 0x18, "the driver's shape");

typedef struct {
	uint32_t code;
	uint32_t state;
	// The driver writes no further than the state; room in case it does.
	uint32_t spare[6];
} PscamState;

typedef struct {
	PscamHeader header;
	uint32_t unused;
	uint32_t colour;
} PscamStart;
_Static_assert(sizeof(PscamStart) == 0x20, "the driver's shape");

typedef struct {
	PscamHeader header;
	uint32_t unused;
	// 1 leaves depth pictures as the sensor sends them, 11 bits a place; 0 has the driver spread them to 16.
	uint32_t packed;
} PscamPacked;
_Static_assert(sizeof(PscamPacked) == 0x20, "the driver's shape");

// What the driver says of a picture.
typedef struct {
	uint32_t number;
	uint32_t unused;
	// Milliseconds, as two words so that nothing here wants a doubleword's place.
	uint32_t time_high;
	uint32_t time_low;
} PscamPicture;
_Static_assert(sizeof(PscamPicture) == 0x10, "the driver's shape");

typedef struct {
	PscamHeader header;
	uint32_t stream;
	// Physically contiguous memory.
	uint32_t buffer;
	uint32_t bytes;
	uint32_t unused;
	// A PscamPicture.
	uint32_t picture;
	uint8_t settings;
	uint8_t padding[3];
} PscamRead;
_Static_assert(sizeof(PscamRead) == 0x30, "the driver's shape");

// How many millimetres each raw depth stands for.
typedef struct {
	uint32_t code;
	uint32_t mode;
	// Big-endian 16-bit numbers, PSCAM_TABLE_ENTRIES of them.
	uint32_t table;
	uint32_t entries;
} PscamDepthTable;
_Static_assert(sizeof(PscamDepthTable) == 0x10, "the driver's shape");

typedef struct {
	uint32_t code;
	uint8_t major;
	uint8_t minor;
	uint8_t rest[18];
} PscamVersion;
_Static_assert(sizeof(PscamVersion) == 0x18, "the driver's shape");

// Microseconds from one picture to the next, among others.
typedef struct {
	uint32_t code;
	uint32_t depth_period;
	uint32_t unused_1[4];
	uint32_t colour_period;
	uint32_t unused_2[2];
	uint32_t sync;
	uint32_t unused_3[5];
} PscamTiming;
_Static_assert(sizeof(PscamTiming) == 0x3C, "the driver's shape");

// What became of the pictures, as the driver counts them: colour's, then depth's. No game asks for this, nor for the event
// below; it is here to see what is wrong when no picture comes.
typedef struct {
	uint32_t code;
	uint32_t unused_1[7];
	uint32_t given[2];
	uint32_t unused_2[9];
	uint32_t out_of_step;
	uint32_t unused_3[4];
	uint32_t failed[2];
	uint32_t unused_4[6];
	// Pictures that came while no READ was waiting; those begun in a READ's memory; and those that came to their end.
	uint32_t no_room[2];
	uint32_t begun[2];
	uint32_t unused_5[2];
	uint32_t ended[2];
} PscamCounts;
_Static_assert(offsetof(PscamCounts, given) == 0x20 && offsetof(PscamCounts, out_of_step) == 0x4C, "the driver's shape");
_Static_assert(offsetof(PscamCounts, failed) == 0x60 && offsetof(PscamCounts, no_room) == 0x80, "the driver's shape");
_Static_assert(sizeof(PscamCounts) == 0xA0, "the driver's shape");

// The last thing the driver heard from the sensor besides pictures: 0 for nothing, 0xC00000A3 in the first 5 s, 0xC000009D
// once it is gone.
typedef struct {
	uint32_t code;
	uint32_t event;
	uint32_t spare[6];
} PscamEvent;

// How the two cameras lie to each other, for colouring what the depth camera sees.
typedef struct {
	uint32_t code;
	uint32_t unused_1;
	uint32_t words[29];
	uint8_t unused_2[0x100C];
	double distance;
	double pixel_size;
	uint16_t width;
	uint16_t shift;
	uint32_t unused_3;
	double offset;
	double apart;
} PscamRegistration;
_Static_assert(offsetof(PscamRegistration, distance) == 0x1088, "the driver's shape");
_Static_assert(offsetof(PscamRegistration, offset) == 0x10A0, "the driver's shape");
_Static_assert(sizeof(PscamRegistration) == 0x10B0, "the driver's shape");

#endif
