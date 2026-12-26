# Health Coach, an Xbox 360 homebrew app built with xSDK

A home workout coach for a modified Xbox 360 with a Kinect, written in C against
[xSDK](https://github.com/xenosworks/xsdk), an open-source SDK that builds `.xex` titles for the retail kernel. The
repository was made from `x360-app-template`. Nothing here uses Microsoft's XDK or leaked SDK material, and nothing may:
facts about the kernel, the GPU or the `.xex` come from xsdk's docs, Xenia or libxenon.

## The split (the most important rule)

**The Mac only edits, pushes, watches and deploys. Everything Xbox-related is built on GitHub.**

- **On the Mac:** only what macOS ships: git, curl, zsh/sh, osascript, the `security` CLI and the Keychain, plutil,
  openssl, awk, sed. The Mac's work is editing code, committing and pushing, watching the GitHub build, downloading
  the built `.xex`, copying it to the console over FTP, and notifying the user. **Never install a toolchain, a
  compiler, a Homebrew package, Docker or a VM on the Mac, and never try to compile the app there.** If something
  seems to need an install, stop and ask the user first.
- **On GitHub:** the xSDK toolchain, `libxsdk.a`, compiling and packing the `.xex` run only in GitHub Actions on
  `ubuntu-latest` (x86-64, free for public repositories). Never use larger or paid runners.
- **Mac scripts** (`mac/`) are POSIX `sh` and must work with macOS's BSD tools and stock shells: `sed -i ''`, BSD
  `date`, no GNU-only flags, no bash-only syntax, no Python, no `gh`, no `jq` (JSON is read with `plutil -extract`).
- **Secrets:** never commit an IP address, a password or a token. The console's address lives in `mac/.env`, which git
  ignores; the FTP password in the macOS Keychain (`mac/setup-keychain.sh`); the GitHub token in the Keychain through
  git's credential helper, read with `git credential fill`. Never print or log the token or the password, never pass
  either as a command-line argument, and never ask the user to paste one into the chat.

## How the build works

1. `.xsdk-version` pins xsdk to one commit: `9e6de98f6b5d737bce0fecd2864edae94bdd2637` (2026-11-16) as this is written;
   the file decides.
2. `.github/workflows/toolchain.yml` (run by hand) builds xsdk's GCC 15.3, binutils and newlib for `powerpc-xsdk-elf`
   and `libxsdk.a` at that commit, about an hour, and publishes them as the release `toolchain-<xsdk short sha>`. It
   follows xsdk's `docs/GETTING_STARTED.md`, sections 1, 2, 3, 5 and 8.
3. `.github/workflows/build.yml` (every push, or by hand) first runs `tests/run.sh`: it makes the lettering
   (`tools/font.c`), tests everything that needs no console and draws every screen into a picture, published as
   `previews.tar.gz` even when a test fails. Then it downloads the toolchain release from
   `CalanGordon/x360-app-template`, so copies of the template reuse it and never build a toolchain; unpacks it at
   `/opt/xsdk`; builds the app with CMake (`CMakeLists.txt`,
   `-DCMAKE_TOOLCHAIN_FILE=/opt/xsdk/xsdk/cmake/xsdk.cmake`, `xsdk_add_xex(app)`); and publishes `default.xex` on the
   rolling release `latest`, with `build.txt` (the commit and the SHA-256), `symbols.txt` (for finding a fault's place)
   and `NOTICES.txt`.
4. A build that finds no toolchain release fails saying so. The fix is to run the Toolchain workflow in the template
   repository once (`mac/toolchain.sh` there, or its Actions tab), not to build a toolchain anywhere else.

**Moving to another xsdk commit:** change `.xsdk-version` in the template repository, run its Toolchain workflow, then
push. A copy that needs a commit the template has no release for can run its own Toolchain workflow: `build.yml` looks
for the release in its own repository first.

**Not in the toolchain release:** glslang. The app draws with two shader pairs xsdk itself ships compiled
(`third_party/xsdk`), so it needs none of its own; `xsdk_add_shaders` would need glslang, and HLSL glslang-xenon (xsdk's
`docs/GETTING_STARTED.md`, section 4). Adding it means a step in `toolchain.yml` and a new release: agree it with the
user first.

## Where to look in xsdk

Don't guess an API. Clone xsdk into a temporary folder outside this repository, as a read-only reference, at the
pinned commit, and read it there (reading needs no toolchain):

```
git clone https://github.com/xenosworks/xsdk.git "$TMPDIR/xsdk" && git -C "$TMPDIR/xsdk" checkout "$(cat .xsdk-version)"
```

- `docs/GUIDE.md`: the calls by task, in the order a title makes them. Start here.
- `docs/PITFALLS.md`: what breaks a title on the console and not on a PC. Read it before writing code.
- `include/xsdk/*.h`: every call, with a comment each. `samples/` and `tests/`: code that runs on the console.
- `samples/template/AGENTS.md`: xsdk's own rules for an assistant working on a title.
- `docs/GETTING_STARTED.md`: the build the workflows follow. `docs/PARITY.md`: what a title gets and what's missing.
  `docs/HARDWARE.md`: what each console run settled.

The rules the console enforces without a word, from those docs:

- **The CPU is big-endian.** Data made on a PC, in files or arrays, needs its byte order swapped.
- **A resolve undoes the render target, the shaders and texture slot 0.** `src/draw_console.c` sets them again every
  frame, after `src/main.c`'s `xsdk_gpu_set_target`.
- **GPU memory takes `volatile uint32_t` stores** or xsdk's `memcpy`; call `xsdk_gpu_invalidate` after writing it.
- **Paths are relative to `game:\`,** the folder the `.xex` was launched from, or name a drive (`game:/data/a.bin`,
  `hdd:`, `usb:`). A path starting with `/` is a kernel device path, not a POSIX one.
- **End on a button the app reads, or a request over the live link,** never while the Guide may be open: that hangs the
  console. `run` in `src/main.c` shows how.
- **Keep big arrays off the stack** (1 MB); pace frames with `xsdk_present_begin`, not sleeps; keep 32-bit colours
  out of enums.
- Check every call that can fail and log it with its status as `0x%08X`. Code builds with `-Wall -Wextra -Werror`.

## Files on the console

- **FATX names hold 42 characters at most,** files and folders alike (xsdk's `docs/HARDWARE.md`, "Shaders compiled as
  the game asks": a 44-character name failed with `0xC0000033`). A download written as `<name>.part` leaves 37.
- **FATX takes a limited set of characters.** Keep names to ASCII letters, digits, `-`, `_` and `.`; it refuses, among
  others, `< > : " / \ | ? * + , ; =` and anything outside ASCII.
- **Apps go in `Hdd1:\Apps\<name>\`,** one folder each, the `.xex` named `default.xex`. `<name>` is the repository's
  name, which `mac/deploy.sh` reads from the git remote, so the repository's name must be a FATX name too.
- **The log is beside the `.xex`, named after it:** `Hdd1:\Apps\<name>\default.log` (`game:\default.log` to the app).
- Aurora finds the app once `Hdd1:\Apps` is among its scan paths; its file browser launches it either way.

## Shipping

`mac/ship.sh` is the whole loop: push the branch, follow the build, put `default.xex` on the console, notify. Commit
first; only commits ship. A build takes about 21 minutes, nearly all of them its tests, and is stopped after 30. With the app running
and its live link on, the new build then goes over the link and the app swaps itself for it within 15 s; with Aurora on screen
instead, it goes over FTP.

| Script | What it does |
|---|---|
| `mac/ship.sh [--rebuild] [--no-deploy] [ip]` | `git push`, then `watch-build.sh` |
| `mac/watch-build.sh [--rebuild] [--no-deploy] [ip]` | follows the build of `HEAD` (`--rebuild` starts a new one first), prints a failed build's log up to its first error, runs `deploy.sh` on success, notifies |
| `mac/deploy.sh [ip]` | downloads `latest`'s `default.xex`, checks its SHA-256, and sends it over the live link, or FTPs it to `Hdd1/Apps/<repo>/default.xex` |
| `mac/previews.sh` | fetches the pictures the newest build drew of every exercise and screen into `local/previews/` |
| `mac/live.sh <command>` | follows and drives the running app: `state`, `log -f`, `shot`, `press`, `do`, `set`, `relaunch`; `--help` lists all |
| `mac/log.sh [ip]` | prints `default.log` from the console over FTP, for when the app isn't running |
| `mac/toolchain.sh [--force]` | starts and follows the Toolchain workflow (template repository only) |
| `mac/setup-keychain.sh` | once: stores the console's FTP password in the Keychain |

Aurora's FTP server only runs while Aurora is on screen. A running `.xex` can't be overwritten, but it can be renamed: that
is how the app replaces itself (`src/update.c`), keeping the build before as `previous.xex`.

## This app

`src/main.c` runs the frames and hands the coach what it needs; everything else is one of two kinds.

- **Plain C, with no xsdk call in it,** which `tests/run.sh` compiles and tests on GitHub's machine under the address and
  undefined-behaviour sanitizers. Keep it so, and add new files to `tests/run.sh`'s lists as well as `CMakeLists.txt`.
  - `coach.c` (which screen, what the buttons do), `screens.c` and `ui.c` (how it looks), `stage.c` (the figure on the
    screen), `figure.c` and `moves.c` (how it is built and the 35 exercises), `plan.c` (the workouts), `session.c` (one under
    way), `store.c` (`coach.txt`, streaks, levels, today's pick), `pulse.c`, `thud.c` (landings), `synth.c` (sound), `claps.c`
    (two claps in a microphone's sound).
  - `depth.c` and `colour.c` read the Kinect's pictures, and `pscam.h` holds the shapes of the kernel's camera call.
  - `outline.c` finds the floor, the room and the player in a small depth picture; `glance.c` cuts them out of it, and a small net of
    sums (`data/glance.bin`, put into the app by `glance_data.S`; `net.c` works it out, `think.c` reads what it says) tells where each
    joint is and how sure that is, for each side that they may show; `facing.c` holds which way they face. `follow.c` fits a figure to
    that and to the picture's points together. `joints.h` names the joints.
  - `four.h` has all of these go through a picture 4 to 16 places at a time, by the console's vector instructions and, on GitHub's
    machine, by the compiler's; `touch.c` is the part of the follower that takes the longest.
  - `reps.c` counts by those how often they have done an exercise, or for how long they have held it, by `form.c`'s list for each
    exercise of what must be right for that; `mirror.c` makes a picture of the player's skin; `sight.c` makes one
    of all that the sensor sees, for the corner of a workout's screen: how far off everything is, and which part of the player is
    which. `player.c` joins them into the `PlayerView` that the coach gets.
  - `heads.c` finds for `outline.c` the heads of people who sit, of whom a table may hide nearly all the rest.
  - `align.c` finds how the sensor's colour lens lies to its depth camera's, and `skin.c` gives the mirror the player's own
    colours by that.
  - `scene.c` draws what a sensor would see of somebody in a room, and `film.c` has them do what the coach shows: for the
    tests, and on the console for `mac/live.sh do drawn on`, which tries all of the above there without the camera (`do drawn badly`:
    with somebody who goes only a little of the way, so that nothing counts and the coach says why); `align.c`
    and `skin.c` only with `do drawn-colours on` and `do own-colours on` as well.
  - `draw.c` and `font.c` make a frame's list of triangles and letters; `guard.c`, `link_proto.c`, `pad.c`, `update.c` and the
    small ones are the parts of the console's side that can be tested without it.
- **The console's side:** `draw_console.c` (the list to the GPU), `sound.c`, `sensor.c`, `camera.c`, `ears.c`, `player_watch.c` (the thread
  that hands the camera's pictures to `player.c`), `pad_console.c`, `link.c`, `guard_watch.c`, `shot.c`. Each runs on the
  hardware thread `threads.h` gives it.

What to keep in mind:

- **A new exercise** is a pose function and an entry in `moves.c`; `tests/coach_test.c` then checks that hands and feet reach
  where they're put, nothing goes under the floor and nothing jumps. Look at its picture too (`mac/previews.sh`). And it gets a list
  in `form.c` of what must be right for one to count, or for it to be held: signs that the joints give (how level the thighs are, how
  far the trunk leans, how high the hips), each held against the coach's own, and a few words for whoever lacks it.
- **Whatever changes a screen** shows in `local/previews/` before it is on the console. `tests/play_test.c` holds every letter
  to the part of the picture that televisions show.
- **Whatever changes in `camera.c`** goes through `tests/camera_test.c` first: there `tests/driver.c` stands in for the
  kernel's camera driver, as the public readings of it say it behaves, and does wrong whatever a story asks it to. What the
  console turns out to do otherwise belongs in it too. There one thread runs at a time; `tests/threads_test.c` runs them all at
  once, under the thread sanitizer, as `tests/watch_test.c` does `player_watch.c`'s.
- **Whatever changes in `outline.c` or `follow.c`** is measured by `tests/body_test.c`: `src/scene.c` draws what a sensor
  would see of somebody doing each exercise in their own way, and knows where every joint is. Its table is in the build's log,
  its pictures (`body-<exercise>.png` and the worst moment of each) among the previews: true joints white, found ones green
  or, more than 10 cm off, red. `tests/views_test.c` has them in what people wear, seen from before, the side and behind, with their legs
  together, before low lenses.
- **Real people are the judge of the tracker,** not drawn ones. `tools/people.yml`, on a side branch, has the app's own code follow those of
  the ITOP set, and a change of the net, `follow.c` or `outline.c` that makes its four test people worse isn't taken, whatever the drawn ones
  say: 91 of 100 joints within 10 cm, never front for back (81 of 100, before there was a net). Nothing may ever learn from those four or be
  chosen by them. `people.py counts` tells what would have been counted of 56 minutes in which they did something else.
- **The net learns on GitHub,** by hand and rarely: `.github/workflows/learn.yml` takes seven machines up to five hours. `tools/learn.py`
  teaches it by people that `tools/crowd.c` and `tools/learn_near.c` draw and by the ITOP set's (`tools/people.c`), whose authors
  `LICENSES/ITOP.txt` and the build's notices name, as its licence asks. No picture from the user's own sensor goes there. The net's two
  files change together, and `tests/glance_test.c` and the app's own check at its start hold the C code to what the net said where it learnt:
  `PASS: player: the net says of a picture here what it said where it learnt`, with the microseconds of each layer in the next line.
- **What `four.h` loads or stores lies on 16 bytes** (`_Alignas(16)`): the console passes over the lowest bits of an address without a word.
  `power_test`, which runs a part of the tests for the console's kind of processor, stops at one that has any (`FOUR_CHECKED`), but only where it
  goes. `tools/lacks.sh` has the build fail that holds a vector instruction which the console lacks. `tests/four_test.c` holds each of them
  against the plain sums.
- **What hides the player** is either somebody who walks past, for whom the figure is held as it was, or furniture that has stood there
  for longer than `FURNITURE_LEAST` pictures, which is left out: the figure goes by what is seen beside and above it (`find_hidden`).
- **Furniture right behind the player,** or beside them, is taken for a part of them if it was there from the first picture on. Where the figure is as
  the net has it, whatever else was taken for them counts against it for no more than `STRAY_MOST` (`follow.c`), else they aren't shown at all.
- **Front and back look much alike** in a depth picture. So whoever is said to look away but was seen neither to turn
  round nor to walk away is believed to only after ten seconds (`facing.c`): most who work out look at the television. A film of somebody
  seen from behind has them turn round first. Whoever comes from the television with their back to the sensor and turns round then is told
  from one who turns away by how they walked (`facing_walk`).
- **What rooms and people do to it** is told as stories in `tests/room_test.c`: somebody walks past, a bookcase or an open door
  stands nearer, the floor is out of sight, black trousers say nothing. `sh tests/run.sh`'s `room_test` prints, for a story that
  fails, a line every third of a second and a picture of its worst moment. A room of the user's that goes wrong becomes a story.
  The sensor's noise is drawn, too, and any change to the tracker has it fall otherwise: a story or a film of `count_test.c` that goes wrong is
  played nine times, and only one that goes wrong in most of them fails; the others are told as "luck".
  `tests/home_test.c` puts the player into a hundred homes furnished at random (`HOMES=300 sh tests/run.sh ...` for more).
- **Whoever sits there as the camera starts** is the room at first, as the sofa is. `outline.c` tells them from it once their head
  stirs, or an arm beside it, and what only looks like a head never does. They stay found until somebody stands there; the coach
  tells them to get up (`PLAYER_SITS`), and nothing is claimed of their legs. `tests/sitters.c` draws them, alone or two behind a
  table, for the stories, `sight_test.c`, `player_test.c` and the previews. A wall sit looks the same as a chair does: what tells them
  apart is that they were on their feet before, also with their head above the picture (`tell_without_face`). And whoever gets up is
  as tall as they seem only once their head has come to rest (`watch_reach`).
- **Legs that are out of sight** are known by what begins right below the player (`look_below` in `outline.c`), and by nothing else. Where that
  isn't what they stand on, they don't end there, and it tells nothing of where the floor is (`legs_hidden_for`). Where it is furniture that
  hides them up to above the knees, the coach says so (`PLAYER_LEGS_HIDDEN`), and neither their legs nor their size are told by what is seen
  (`legs_hidden`). The floor is then as far below the head as somebody of middling height is tall, but no higher than the lowest that has been
  seen of the room (`Outline.lowest`); and where the picture cuts off their head as well, it is there.
- **Whatever changes in `sight.c`** goes through `tests/sight_test.c`, which knows of somebody drawn which part of them each place
  of the picture shows. It must claim no more than the tracker knows: what it only supposes is faint, and what hasn't moved yet is
  "something". It is made of distances alone, so it is in the frames that `shot` takes, too: the room's shape, but nobody's looks.
- **Whatever changes in `align.c` or `skin.c`** goes through `tests/colour_test.c`: somebody drawn, red on the one side and blue
  on the other, in a green room, before sensors whose lenses lie otherwise. The coach shows the player in their own colours only
  once told to, `mac/live.sh do own-colours on`; with `drawn-colours on` somebody drawn has some to show, without the camera.
  **No frame that `shot` takes has a real player's colours in it** (`CoachInput.pale`); only `see colour` and `see colour-raw`
  fetch the camera's own picture.
- **Whatever changes in `reps.c` or `form.c`** goes through `tests/reps_test.c`: every exercise done ten ways (slower, 7 tenths as far,
  the arms anyhow, one side only), and what mustn't count: half a squat, a bow for a squat, the other ways of doing one wrong, standing,
  walking about, scratching; and that what is said fits what was wrong. Its log has each list beside the coach's own numbers. Then
  through `tests/count_test.c`, with the whole tracker between: squats, dips and bows before sensors placed as in homes, and every
  exercise done fully, not quite, and barely (`COUNTS=all sh tests/run.sh ...` for more places and a line for each). What real
  people's signs come to is in the console's log, a line for each try at any exercise but a cardio one and on the Kinect's page:
  `player: squat 3: bowed 0, leans 21, thighs 84%, hips 79%, 7 cm unlike the coach`, or `player: no squat: ...; "Go a little lower"`: nothing
  counts from 24 cm on (`UNLIKE_MOST`). `count_test trace 0 squat 1.0` prints what the counting makes of each picture of a film.
- **Nobody does an exercise in the coach's own posture.** In a lunge real people leant 21 to 37 degrees forward, the coach 6. All that
  the trunk carries is elsewhere then, and the legs are, too, as it sees them: five good ones of thirteen were too unlike the coach to
  count. So for a lunge the list's limit alone judges the lean, on top of the coach's own, and all else goes by the joints as if the trunk
  leaned no farther than the coach's (`lean_less`). And whoever leaves their feet apart does the next one once their hips have been up
  again (`watch_hips`), half as far as they had been down: else whoever bobs a hand's breadth down there has done a set in no time.
  Before an exercise is given a limit of its own, look at what the log says of real people doing it.
- **What is held counts once it has been for a second** (`STAYS_LEAST`), and that second with it: while real people did something else, a
  neck stretch was given 17 of 56 minutes before, by moments. What the coach only passes through, as in the twist, counts at once.
- **People aren't drawn ones:** in wide clothes, or with the legs close together, the tracker has taken a belly for thighs and folded
  the trunk up over it. So a squat goes by both thighs together and by the hips (`SIGN_THIGHS`), a height at rest is never far from the
  coach's (`form_rest`), and a figure that nobody can be (`form_broken`) neither counts nor is shown.
- **Rooms are small.** Head and feet fit the picture only from about 2.2 m on, which is farther than most people stand by themselves. Whoever
  is too near is told to step back, however the sensor is tilted; and to tilt it up or down only if they would fit then and a short step
  wouldn't do (`cut_off` in `player.c`). Going down and up again, they are asked one thing, not now this and now that (`ASKED_LEAST`).
- **A sensor that was tilted still stands as high as it did** (`FLOOR_KEPT`, `Outline.stood_at`), until something speaks against it: what is
  lowest of the player may be where a table hides the rest of them (`legs_hidden_for`). One that was on the move for longer than it takes to
  tilt it was carried, and nothing is held of it (`outline_carried`).
- **A nudge of 0.4 degrees has the room learnt anew** (`NUDGED` in `player.c`), once the sensor is at rest. The accelerometer of one that nobody
  touches wavers by half as much, so that is held against the mean of what it has said since (`LEARNT_MOST`), not against one reading.
- **A squat goes by the hips as well as by the coach's posture:** one of which a leg can't be seen by them alone (`Reps.hips`, `had_all`),
  and none counts for which they didn't come down (`hips_went`), else whoever leans forward on a sofa does squats.
- **Whose weight comes to rest on a knee does no squat** (`on_knee` in `reps.c`), though whoever ties a shoe or goes down to the mat comes past
  where one is counted. A knee that is lower than the other tells it only if that foot is far behind, too, by what is seen or supposed of the feet,
  or if it is far lower and the feet are out of the picture: else real squats are lost. What the net says of a knee is heard, too
  (`Body.knee`): with a sofa right behind somebody short, the figure's knee sinks into that.
- **Whatever changes in `claps.c`, or in the coach's music and signals,** goes through `tests/claps_test.c`: hours of made-up claps,
  steps, knocks, bottles, barks and talk (`tests/noises.c`) and of the coach's own sound. No real microphone has been heard yet.
- **The camera starts with the app** if the settings say so ("Kinect camera", off at first), by `lead.c`. The camera's thread
  marks a run's first question to the kernel's call, and every start, stop and word to xam, on the disk before it makes it
  (`camera_marks`, the file `camera.try`), and takes the mark away once the question has come back, 300 depth pictures have come or
  the sensor is at rest. A run that finds one left turns the setting off and says why, so that a call which stops the console isn't
  made again by every run. `do camera <step>` goes its own way beside the setting.
- **The guard** (`guard_watch.h`) starts the app again after a crash or a frame that stands for 10 s, up to three times in a
  row, and goes back to `previous.xex` if a new build stops before it has run for 20 s. `guard_mark` before anything new
  that can take long tells it, and the log, where the drawing thread is.
- **The live link** (`link.h`) is off without `link.key` beside the `.xex`; the Mac's Keychain holds the same key
  (`xbox360-live-link`). It must never be able to read or write memory, reach a file outside the app's folder, or answer an
  address outside a home network. The key falls under the rules for secrets above.

## The Kinect: what is settled

xsdk has no Kinect call (its `docs/PARITY.md`, "Input"). What this console, kernel 2.0.17559, answers to an unsigned app was
settled on 2026-12-23; the sources and logs are in the sessions' shared notes (`HealthCoachKinect360-kinect-findings.md`).

- **It works:** whether the sensor is plugged in and ready, the accelerometer, and the motor's angle, by the four XAM calls in
  `src/sensor.c`, whose shapes come from Xenia Canary's `xam_nui.cc`. They answer HRESULTs: only a set top bit is a failure,
  and success is often `0x10000000`. A reading takes a few microseconds.
- **Turning the motor: not tried here yet.** `mac/live.sh do tilt <degrees>` makes the call that many games make, and
  `src/aim.c` keeps it within what the motor's maker allows. The app never does it by itself.
- **The microphones: not tried here yet.** `src/ears.c` asks for them by xam's `0x490`, and only when told: `mac/live.sh do ears
  ask`, then `once`, then `on`, one new one a run. It measures how loud they are, and hands the first of them to `src/claps.c`: two
  claps do what Start does on a workout's page and during it. The log has a line with the numbers of each clap, by which to set
  `clap_over` and `clap_least` (`src/tune.h`). The sound itself is kept nowhere, and mustn't leave the console unless the user says so.
- **Depth and colour pictures: they come, since 2026-12-25,** 30 of each a second and none lost, to this unsigned app. Games get
  them by one call of the kernel's, `PsCamDeviceRequest`, xboxkrnl's ordinal `0x30D`, whose blocks the people who teach Xenia to
  answer it have published since October 2026; `src/pscam.h` names them and `src/camera.c` makes the call. What this console answered to
  each step is in `kinect-sources/first-run.md`, section 6, in the shared notes. A request that hasn't been made here yet is still
  tried by itself, one a run, after telling the user.
- **The depth picture comes the right way round,** as the sensor sees the room; `mac/live.sh do camera-turn on` would turn it. The
  kernel's own table of distances has nothing nearer than about 0.8 m.
- **A sensor on a low shelf looks up** by 5 to 7 degrees, so that the feet of whoever stands near it are out of the picture. Hold
  whatever goes by the feet against that.
- **The driver's other codes aren't for trying.** `src/pscam.h` holds the ones that games send, or that only read; some of
  the rest write to the sensor's flash.
- **Skeletons** come neither from the kernel nor from xam: a game's own library makes them of the depth pictures, and so does
  this app (`outline.c`, `glance.c`, `follow.c`). It has followed real people who stand, squat, lunge and rise on their toes; for exercises
  on the mat it is known only from people drawn.
- **The console keeps up with it** (2026-12-26, 71 minutes, 129,176 depth pictures, none lost or passed over): 8 to 12 ms for a picture with
  somebody in it, of the 33 there are, and 25 at the most; the net's part of that is 2.4. A sensor that is picked up and carried elsewhere
  drops its motor and accelerometer now and then (`tilt C0051209`), but the pictures go on.
- **Never call XAM's ordinal `0x8E3`** (`XamKinectGetHardwareType`): it froze this console. A call whose arguments aren't
  known isn't guessed at: a wrong one freezes the console, and its owner has to pull it back up by hand. One unknown call a
  run at most, and only after telling the user.
- **The user agreed (2026-12-23) to reading the console's own code** to find how frames are asked for, and copies of some
  system modules were made for it. **They are Microsoft's code: never commit them, push them, paste them into an issue or a
  build, or send them to any service.** They lie in `local/`, which git ignores, and may lie in the console's `dump\`.
- **Disassembling those copies is not to be resumed.** It was begun that day and a safety check stopped the assistant in it.
  What the kernel wants has to come from public sources (Xenia and its forks, libfreenect, xcn) or from the user.
- Microsoft's SDK and its Kinect library and data files stay off limits, as everywhere else here.

## The console is the real test

A build that passes on GitHub proves that the code compiles, links and passes its tests there. Nothing off the console runs
the app itself: there is no emulator in the loop, and Xenia has no display controller and gets much else wrong. So:

- **Look for yourself over the live link** while the app runs: `mac/live.sh state`, `log` and `shot`, and press through what
  has changed. Look at `state` first: `touched_s` is how long ago someone in the room pressed a button (-1 for never), and
  nobody wants their workout taken over or restarted, nor the page after it taken off the screen: whoever is working out presses no
  button for minutes, so `screen` says more than `touched_s`. Between `do practice on` and `do practice off` nothing is kept, so
  trying things out doesn't end up in the user's history; `set speed 20` gets through a workout quickly. The user only has
  to start the app from Aurora once and leave it running; ask for that, or for what only a person in the room can tell: how
  it looks from the sofa, how it sounds, whether the Kinect feels a jump.
- **The log is beside the `.xex`.** xsdk writes its first and last lines; one without `exit: status <n>` at its end hung or
  crashed where it stops. After a restart by the guard the new log's first lines say why.
- **Have the app check itself.** `src/main.c` reads its second frame back and logs `PASS:` or `FAIL:` for what it can tell,
  then `checks: <n> passed, <m> failed`. Add a check for each thing a change must get right, and make each one able to fail.
- A change is done when the console's log shows its checks passing and the picture over the link shows it, not when the build
  is green.
