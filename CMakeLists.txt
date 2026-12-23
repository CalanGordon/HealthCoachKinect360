# Health Coach, an Xbox 360 app built with xSDK. It is only ever built by .github/workflows/build.yml, on GitHub's
# runners:
#   cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=<xsdk>/cmake/xsdk.cmake -DXSDK_TOOLCHAIN=<prefix> \
#     -DCMAKE_BUILD_TYPE=RelWithDebInfo -DAPP_BUILD=<commit>
#   cmake --build build
# That makes build/app.xex, which the workflow publishes as default.xex. Keep it to one xsdk_add_xex target: the
# workflow expects exactly one .xex in build/.
cmake_minimum_required(VERSION 3.25)
project(app C)

set(APP_BUILD "unnamed" CACHE STRING "The commit this is built from, which the app logs and shows")

add_executable(app
	src/app_log.c
	src/files.c
	src/guard.c
	src/guard_watch.c
	src/link.c
	src/link_proto.c
	src/main.c
	src/pad.c
	src/pad_console.c
	src/put.c
	src/sensor.c
	src/sha256.c
	src/shot.c
	src/threads.c
	src/tune.c
	src/update.c
)
set_target_properties(app PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(app PRIVATE -Wall -Wextra -Werror)
target_compile_definitions(app PRIVATE "APP_BUILD=\"${APP_BUILD}\"")

# A title ID of its own, "HC36", and the name Aurora and the dashboard show.
xsdk_add_xex(app TITLE_ID 0x48433336 NAME "Health Coach" VERSION 1.0.0.0)
