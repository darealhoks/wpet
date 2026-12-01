#!/bin/sh
# rebuild the installed mango with drag.patch, so floating moves and resizes reach the all-clients watch
set -e

die() { echo "fixmango: $*" >&2; exit 1; }

patch=$(cd "$(dirname "$0")" && pwd)/drag.patch
[ -f "$patch" ] || die "no $patch"
old=$(command -v mango) || die "no mango in PATH"
prefix=${old%/bin/mango}
ver=$(mango -v 2>/dev/null | awk '{ print $2 }')
for t in git meson ninja; do command -v $t >/dev/null || die "needs $t"; done

# run inside a mango clone, or beside one, or in an empty folder to clone it
if ! grep -qs "project('mango'" meson.build; then
	[ -d mango ] || git clone https://github.com/DreamMaoMao/mangowc mango
	cd mango
fi
git rev-parse -q --verify "refs/tags/$ver" >/dev/null || git fetch -q --tags
git rev-parse -q --verify "refs/tags/$ver" >/dev/null || die "no tag '$ver' for the installed mango"

su=
[ -w "$prefix/bin" ] || su=$(command -v doas || command -v sudo) || die "$prefix not writable, no doas or sudo"

printf 'build mango %s with %s in %s\nand install it to %s over %s%s? [y/N] ' \
	"$ver" "$patch" "$PWD" "$prefix" "$old" "${su:+ (via $su)}"
read -r a
[ "$a" = y ] || exit 1

git checkout -q "$ver"
git apply -R --check "$patch" 2>/dev/null || git apply "$patch"
rm -rf build
meson setup build --prefix="$prefix" --buildtype=release
ninja -C build
$su meson install -C build --no-rebuild
echo "fixmango: done; restart mango. a package upgrade puts the unpatched one back"
