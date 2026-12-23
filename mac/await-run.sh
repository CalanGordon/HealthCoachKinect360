#!/bin/sh
# mac/await-run.sh [--no-deploy] [xbox-ip]
#
# One console run with nobody at the Mac. Waits until Aurora's FTP server answers, copies the latest build to the
# console (mac/deploy.sh), says so in a notification, waits until the app has run and Aurora is back on screen, then
# fetches what the run wrote (mac/pull.sh). --no-deploy leaves the console's copy alone, for another run of the same
# build, which may already be under way.
#
# It tells a run by the log changing: Aurora's FTP server is off while an app runs, so a log that differs from the one
# before, read over FTP, is a finished run's, or that of a run that froze or was switched off. "Before" is the log on
# the console as the build is copied to it; with --no-deploy, the log pull.sh last fetched.
# Gives up after WAIT_HOURS hours (3) of waiting.
set -eu
. "$(dirname "$0")/lib.sh"

deploy=1
ip=
for arg in "$@"; do
	case "$arg" in
	-h | --help)
		sed -n '2,12s/^# \{0,1\}//p' "$0"
		exit 0
		;;
	--no-deploy) deploy=0 ;;
	-*) die "unknown option $arg (see --help)" ;;
	*) ip=$arg ;;
	esac
done

repo_init
make_tmp
xbox_config "$ip"

POLL_SECONDS=10
deadline=$(($(date +%s) + ${WAIT_HOURS:-3} * 3600))
log_name="${XBOX_XEX%.xex}.log"
log_url="ftp://$XBOX_IP/$XBOX_APPS_DIR/$REPO/$log_name"
fetched="$ROOT/local/$log_name"

stamp() { printf '[%s] %s\n' "$(date +%H:%M:%S)" "$*"; }

ftp_up() { ftp_curl --max-time 20 -o /dev/null "ftp://$XBOX_IP/" 2>/dev/null; }

# A log's SHA-256 as pull.sh stores it, without the console's CRs.
log_hash() { tr -d '\r' <"$1" | openssl dgst -sha256 -r | cut -d' ' -f1; }

# The console's log as one word: its hash, "none" if the console holds no log, nothing if FTP doesn't answer.
log_state() {
	ftp_up || return 0
	if ftp_curl --max-time 60 -o "$TMP/log.now" "$log_url" 2>/dev/null; then
		log_hash "$TMP/log.now"
	else
		say none
	fi
}

# Waits until the command given succeeds, or dies saying what it waited for.
wait_until() {
	_what=$1
	shift
	until "$@"; do
		[ "$(date +%s)" -lt "$deadline" ] || die "gave up waiting for $_what"
		sleep "$POLL_SECONDS"
	done
}

if [ "$deploy" -eq 0 ] && [ -f "$fetched" ]; then
	before=$(log_hash "$fetched")
else
	stamp "Waiting for the console: switch it on and leave it on Aurora"
	wait_until "Aurora's FTP server" ftp_up
	before=$(log_state)
	[ -n "$before" ] || before=none
fi

if [ "$deploy" -eq 1 ]; then
	stamp "The console answers; copying the latest build to it"
	# A build that is publishing as this runs fails the download's check: try a few times.
	tries=0
	until "$MAC_DIR/deploy.sh" ${ip:+"$ip"}; do
		tries=$((tries + 1))
		[ "$tries" -lt 4 ] || die "the deploy failed $tries times: see above"
		sleep 30
	done
	notify "$REPO is on the console" "Launch it from Aurora. Its files come to the Mac once you leave it."
fi
stamp "Waiting for a run: launch $REPO from Aurora, and leave it with B or Back"

# A run's log differs from the one before it, and can be read only once Aurora is back.
ran() {
	_now=$(log_state)
	[ -n "$_now" ] && [ "$_now" != none ] && [ "$_now" != "$before" ]
}
wait_until "a run of $REPO" ran

stamp "The app has run; fetching what it wrote"
"$MAC_DIR/pull.sh" ${ip:+"$ip"}
notify "$REPO: run fetched" "The log and the probe's files are on the Mac."
