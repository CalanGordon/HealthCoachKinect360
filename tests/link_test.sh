#!/bin/sh
# Tries the live link's server on GitHub's machine (tests/link_host.c) with curl, signing in as mac/live.sh does:
#   tests/link_test.sh <the built link_host>
# Runs in a folder of its own and says at the end what passed.
set -eu
host=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
work=$(mktemp -d)
cd "$work"
passed=0
failed=0

check() {
	if [ "$2" = "$3" ]; then
		passed=$((passed + 1))
	else
		failed=$((failed + 1))
		printf 'not so: %s: got "%s", not "%s"\n' "$1" "$2" "$3"
	fi
}
holds() {
	case $2 in *"$3"*) passed=$((passed + 1)) ;; *)
		failed=$((failed + 1))
		printf 'not so: %s: "%s" does not hold "%s"\n' "$1" "$2" "$3"
		;;
	esac
}

# The link answers a home network's addresses only, so the test comes from the machine's own.
address=$(hostname -I | tr ' ' '\n' | grep -E '^(10|192\.168|172\.(1[6-9]|2[0-9]|3[01]))\.' | head -n 1)
[ -n "$address" ] || { echo "this machine has no private address to test from"; exit 1; }
url="http://$address:8360"

# Off without a key.
"$host" > none.txt 2>&1 &
pid=$!
sleep 1
if curl -s -m 2 "$url/" > /dev/null; then check "no key, no link" on off; else check "no key, no link" off off; fi
kill "$pid"
wait "$pid" 2>/dev/null || true
holds "says it is off" "$(cat none.txt)" "link: off"

key=$(openssl rand -hex 32)
printf '%s\n' "$key" > link.key
printf 'the first line\nthe second line\n' > default.log
head -c 200000 /dev/urandom > default.xex
cp default.xex was.xex
"$host" > out.txt 2>&1 &
pid=$!
sleep 1

signed() {
	printf 'user = "coach:%s"\ndigest\nsilent\nshow-error\nmax-time = 20\n' "$key" | curl -K - "$@"
}
code() { signed -o /dev/null -w '%{http_code}' "$@"; }

check "nobody" "$(curl -s -o /dev/null -w '%{http_code}' "$url/state")" 401
check "the wrong key" "$(printf 'user = "coach:%s"\ndigest\n' wrong | curl -K - -s -o /dev/null -w '%{http_code}' "$url/state")" 401
check "the key in the clear" "$(printf 'user = "coach:%s"\nbasic\n' "$key" | curl -K - -s -o /dev/null -w '%{http_code}' "$url/state")" 401
signed "$url/state" > state.json
check "state is JSON" "$(python3 -c 'import json; s = json.load(open("state.json")); print(s["build"], s["screen"], s["sensor"]["y"], s["tune"]["speed"], s["started_because"])')" \
	'host-build host 800 1 a "quoted" reason with a \ in it'
check "log" "$(signed "$url/log")" "$(cat default.log)"
check "log from a byte" "$(signed "$url/log?from=15")" "the second line"
check "log's tail" "$(signed "$url/log?tail=5")" "line"
holds "log's end" "$(signed -D - -o /dev/null "$url/log?from=15")" "X-Next: 31"
check "log past its end" "$(signed "$url/log?from=5000")" ""
signed -o screen.bmp "$url/screen"
check "the picture" "$(python3 - <<'PY'
import struct
b = open("screen.bmp", "rb").read()
size, start = struct.unpack("<I4xI", b[2:14])
w, h = struct.unpack("<ii", b[18:26])
at = lambda x, y: b[start + (h - 1 - y) * w * 3 + x * 3:][:3].hex()
print(b[:2].decode(), size == len(b), w, h, at(0, 0), at(5, 5), at(w - 1, h - 1))
PY
)" "BM True 1280 720 00ff00 0000ff ff0000"
signed -o half.bmp "$url/screen?step=2"
check "half the picture" "$(python3 -c 'import struct; b = open("half.bmp", "rb").read(); print(len(b), *struct.unpack("<ii", b[18:26]))')" "691254 640 360"
signed -o depth.bmp "$url/camera?what=depth"
signed -o colour.bmp "$url/camera?what=colour"
check "what the Kinect sees" "$(python3 - <<'PY'
import struct
for name in "depth.bmp", "colour.bmp":
    b = open(name, "rb").read()
    w, h = struct.unpack("<ii", b[18:26])
    row = (w * 3 + 3) // 4 * 4
    at = lambda x, y: b[54 + (h - 1 - y) * row + x * 3:][:3]
    left, right = at(0, 0), at(w - 1, h - 1)
    print(w, h, len(b) == 54 + row * h, left.hex() if name == "colour.bmp" else left[2] > left[0], right.hex(), end=" ")
