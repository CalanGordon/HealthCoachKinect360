#!/bin/sh
# mac/live.sh <command> [...]: follows the app while it runs on the console, and drives it, over your own network.
#
#   setup               once, with Aurora on the console's screen: makes the link's key, keeps it in your Keychain and
#                       puts it beside the app; the link is on from the app's next start
#   state               what the app is doing
#   wait [seconds]      waits until the app answers (3600 s unless you say)
#   log [-f] [lines]    its log, or the log's last lines; -f follows it, through restarts too
#   shot [file.png]     a picture of the screen, into local/shots/ unless you name a file
#   see depth|colour [file.png]
#                       what the Kinect sees, into local/seen/; depth-raw, colour-raw: as the sensor sent it
#   press a,down,lb+rb [hold ms] [gap ms]
#                       presses buttons in turn: a b x y up down left right start back lb rb
#   set <name> <n>      changes a setting for this run: speed, tilt_hz, clap_over, clap_least (src/tune.h)
#   do <name> [value]   one of the coach's own commands:
#                         screen home|detail|pulse|progress|settings|kinect
#                         open <workout>, level -4..5, start [workout], step <n>, skip, back, pause, carry-on
#                         practice on, practice off (in between, nothing it does is kept)
#                         view on|off   what the Kinect sees, in a corner of a workout; it is kept, as Y keeps it
#                         kinect-camera on|off
#                                       whether the camera starts with the app, as in the settings; it is kept, too
#                         camera off|state|title|start|table|packed|depth|colour
#                                       asks the Kinect's camera for everything up to that
#                         camera-ask title|version|registration|timing|counts|event
#                                       asks it one thing beside that; the log has the answer
#                         camera-keep on|off
#                                       whether it begins again by itself when the pictures end
#                         camera-turn on|off
#                                       turns the depth picture round, should it come as in a looking-glass
#                         drawn on|badly|off
#                                       somebody drawn does the exercises before the coach, as the Kinect would
#                                       see them; badly: too little of each for it to count. The camera isn't
#                                       asked for anything
#                         own-colours on|off|again
#                                       shows the player in their own colours, once the camera sends them and it is
#                                       known how its two lenses lie; again: finds that out anew
#                         drawn-colours on|off
#                                       somebody drawn has colours, too
#                         tilt -27..27  the Kinect's motor turns its head to so many degrees above level
#                         ears off|ask|once|on  whether there are microphones; a piece of 16 ms; how loud it is
#                                       all the time, and that two claps start a workout, pause it and carry on
#                                       (the sound itself is kept nowhere)
#   push <file.xex>     sends it a new build, which it starts (mac/deploy.sh does this with the latest one)
#   relaunch [--force]  starts the app again; --force even if its picture stands still
#   exit                ends the app, back to Aurora
#   files, get <name>   the files beside the app; fetches one into local/
#   trace [since ms]    the Kinect's accelerometer readings, as CSV
#   try fault|stall     makes the app fail on purpose, to see that its guard starts it again
#
# The console's address is XBOX_IP in the environment, else in mac/.env, which git ignores.
set -eu
. "$(dirname "$0")/lib.sh"

usage() { sed -n '2,48s/^# \{0,1\}//p' "$0"; }

command=${1:-help}
[ $# -eq 0 ] || shift
case "$command" in
-h | --help | help)
	usage
	exit 0
	;;
esac

repo_init
make_tmp
xbox_config

if [ "$command" = setup ]; then
	ftp_check
	if link_key; then
		say "Your Keychain already has a key for $REPO; the console gets that one."
	else
		LINK_KEY=$(openssl rand -hex 32)
		# On standard input, so ps never shows it.
		printf 'add-generic-password -U -s %s -a %s -w %s\n' \
			"$KEYCHAIN_LINK" "$REPO" "$LINK_KEY" | security -i >/dev/null
		LINK_KEY=
		link_key || die "the Keychain didn't keep the key"
		say "Made a key and stored it in your Keychain, as '$KEYCHAIN_LINK'."
	fi
	printf '%s\n' "$LINK_KEY" >"$TMP/$LINK_KEY_FILE"
	ftp_curl --max-time 60 --ftp-create-dirs -T "$TMP/$LINK_KEY_FILE" \
		"ftp://$XBOX_IP/$XBOX_APPS_DIR/$REPO/$LINK_KEY_FILE" 2>"$TMP/ftp.err" ||
		die "couldn't put the key on the console: $(cat "$TMP/ftp.err")"
	say "The console has it too. The link is on from the app's next start."
	exit 0
fi

link_key || die "no key for the live link: run mac/live.sh setup once, with Aurora on the console's screen"

# What to say when a request fails: the app's own words, if it gave any.
failed() {
	[ ! -s "$TMP/answer" ] || die "the app said: $(head -c 300 "$TMP/answer")"
	die "the app doesn't answer at $XBOX_IP: is it running, with the link set up? (mac/live.sh setup)"
}
ask() { link_curl "$@" --max-time 30 >"$TMP/answer" 2>/dev/null || failed; }
number() {
	case "$1" in
	'' | *[!0-9]*) die "'$1' isn't a whole number" ;;
	esac
}
word() {
	case "$1" in
	'' | *[!A-Za-z0-9._,+-]*) die "'$1' isn't something the link takes" ;;
	esac
}

