#!/bin/sh
# mac/pull.sh [xbox-ip]
#
# Fetches what the Kinect probe wrote on the console into local/, which git ignores: its log as local/default.log, and
# every file of Hdd1:\Apps\<repository name>\dump\ into local/dump/. The dump's .bin and .hdr files are copies of the
# console's own system code: they stay on this Mac and never go into the repository.
#
# Leave the app first: Aurora's FTP server only runs while Aurora is on screen.
set -eu
. "$(dirname "$0")/lib.sh"

case "${1:-}" in
-h | --help)
	sed -n '2,8s/^# \{0,1\}//p' "$0"
	exit 0
	;;
esac

repo_init
make_tmp
xbox_config "${1:-}"
ftp_check

out="$ROOT/local"
mkdir -p "$out/dump"
base="ftp://$XBOX_IP/$XBOX_APPS_DIR/$REPO"

log="${XBOX_XEX%.xex}.log"
ftp_curl --max-time 60 -o "$TMP/app.log" "$base/$log" 2>"$TMP/ftp.err" ||
	die "no $XBOX_APPS_DIR/$REPO/$log on the console ($(cat "$TMP/ftp.err")): launch the app from Aurora once, and leave it with B or Back"
# The console writes CR LF line ends.
tr -d '\r' <"$TMP/app.log" >"$out/$log"
say "local/$log: $(wc -l <"$out/$log" | tr -d ' ') lines"

# The folder's names, one a line; a long listing's name is its last field.
ftp_curl --max-time 60 --list-only "$base/dump/" >"$TMP/list" 2>"$TMP/ftp.err" ||
	die "no $XBOX_APPS_DIR/$REPO/dump on the console ($(cat "$TMP/ftp.err")): the probe makes it as it starts"
tr -d '\r' <"$TMP/list" | awk 'NF { print $NF }' >"$TMP/names"
count=0
while IFS= read -r name; do
	case "$name" in
	. | .. | *[!A-Za-z0-9._-]*) continue ;;
	esac
	ftp_curl --max-time 900 -o "$out/dump/$name" "$base/dump/$name" 2>"$TMP/ftp.err" ||
		die "couldn't fetch dump/$name: $(cat "$TMP/ftp.err")"
	say "local/dump/$name: $(wc -c <"$out/dump/$name" | tr -d ' ') bytes"
	count=$((count + 1))
done <"$TMP/names"
say "Fetched the log and $count files of the dump into $out"
