#!/bin/sh
# rebuild the installed mango with drag.patch, so floating moves and resizes reach the all-clients watch
set -e

die() { echo "fixmango: $*" >&2; exit 1; }

patch=$(cd "$(dirname "$0")" && pwd)/drag.patch
[ -f "$patch" ] || die "no $patch"
old=$(command -v mango) || die "no mango in PATH"
bin=$(dirname "$(readlink -f "$old")") # arch: /usr/sbin -> bin
[ "${bin##*/}" = bin ] || die "mango is in $bin, not a bin folder"
prefix=${bin%/bin}
ver=$(mango -v 2>/dev/null | awk '{ sub(/\(.*/, "", $2); print $2 }') # "mango 0.18.9(release)"
for t in git meson ninja; do command -v $t >/dev/null || die "needs $t"; done

# run inside a mango clone, or beside one, or in an empty folder to clone it
if ! grep -qs "project('mango'" meson.build; then
	[ -d mango ] || git clone https://github.com/DreamMaoMao/mangowc mango
	cd mango
fi
git fetch -q --tags || true
tag=$(git tag -l "$ver") # else the newest tag below it: 0.18.6 to 0.19.7 build against the same wlroots and scenefx
[ -n "$tag" ] || tag=$({ git tag -l '[0-9]*'; echo "$ver"; } | sort -V | awk -v v="$ver" '$0 == v { print p; exit } { p = $0 }')
[ -n "$tag" ] || die "no tag at or below '$ver'"

su=
[ -w "$prefix/bin" ] || su=$(command -v doas || command -v sudo) || die "$prefix not writable, no doas or sudo"

printf 'build mango %s (installed: %s) with %s in %s\nand install it to %s over %s%s? [y/N] ' \
	"$tag" "$ver" "$patch" "$PWD" "$prefix" "$old" "${su:+ (via $su)}"
read -r a
[ "$a" = y ] || exit 1

git checkout -q "$tag"
git apply -R --check "$patch" 2>/dev/null || git apply "$patch"
rm -rf build
meson setup build --prefix="$prefix" --buildtype=release
ninja -C build
$su meson install -C build --no-rebuild
echo "fixmango: done; restart mango. a package upgrade puts the unpatched one back"
