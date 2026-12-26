#!/bin/sh
# crowd.sh <program> [<folder with stb_image_write.h>]: builds tools/crowd.c on GitHub's machine; with that header it draws sheets to look
# at, too. What only draws on a screen is left out, and with it the lettering.
set -eu
program=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
seen=${2:+-isystem $(cd "$2" && pwd)}
cd "$(dirname "$0")/.."
# shellcheck disable=SC2086
cc -std=gnu17 -O3 -fno-math-errno -ffinite-math-only -fno-signed-zeros -fno-trapping-math -Wall -Wextra -Werror \
	-ffunction-sections -fdata-sections -Wl,--gc-sections $seen -o "$program" \
	tools/crowd.c tools/crowd_act.c tools/crowd_film.c tools/crowd_look.c tools/sample.c \
	src/glance.c src/scene.c src/colour.c src/depth.c src/figure.c src/follow.c src/moves.c src/outline.c src/heads.c src/touch.c src/put.c -lm