PY
)" "640 480 True True 000000 320 240 True 0000ff 0000ff "
check "depth as it was sent" "$(signed "$url/camera?what=depth-raw" | wc -c | tr -d ' ')" 422400
check "the camera sees no such thing" "$(code "$url/camera?what=x")" 400
check "the camera in the state" "$(python3 -c 'import json; print(json.load(open("state.json"))["camera"]["step"])')" depth
holds "files" "$(signed "$url/files")" "default.log"
check "no key among the files" "$(signed "$url/files" | grep -c 'link.key' || true)" 0
check "a file" "$(signed "$url/file?name=default.log")" "$(cat default.log)"
check "not the key" "$(code "$url/file?name=link.key")" 400
check "nothing outside" "$(code "$url/file?name=..%2Fx")" 400
check "no such file" "$(code "$url/file?name=nothing.txt")" 404
check "trace" "$(signed "$url/trace?since=9" | tail -n 1)" "10,1,800,90,250"
check "press" "$(code -X POST "$url/press?buttons=a,lb+rb&hold=200")" 200
check "a wrong button" "$(code -X POST "$url/press?buttons=a,q")" 400
check "press is no GET" "$(code "$url/press?buttons=a")" 405
check "set" "$(code -X POST "$url/set?speed=4")" 200
check "set too far" "$(code -X POST "$url/set?speed=4000")" 422
check "set nothing" "$(code -X POST "$url/set?nothing=4")" 404
check "a command" "$(code -X POST "$url/do?name=go&value=far%20away")" 200
check "no such command" "$(code -X POST "$url/do?name=no")" 404
check "nothing there" "$(code "$url/nothing")" 404

# A new build of 3 MB, which curl offers with Expect: 100-continue.
{ printf 'XEX2'; head -c 3000000 /dev/urandom; } > new.xex
sum=$(sha256sum new.xex | cut -d' ' -f1)
check "a build with another hash" "$(code -T new.xex "$url/xex?size=3000004&sha256=$(printf '%064d' 0)")" 422
check "a build of another size" "$(code -T new.xex "$url/xex?size=3000005&sha256=$sum")" 400
check "the old build stays" "$(cmp default.xex was.xex && echo same)" same
# One that breaks off on the way: curl gives up after a second, with most of it still to come.
signed -o /dev/null --limit-rate 400k --max-time 1 -T new.xex "$url/xex?size=3000004&sha256=$sum" 2> /dev/null || true
check "still there after a build that broke off" "$(code "$url/state")" 200
check "the old build stays again" "$(cmp default.xex was.xex && echo same)" same
check "no part is left of it" "$(ls | grep -c 'part$' || true)" 0
tail -c +2 new.xex > not.xex
check "not a build" "$(code -T not.xex "$url/xex?size=3000003&sha256=$(sha256sum not.xex | cut -d' ' -f1)")" 422
check "a build" "$(code -T new.xex "$url/xex?size=3000004&sha256=$sum")" 200
check "is in place" "$(cmp default.xex new.xex && echo same)" same
check "the one before is kept" "$(cmp previous.xex was.xex && echo same)" same
check "no part is left" "$(ls | grep -c 'part$' || true)" 0
check "relaunch" "$(code -X POST "$url/relaunch")" 200

# Someone who connects and says nothing, or breaks off, holds nobody else up for long.
(printf 'GET /state HT'; sleep 2) | timeout 3 nc "$address" 8360 > /dev/null 2>&1 || true
head -c 9000 /dev/zero | tr '\0' 'a' | timeout 3 nc "$address" 8360 > /dev/null 2>&1 || true
check "still there" "$(code "$url/state")" 200
check "exit" "$(code -X POST "$url/exit")" 200
if wait "$pid"; then check "ended" yes yes; else check "ended" no yes; fi

holds "pressed" "$(cat out.txt)" "press 1000 for 200 ms"
holds "pressed two at once" "$(cat out.txt)" "press 0300 for 200 ms"
holds "commanded" "$(cat out.txt)" "command go, value far away"
holds "asked for the update" "$(cat out.txt)" "asked 3, image default.xex"
holds "says how far a build got" "$(cat out.txt)" "of 3000004 after"
holds "refused" "$(cat out.txt)" "signed with another key"
check "the key isn't in the output" "$(grep -c "$key" out.txt || true)" 0
[ "$failed" -eq 0 ] || cat out.txt
echo "link test: $passed passed, $failed failed"
cd /
rm -rf "$work"
[ "$failed" -eq 0 ]
