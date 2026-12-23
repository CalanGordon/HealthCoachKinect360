#!/bin/sh
# mac/previews.sh
#
# Fetches the pictures the latest build drew of the app's exercises and screens into local/previews/, which git ignores:
# .github/workflows/build.yml runs the app's own drawing on GitHub's machine (tests/preview.c) and publishes them on the
# release "latest" as previews.tar.gz. They show how a change looks before the console does, or with it switched off.
set -eu
. "$(dirname "$0")/lib.sh"

case "${1:-}" in
-h | --help)
	sed -n '2,6s/^# \{0,1\}//p' "$0"
	exit 0
	;;
esac

repo_init
make_tmp
gh_api /releases/tags/latest >"$TMP/release.json" 2>"$TMP/api.err" ||
	die "$SLUG has no release 'latest' to fetch ($(cat "$TMP/api.err"))"
i=0
url=
while name=$(json "$TMP/release.json" "assets.$i.name"); do
	[ "$name" != previews.tar.gz ] || url=$(json "$TMP/release.json" "assets.$i.url")
	i=$((i + 1))
done
[ -n "$url" ] || die "the release 'latest' holds no previews.tar.gz"
gh_download "$url" "$TMP/previews.tar.gz" || die "couldn't download previews.tar.gz"
mkdir "$TMP/previews"
tar -xzf "$TMP/previews.tar.gz" -C "$TMP/previews" || die "previews.tar.gz doesn't unpack"
mkdir -p "$ROOT/local/previews"
rm -f "$ROOT"/local/previews/*.png "$ROOT/local/previews/commit.txt"
mv "$TMP"/previews/*.png "$TMP/previews/commit.txt" "$ROOT/local/previews/"
say "local/previews/: $(ls "$ROOT/local/previews" | grep -c 'png$') pictures of commit $(cut -c1-7 "$ROOT/local/previews/commit.txt")"
