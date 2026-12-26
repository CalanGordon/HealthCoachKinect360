#!/bin/sh
# tests/run.sh <folder with stb and Poppins> <folder for font.bin> <folder for the pictures>
#
# Makes the app's lettering, then builds and runs everything of the app that needs no console, all at the same time,
# on GitHub's machine (.github/workflows/build.yml): the tests, and the pictures of its exercises and screens.
set -eu

fetched=$(cd "$1" && pwd)
mkdir -p "$2" "$3"
assets=$(cd "$2" && pwd)
pictures=$(cd "$3" && pwd)
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

cc -std=gnu17 -O2 -w -I"$fetched" -o "$work/font" tools/font.c -lm
"$work/font" "$fetched/Poppins-Regular.ttf" "$fetched/Poppins-SemiBold.ttf" "$assets/font.bin"

# The machine has fewer processors than there are jobs. watch_test goes by the clock, so whatever only takes long makes way.
cc() {
	nice -n 10 cc "$@"
}
patiently() {
	nice -n 10 "$@"
}

flags="-std=gnu17 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all"
# The parts with no xsdk call in them.
parts="src/aim.c src/app_log.c src/files.c src/guard.c src/lead.c src/link_proto.c src/pad.c src/put.c src/sha256.c src/tune.c"
coach="src/coach.c src/draw.c src/figure.c src/font.c src/form.c src/mirror.c src/moves.c src/plan.c src/player.c src/pulse.c \
	src/put.c src/reps.c src/screens.c src/session.c src/sight.c src/stage.c src/store.c src/thud.c src/ui.c"
# What finds the player in the Kinect's pictures, and somebody drawn to be found.
eyes="src/depth.c src/follow.c src/outline.c src/touch.c"
# The player in their own colours.
hues="src/align.c src/colour.c src/skin.c"
drawn="src/film.c src/scene.c $hues"
font="src/font_data.S -Wa,-I,$assets"