case "$command" in
state)
	link_up || {
		: >"$TMP/answer"
		failed
	}
	plutil -p "$TMP/state.json"
	;;
wait)
	number "${1:-3600}"
	link_wait "${1:-3600}" || die "the app didn't answer within ${1:-3600} s"
	say "The app answers: build $(json "$TMP/state.json" build), $(json "$TMP/state.json" frames) frames in"
	;;
log)
	follow=0
	if [ "${1:-}" = -f ]; then
		follow=1
		shift
	fi
	ask /log
	size=$(wc -c <"$TMP/answer" | tr -d ' ')
	if [ -n "${1:-}" ]; then
		number "$1"
		tr -d '\r' <"$TMP/answer" | tail -n "$1"
	else
		tr -d '\r' <"$TMP/answer"
	fi
	while [ "$follow" = 1 ]; do
		sleep 1
		# From a byte before the last one seen: a log that has started again is shorter than that.
		link_curl "/log?from=$((size > 0 ? size - 1 : 0))" --max-time 15 -D "$TMP/head" -o "$TMP/more" 2>/dev/null || continue
		next=$(tr -d '\r' <"$TMP/head" | sed -n 's/^X-Next: //p' | tail -n 1)
		if [ "${next:-0}" -lt "$size" ]; then
			say "---- the app started again"
			size=0
			continue
		fi
		if [ "$size" -gt 0 ]; then
			tail -c +2 "$TMP/more" | tr -d '\r'
		else
			tr -d '\r' <"$TMP/more"
		fi
		size=$next
	done
	;;
shot)
	link_curl /screen --max-time 60 -o "$TMP/screen.bmp" 2>/dev/null || {
		cp "$TMP/screen.bmp" "$TMP/answer" 2>/dev/null || true
		failed
	}
	mkdir -p "$ROOT/local/shots"
	out=${1:-$ROOT/local/shots/$(date +%H%M%S).png}
	sips -s format png "$TMP/screen.bmp" --out "$out" >/dev/null || die "sips couldn't turn the picture into a .png"
	say "$out"
	;;
see)
	what=${1:-depth}
	case "$what" in
	depth | colour) got=$TMP/seen.bmp end=png ;;
	depth-raw | colour-raw) got=$TMP/seen.raw end=raw ;;
	*) die "see depth, colour, depth-raw or colour-raw" ;;
	esac
	link_curl "/camera?what=$what" --max-time 30 -o "$got" 2>/dev/null || {
		cp "$got" "$TMP/answer" 2>/dev/null || true
		failed
	}
	# In local/, which git ignores: they are pictures of someone's home.
	mkdir -p "$ROOT/local/seen"
	out=${2:-$ROOT/local/seen/$what-$(date +%H%M%S).$end}
	if [ "$end" = png ]; then
		sips -s format png "$got" --out "$out" >/dev/null || die "sips couldn't turn the picture into a .png"
	else
		cp "$got" "$out"
	fi
	say "$out"
	;;
press)
	word "${1:-}"
	number "${2:-90}"
	number "${3:-110}"
	ask "/press?buttons=$(printf '%s' "$1" | sed 's/+/%2B/g')&hold=${2:-90}&gap=${3:-110}" -X POST
	cat "$TMP/answer"
	;;
set)
	word "${1:-}"
	number "${2:-}"
	ask "/set?$1=$2" -X POST
	cat "$TMP/answer"
	;;
do)
	word "${1:-}"
	[ -z "${2:-}" ] || word "$2"
	ask "/do?name=$1&value=${2:-}" -X POST
	cat "$TMP/answer"
	;;
push)
	[ -f "${1:-}" ] || die "which .xex? mac/deploy.sh sends the latest build by itself"
	link_push "$1" || die "the new build isn't running: see above, and mac/live.sh log"
	;;
relaunch)
	asked_at=$(date +%s)
	if [ "${1:-}" = --force ]; then
		ask "/relaunch?force=1" -X POST
	else
		ask /relaunch -X POST
	fi
	cat "$TMP/answer"
	link_back "$asked_at" || die "it isn't running: mac/log.sh fetches its log once Aurora is on screen"
	say "The app is back after $LINK_BACK s: $(json "$TMP/state.json" started_because || true)"
	;;
exit)
	ask /exit -X POST
	cat "$TMP/answer"
	;;
files)
	ask /files
	cat "$TMP/answer"
	;;
get)
	word "${1:-}"
	ask "/file?name=$1"
	mkdir -p "$ROOT/local"
	cp "$TMP/answer" "$ROOT/local/$1"
	say "local/$1: $(wc -c <"$ROOT/local/$1" | tr -d ' ') bytes"
	;;
trace)
	number "${1:-0}"
	ask "/trace?since=${1:-0}"
	cat "$TMP/answer"
	;;
try)
	word "${1:-}"
	ask "/try?what=$1" -X POST
	cat "$TMP/answer"
	;;
*) die "no command '$command': see mac/live.sh --help" ;;
esac
