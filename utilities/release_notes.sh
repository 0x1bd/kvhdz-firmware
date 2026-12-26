#!/bin/bash
# Lists the commits since the previous release
set -euo pipefail

cat <<EOF
How to install it is in the [readme](https://github.com/0x1bd/kvhdz-firmware#install).

- Normal BoxPro: \`HDZERO_BOXPRO-kvxd-$1.bin\`
- Goggle 1: \`HDZERO_GOGGLE-EXPERIMENTAL-kvxd-$1.bin\`
- Goggle 2: \`HDZERO_GOGGLE2-EXPERIMENTAL-kvxd-$1.bin\`

**The Goggle 1 and 2 files have never been tested on real goggles.**
EOF
if previous=$(git describe --tags --abbrev=0 --match '[0-9]*' "$1^" 2>/dev/null); then
	printf '\n### Changes\n\n'
	git log --no-merges --format='- %s' "$previous..$1"
fi
