#!/bin/bash
# Lists the commits since the previous release
set -euo pipefail

echo "For the normal BoxPro. How to install it is in the [readme](https://github.com/0x1bd/kvhdz-firmware#install)."
if previous=$(git describe --tags --abbrev=0 --match '[0-9]*' "$1^" 2>/dev/null); then
	printf '\n### Changes\n\n'
	git log --no-merges --format='- %s' "$previous..$1"
fi