host_test() {
	cc $flags -o "$work/host_test" tests/host_test.c $parts &&
		mkdir -p "$work/host" && (cd "$work/host" && "$work/host_test")
}
link_test() {
	cc $flags -Itests/host -pthread -o "$work/link_host" tests/link_host.c src/app_log.c src/files.c src/guard.c \
		src/link.c src/link_proto.c src/put.c src/sha256.c src/tune.c src/update.c src/colour.c src/depth.c -lm &&
		tests/link_test.sh "$work/link_host"
}
four_test() {
	cc $flags -o "$work/four_test" tests/four_test.c src/app_log.c src/touch.c -lm && "$work/four_test"
}
depth_test() {
	cc $flags -o "$work/depth_test" tests/depth_test.c src/app_log.c src/colour.c src/depth.c -lm &&
		"$work/depth_test"
}
camera_test() {
	# At fixed addresses, so that they fit in 32 bits as the console's do, and with the time and the threads in the hands of
	# the test (tests/driver.h). Whole pictures are made small here, minutes' worth, so that part is built as for the
	# console, which tests it too.
	cc -std=gnu17 -O3 -Wall -Wextra -Werror -fno-pie -c -o "$work/camera_depth.o" src/depth.c &&
		cc $flags -Itests/host -pthread -fno-pie -no-pie -Wl,--wrap=clock_gettime,--wrap=pthread_create -o "$work/camera_test" \
			tests/camera_test.c tests/driver.c src/app_log.c src/camera.c src/put.c "$work/camera_depth.o" -lm &&
		"$work/camera_test"
}
ears_test() {
	cc $flags -Itests/host -pthread -fno-pie -no-pie -o "$work/ears_test" tests/ears_test.c src/app_log.c src/claps.c \
		src/ears.c src/put.c src/tune.c -lm && "$work/ears_test"
}
# Hours of made-up sound at full speed, and minutes of it with the sanitizers.
claps_test() {
	noises="tests/claps_test.c tests/noises.c src/claps.c src/put.c src/synth.c"
	cc -std=gnu17 -O3 -fno-math-errno -ffinite-math-only -fno-signed-zeros -fno-trapping-math -Wall -Wextra -Werror \
		-o "$work/claps_test" $noises -lm && patiently "$work/claps_test" "${SHORTER:-1}" &&
		cc $flags -o "$work/claps_check" $noises -lm && patiently "$work/claps_check" 60 >"$work/claps_check.txt" ||
		{ cat "$work/claps_check.txt" 2>/dev/null; false; }
}
coach_test() {
	cc $flags -o "$work/coach_test" tests/coach_test.c $coach $eyes $font -lm &&
		mkdir -p "$work/coach" && (cd "$work/coach" && patiently "$work/coach_test")
}
play_test() {
	cc $flags -o "$work/play_test" tests/play_test.c $coach $eyes $drawn $font -lm && patiently "$work/play_test"
}
player_test() {
	cc $flags -o "$work/player_test" tests/player_test.c tests/picture.c $coach $eyes $drawn $font -lm &&
		patiently "$work/player_test"
}
room_test() {
	cc $flags -o "$work/room_test" tests/room_test.c src/scene.c src/colour.c $coach $eyes $font -lm &&
		patiently "$work/room_test"
}
reps_test() {
	cc $flags -o "$work/reps_test" tests/reps_test.c $coach $eyes $font -lm && patiently "$work/reps_test"
}
count_test() {
	fast_eyes count &&
		cc -std=gnu17 -O2 -Wall -Wextra -Werror -o "$work/count_test" tests/count_test.c src/film.c src/scene.c src/colour.c $coach $font \
			"$work/count_outline.o" "$work/count_follow.o" "$work/count_touch.o" "$work/count_depth.o" -lm &&
		patiently "$work/count_test" ${COUNTS:-}
}
sight_test() {
	cc $flags -o "$work/sight_test" tests/sight_test.c $coach $eyes $drawn $font -lm && patiently "$work/sight_test"
}
watch_test() {
	# In real time and with real threads, whose dealings with each other the thread sanitizer watches. It can't have the
	# machine lay out its memory at random.
	cc -std=gnu17 -O2 -g -Wall -Wextra -Werror -fsanitize=thread -Itests/host -pthread -o "$work/watch_test" \
		tests/watch_test.c src/player_watch.c src/app_log.c $coach $eyes $drawn $font -lm &&
		setarch "$(uname -m)" -R "$work/watch_test"
}
threads_test() {
	# So does this, and at fixed addresses, as for camera_test.
	cc -std=gnu17 -O2 -g -Wall -Wextra -Werror -fsanitize=thread -Itests/host -pthread -fno-pie -no-pie -o "$work/threads_test" \
		tests/threads_test.c src/app_log.c src/camera.c src/depth.c src/put.c -lm &&
		setarch "$(uname -m)" -R "$work/threads_test"
}
# The tracker at its full speed, through every exercise and through homes furnished at random; and through some of the exercises
# with the sanitizers.
fast_eyes() {
	for file in outline follow touch depth; do
		cc -std=gnu17 -O3 -fno-math-errno -ffinite-math-only -fno-signed-zeros -fno-trapping-math -Wall -Wextra -Werror \
			-c -o "$work/$1_$file.o" "src/$file.c" || return 1
	done
}
tracker="tests/body_test.c tests/picture.c src/app_log.c src/scene.c src/colour.c $coach $font"
body_test() {
	fast_eyes body &&
		cc -std=gnu17 -O2 -Wall -Wextra -Werror -pthread -isystem "$fetched" -o "$work/body_test" $tracker \
			"$work/body_outline.o" "$work/body_follow.o" "$work/body_touch.o" "$work/body_depth.o" -lm &&
		patiently "$work/body_test" "$pictures"
}
home_test() {
	fast_eyes home &&
		cc -std=gnu17 -O2 -Wall -Wextra -Werror -o "$work/home_test" tests/home_test.c src/scene.c src/colour.c $coach $font \
			"$work/home_outline.o" "$work/home_follow.o" "$work/home_touch.o" "$work/home_depth.o" -lm &&
		patiently "$work/home_test" "${HOMES:-100}"
}
body_check() {
	mkdir -p "$work/unseen" &&
		cc $flags -pthread -isystem "$fetched" -o "$work/body_check" $tracker $eyes -lm &&
		patiently "$work/body_check" "$work/unseen" 5
}
# The player's own colours at full speed, before many sensors, and before one with the sanitizers.
colours="tests/colour_test.c $drawn $eyes $coach $font"
colour_test() {
	cc -std=gnu17 -O3 -fno-math-errno -ffinite-math-only -fno-signed-zeros -fno-trapping-math -Wall -Wextra -Werror \
		-o "$work/colour_test" $colours -lm && patiently "$work/colour_test"
}
colour_check() {
	cc $flags -o "$work/colour_check" $colours -lm && patiently "$work/colour_check" 1
}
synth_test() {
	cc $flags -o "$work/synth_test" tests/synth_test.c src/synth.c src/put.c -lm && "$work/synth_test"
}
preview() {
	cc $flags -isystem "$fetched" -o "$work/preview" tests/preview.c tests/picture.c $coach $eyes $drawn $font -lm &&
		patiently "$work/preview" "$pictures"
}

jobs="host_test link_test four_test depth_test camera_test threads_test ears_test claps_test coach_test play_test reps_test count_test room_test player_test sight_test watch_test body_test home_test body_check colour_test colour_check synth_test preview"
for job in $jobs; do
	{ "$job" >"$work/$job.log" 2>&1 && : >"$work/$job.good"; } &
done
wait
# Those that failed last, where mac/watch-build.sh looks.
good=""
bad=""
for job in $jobs; do
	if [ -f "$work/$job.good" ]; then good="$good $job"; else bad="$bad $job"; fi
done
for job in $good $bad; do
	echo "== $job"
	cat "$work/$job.log"
done
if [ -n "$bad" ]; then
	echo "FAILED:$bad"
	exit 1
fi
echo "All passed"
