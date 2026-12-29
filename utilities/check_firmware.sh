#!/bin/bash
# Checks that a firmware file is complete
set -euo pipefail

file=$(realpath "$1")
scripts=$(realpath "$(dirname "$0")/../mkapp/app/script")
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir"

tar xf "$file"
[ -s HDZ*_RX-*.bin ]
[ -s HDZ*_VA-*.bin ]
[ "$(wc -l < md5sums)" = 3 ]
md5sum -c --quiet md5sums
# write_flashes.sh has to know the endings of the chip files
for end in "$(tail -c 8 HDZ*_RX-*.bin | md5sum | cut -d' ' -f1)" "$(tail -c 20 HDZ*_VA-*.bin | md5sum | cut -d' ' -f1)"; do
    grep -q "$end" "$scripts/write_flashes.sh" || { echo "unknown chip file ending $end, add it to write_flashes.sh"; exit 1; }
done
tar xf hdzgoggle_app_ota-*.tar
[ "$(md5sum < app.fex | cut -d' ' -f1)" = "$(cat app.fex.md5)" ]
echo "ok: $(basename "$file")"
