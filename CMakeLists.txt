# Health Coach, an Xbox 360 app built with xSDK. It is only ever built by .github/workflows/build.yml, on GitHub's
# runners:
#   cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=<xsdk>/cmake/xsdk.cmake -DXSDK_TOOLCHAIN=<prefix> \
#     -DCMAKE_BUILD_TYPE=RelWithDebInfo -DAPP_BUILD=<commit>
#   cmake --build build
# That makes build/app.xex, which the workflow publishes as default.xex. Keep it to one xsdk_add_xex target: the
# workflow expects exactly one .xex in build/.
cmake_minimum_required(VERSION 3.25)
project(app C ASM)

set(APP_BUILD "unnamed" CACHE STRING "The commit this is built from, which the app logs and shows")
set(APP_ASSETS "" CACHE PATH "Where tests/run.sh left font.bin, the app's lettering")
if(NOT EXISTS "${APP_ASSETS}/font.bin")
	message(FATAL_ERROR "no font.bin in APP_ASSETS: tests/run.sh makes it")
endif()

add_executable(app
	src/aim.c
	src/align.c
	src/app_log.c
	src/camera.c
	src/claps.c
	src/coach.c
	src/colour.c
	src/depth.c
	src/draw.c
	src/draw_console.c
	src/ears.c
	src/facing.c
	src/figure.c
	src/files.c
	src/film.c
	src/follow.c
	src/font.c
	src/font_data.S
	src/form.c
	src/glance.c
	src/glance_data.S
	src/guard.c
	src/guard_watch.c
	src/heads.c
	src/lead.c
	src/link.c
	src/link_proto.c
	src/main.c
	src/mirror.c
	src/moves.c
	src/net.c
	src/outline.c
	src/pad.c
	src/pad_console.c
	src/plan.c
	src/player.c
	src/player_watch.c
	src/pulse.c
	src/put.c
	src/reps.c
	src/scene.c
	src/screens.c
	src/sensor.c
	src/session.c
	src/sha256.c
	src/shot.c
	src/sight.c
	src/skin.c
	src/sound.c
	src/stage.c
	src/store.c
	src/synth.c
	src/think.c
	src/threads.c
	src/thud.c
	src/touch.c
	src/tune.c
	src/ui.c
	src/update.c
)
set_target_properties(app PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(app PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra -Werror>)
target_include_directories(app PRIVATE third_party/xsdk)
# Working out a frame's shapes is most of what a frame takes, and following the player's joints most of what a picture of the
# Kinect's does: no infinities and no errno to look out for there, which leaves the CPU's own instructions for square roots
# and for the greater of two.
set_source_files_properties(src/claps.c src/draw.c src/facing.c src/figure.c src/follow.c src/font.c src/glance.c src/heads.c
	src/mirror.c src/moves.c src/net.c src/outline.c src/scene.c src/screens.c src/sight.c src/stage.c src/synth.c src/think.c
	src/touch.c src/ui.c
	PROPERTIES COMPILE_OPTIONS "-O3;-fno-math-errno;-ffinite-math-only;-fno-signed-zeros;-fno-trapping-math")
# So is making the Kinect's pictures small and looking up the player's colours, in whole numbers. None of this becomes vector
# code by itself: xSDK's compiler has that switched off, as it would use instructions that this CPU lacks.
set_source_files_properties(src/align.c src/depth.c src/skin.c PROPERTIES COMPILE_OPTIONS "-O3")
# The lettering goes into the image as it is.
set_source_files_properties(src/font_data.S PROPERTIES COMPILE_OPTIONS "-Wa,-I,${APP_ASSETS}"
	OBJECT_DEPENDS "${APP_ASSETS}/font.bin")
# So does what the net has learnt that finds the player at one glance.
set_source_files_properties(src/glance_data.S PROPERTIES COMPILE_OPTIONS "-Wa,-I,${CMAKE_SOURCE_DIR}/data"
	OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/data/glance.bin;${CMAKE_SOURCE_DIR}/data/glance_tries.bin")
target_link_libraries(app PRIVATE m)
target_compile_definitions(app PRIVATE "APP_BUILD=\"${APP_BUILD}\"")

# A title ID of its own, "HC36", and the name Aurora and the dashboard show.
xsdk_add_xex(app TITLE_ID 0x48433336 NAME "Health Coach" VERSION 1.0.0.0)
# A build with a vector instruction that the console's processor lacks is no good.
add_custom_command(TARGET app POST_BUILD VERBATIM
	COMMAND sh "${CMAKE_SOURCE_DIR}/tools/lacks.sh" "${CMAKE_OBJDUMP}" "$<TARGET_FILE:app>")
