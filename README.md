# Health Coach for Xbox 360

A home workout coach for a modified Xbox 360 with a Kinect, built with
[xSDK](https://github.com/xenosworks/xsdk), an open-source SDK that builds `.xex` titles for the retail kernel. No
Microsoft XDK and no leaked SDK material, here or in xSDK.

- **Eight workouts,** from a two-minute break to a full body session, with a figure that shows each of 35 exercises, a
  timer to follow from across the room, music and sounds made as they play, and the controller's motors at each change.
- **It adapts.** Say how a workout felt and the next one is a little longer or shorter. Each day it suggests one, by
  what you did lately, the time of day and what has waited longest.
- **Pulse:** press A with every beat, and it counts.
- **Progress:** a calendar, streaks and your last workouts, kept in `coach.txt` beside the app. Nothing is sent
  anywhere.
- **The Kinect:** the app finds you in the depth camera's pictures without Microsoft's library, follows your joints, tells whether
  it sees you from the front, from behind or from the side, counts what you do and shows you beside the coach. A small neural net
  that learnt from drawn and from real people finds where each joint is, in loose clothes and with the legs together, too. The
  camera has given a real console its pictures since 25 December 2026. How a game asks the
  console's kernel for the pictures was worked out in public in October 2026, by the people who teach Xenia to run Kinect
  games. Without the camera, its accelerometer can feel you land from a jump (Settings, Kinect check).
- **It looks at how you do it.** Each exercise has a list of its own of what must be right: a squat needs low hips, bent knees
  and a back that isn't bent over, so a bow isn't one, and the coach says what was missing ("Go a little lower"). Poses are
  timed only while you hold them.
- **What the sensor sees,** in a corner of the screen: near and far, whether somebody is there and how far off, and their head,
  body, arms and legs, each in a colour of its own (Y hides it). No picture is kept, and none leaves the console unless its owner's
  Mac asks for one.
- **Built, and not tried on a console yet:** the net that finds your joints, and all else that is new with it in how you are followed; you
  in your own colours, two claps that pause a workout and carry on, and the motor that turns the sensor's head.
- **A live link** for its owner's Mac: read the state and the log, take a picture of the screen, press buttons, and send a
  new build that starts by itself (below).

It isn't medical advice. Stop if anything hurts, and ask a doctor first if you are unsure.

## Playing it

The build is on the release [latest](../../releases/tag/latest): put `default.xex` in a folder of its own on a console that
runs unsigned code, such as `Hdd1:\Apps\HealthCoachKinect360\`, and start it from Aurora.

| Button | |
|---|---|
| A | open, start, pause |
| B | back; on the first screen, leave |
| Up, down | choose; on a workout's page, look through its exercises |
| Left, right | the level; while working out, start the exercise again or skip it |
| X, Y, Start | progress, pulse, settings |
| Y, on a workout's page and during it | shows or hides what the Kinect sees |

## The live link

Off unless you set it up. Once, with Aurora on the console's screen:

```
mac/live.sh setup
```

That makes a random key, keeps it in your Mac's Keychain and puts a copy, `link.key`, beside the app over FTP. From the
app's next start it listens on port 8360 of your home network, and only answers requests signed with that key. Then,
from the Mac:

| Command | |
|---|---|
| `mac/live.sh state` | which screen, how far into a workout, frames a second, memory, the Kinect |
| `mac/live.sh log -f` | the log as it grows |
| `mac/live.sh shot` | a picture of the television's screen, into `local/shots/` |
| `mac/live.sh press down,a` | presses buttons |
| `mac/live.sh do start core` | the coach's own commands: `open`, `start`, `step`, `skip`, `pause`, `screen` |
| `mac/live.sh relaunch` | starts the app again |
| `mac/ship.sh` | pushes, waits for the build and sends it over the link: the app swaps itself for the new one |

It can't read or write the console's memory, reaches no file outside the app's own folder, and refuses addresses outside a
home network. Requests are signed, not encrypted: someone on your network could read them, but not make their own. To turn
it off, delete `link.key` from the app's folder.

If the app freezes or crashes, a guard inside it starts it again within seconds, where it was. If a new build stops before
it has run for 20 seconds, the one before it comes back.

## How it is built

GitHub builds, and the Mac only edits, pushes, watches and deploys, with what macOS ships:

```
  Mac                         GitHub Actions (ubuntu-latest)                Xbox 360
  edit, git commit
  mac/ship.sh ── git push ──▶ build.yml: tests, pictures of every screen,
       │                      cmake + xSDK ──▶ release "latest": default.xex
       │◀── watch the run ───────────┘
       └── download default.xex ── live link, or FTP under Aurora ────────▶ Hdd1:\Apps\<repo>\default.xex
```

Everything but the console's own parts is plain C that GitHub's machine tests too: it plays the coach through, checks each
exercise's figure for feet through the floor, listens to the music by numbers, and draws every screen into a picture, which
`mac/previews.sh` fetches into `local/previews/`.

`CLAUDE.md` tells how the parts fit together. The repository is made from
[x360-app-template](https://github.com/CalanGordon/x360-app-template), whose README has the one-time setup: a GitHub token
in the Keychain, the console's address in `mac/.env`, and Aurora's FTP password (`mac/setup-keychain.sh`).

## Licences

`src/main.c` began as xSDK's `samples/template`, under the MIT licence (`LICENSES/xsdk-MIT.txt`), and `third_party/xsdk`
holds two of xSDK's shader pairs. Every build links `libxsdk.a`, which carries code from libxenon and Xenia under the
3-clause BSD licence. The lettering is Poppins by Indian Type Foundry, under the SIL Open Font License 1.1, fetched as the
app is built. What finds your joints in the Kinect's picture (`data/glance.bin`) learnt from drawn people and from the ITOP
Dataset by Albert Haque and others, under CC BY 4.0 (`LICENSES/ITOP.txt`). Their notices are in `NOTICES.txt` beside
`default.xex` on the release, and should go with it wherever you share it.

Not affiliated with or endorsed by Microsoft. Xbox, Xbox 360 and Kinect are trademarks of Microsoft.
