#!/bin/sh
# Renders packaging/icon.svg to packaging/windows/hwvx.ico, the .exe's icon
# (needs rsvg-convert from librsvg, and ImageMagick). The result is in the
# repository, so a build needs neither.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
dir=$(mktemp -d)
set --
for size in 16 20 24 32 40 48 64 128 256; do
    rsvg-convert -w $size -h $size "$here/../icon.svg" -o "$dir/$size.png"
    set -- "$@" "$dir/$size.png"
done
convert "$@" "$here/hwvx.ico"
