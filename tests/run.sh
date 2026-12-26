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
# What finds the player in the Kinect's pictures, the net's part of it with what that has learnt; and somebody drawn to be found.
sees="src/depth.c src/facing.c src/follow.c src/glance.c src/heads.c src/net.c src/outline.c src/think.c src/touch.c"
learnt="src/glance_data.S -Wa,-I,data"
eyes="$sees $learnt"
# A glance made of where the joints truly are, for whoever asks for that, in place of the net's.
pretend="tests/pretend.c -Wl,--wrap=glance_think"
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
# The console's own half of src/four.h and what goes by it, big-endian and by its instructions, on a processor of its kind that qemu
# plays: the sums by themselves; the net, with what it said where it learnt; how a camera's picture is made small; and the whole tracker, as
# the console's build has it, which must find there what it finds here. Each address is looked at, too.
power_test() {
	{ sudo apt-get update && sudo apt-get install -y qemu-user gcc-powerpc64-linux-gnu; } >"$work/power_apt.txt" 2>&1 ||
		{ tail -20 "$work/power_apt.txt"; return 1; }
	power="powerpc64-linux-gnu-gcc -mcpu=cell -DFOUR_NO_LVLX -DFOUR_CHECKED -std=gnu17 -O2 -static -Wall -Wextra -Werror"
	tracker_too="tests/both_test.c tests/sitters.c src/film.c src/scene.c src/colour.c $coach $eyes $font -lm"
	$power -o "$work/power_four" tests/four_test.c src/app_log.c src/touch.c -lm && qemu-ppc64 "$work/power_four" &&
		$power -o "$work/power_glance" tests/glance_test.c tools/sample.c src/scene.c src/colour.c $coach $eyes $font -lm &&
		patiently qemu-ppc64 "$work/power_glance" &&
		$power -o "$work/power_depth" tests/depth_test.c src/app_log.c src/colour.c src/depth.c -lm &&
		patiently qemu-ppc64 "$work/power_depth" &&
		cc -std=gnu17 -O2 -Wall -Wextra -Werror -o "$work/both_test" $tracker_too && "$work/both_test" draw >"$work/both.films" &&
		$power -O3 -fno-tree-vectorize -fno-math-errno -ffinite-math-only -fno-signed-zeros -fno-trapping-math -o "$work/power_both" \
			$tracker_too && patiently qemu-ppc64 "$work/power_both" read <"$work/both.films"
}
coach_test() {
	cc $flags -o "$work/coach_test" tests/coach_test.c $coach $eyes $font -lm &&
		mkdir -p "$work/coach" && (cd "$work/coach" && patiently "$work/coach_test")
}
play_test() {
	cc $flags -o "$work/play_test" tests/play_test.c $coach $eyes $drawn $font -lm && patiently "$work/play_test"
}
player_test() {
	cc $flags -o "$work/player_test" tests/player_test.c tests/picture.c tests/sitters.c $coach $eyes $drawn $font -lm &&
		patiently "$work/player_test"
}
room_test() {
	cc $flags -o "$work/room_test" tests/room_test.c tests/sitters.c src/scene.c src/colour.c $coach $eyes $font -lm &&
		patiently "$work/room_test"
}
reps_test() {
	cc $flags -o "$work/reps_test" tests/reps_test.c $coach $eyes $font -lm && patiently "$work/reps_test"
}
count_test() {
	fast_eyes count &&
		cc -std=gnu17 -O2 -Wall -Wextra -Werror -o "$work/count_test" tests/count_test.c src/film.c src/scene.c src/colour.c $coach $font \
			$pretend $learnt "$work"/count_eye_*.o -lm &&
		patiently "$work/count_test" ${COUNTS:-}
}
sight_test() {
	cc $flags -o "$work/sight_test" tests/sight_test.c tests/sitters.c $coach $eyes $drawn $font -lm &&
		patiently "$work/sight_test"
}
watch_test() {
	# In real time and with real threads, whose dealings with each other the thread sanitizer watches. It can't have the
	# machine lay out its memory at random.
	cc -std=gnu17 -O2 -g -Wall -Wextra -Werror -fsanitize=thread -Itests/host -pthread -Wl,--wrap=net_run -o "$work/watch_test" \
		tests/watch_test.c src/player_watch.c src/app_log.c $coach $eyes $drawn $font -lm &&
		setarch "$(uname -m)" -R "$work/watch_test" && setarch "$(uname -m)" -R "$work/watch_test" wrong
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
	for file in $sees; do
		cc -std=gnu17 -O3 -fno-math-errno -ffinite-math-only -fno-signed-zeros -fno-trapping-math -Wall -Wextra -Werror \
			-c -o "$work/$1_eye_$(basename "$file" .c).o" "$file" || return 1
	done
}
tracker="tests/body_test.c tests/picture.c tests/sitters.c src/app_log.c src/scene.c src/colour.c $coach $font $pretend"
body_test() {
	fast_eyes body &&
		cc -std=gnu17 -O2 -Wall -Wextra -Werror -pthread -isystem "$fetched" -o "$work/body_test" $tracker $learnt \
			"$work"/body_eye_*.o -lm &&
		patiently "$work/body_test" "$pictures"
}
# The same by a glance.
body_told() {
	mkdir -p "$work/told" && fast_eyes told &&
		cc -std=gnu17 -O2 -Wall -Wextra -Werror -pthread -isystem "$fetched" -o "$work/body_told" $tracker $learnt \
			"$work"/told_eye_*.o -lm &&
		GLANCE="${GLANCE:-pretended}" patiently "$work/body_told" "$work/told"
}
views_test() {
	fast_eyes views &&
		cc -std=gnu17 -O2 -Wall -Wextra -Werror -isystem "$fetched" -o "$work/views_test" tests/views_test.c tests/picture.c src/film.c \
			src/scene.c src/colour.c $coach $font $pretend $learnt "$work"/views_eye_*.o -lm &&
		patiently "$work/views_test" ${VIEWS:-7}
}
# All of its films, for whoever asks for that by JOBS; and some to look at.
views_all() {
	VIEWS="1 all" views_test
}
views_with() {
	VIEWS="1 with" views_test
}
views_some() {
	VIEWS="5 with" views_test
}
views_pretended() {
	GLANCE=pretended VIEWS="1 with" views_test
}
views_look() {
	VIEWS="97" views_test >/dev/null && for film in ${FILMS:-265 290 296 308 338 350}; do
		"$work/views_test" look "$pictures/views-$film.png" "$film" &&
			GLANCE=pretended "$work/views_test" look "$pictures/views-$film-p.png" "$film" || return 1
	done
}
home_test() {
	fast_eyes home &&
		cc -std=gnu17 -O2 -Wall -Wextra -Werror -o "$work/home_test" tests/home_test.c src/scene.c src/colour.c $coach $font \
			$learnt "$work"/home_eye_*.o -lm &&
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
# What the net looks at, and what it makes of it.
glance_test() {
	cc $flags -o "$work/glance_test" tests/glance_test.c tools/sample.c src/scene.c src/colour.c $coach $eyes $font -lm &&
		patiently "$work/glance_test"
}
synth_test() {
	cc $flags -o "$work/synth_test" tests/synth_test.c src/synth.c src/put.c -lm && "$work/synth_test"
}
preview() {
	cc $flags -isystem "$fetched" -o "$work/preview" tests/preview.c tests/picture.c tests/sitters.c $coach $eyes \
		$drawn $font -lm &&
		patiently "$work/preview" "$pictures"
}

jobs="host_test link_test four_test power_test glance_test depth_test camera_test threads_test ears_test claps_test coach_test play_test reps_test count_test room_test player_test sight_test watch_test body_test body_told views_test home_test body_check colour_test colour_check synth_test preview"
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
