#!/bin/sh
# Packs the output of `make` into zalo3ds.cia, for the HOME menu. Does not need devkitPro,
# only makerom (https://github.com/3DSGuy/Project_CTR). Usage: ./make-cia.sh
set -e
cd "$(dirname "$0")"
for file in build/3ds/zalo3ds.elf build/3ds/zalo3ds.smdh; do
    if [ ! -f $file ]; then
        echo "$file is missing. Run make first."
        exit 1
    fi
done
# The version for the system. makerom drops its middle part, so 0.1.0 becomes 1.0.0, 0.2.3
# becomes 2.0.3 and 1.0.0 becomes 10.0.0: a new version always has a higher number.
version=$(sed -n 's/.*kVersion = "\([0-9.]*\)".*/\1/p' core/version.h)
title_version=$(echo "$version" | awk -F. \
    'NF == 3 && $1 < 6 && $2 < 10 && $3 < 16 { print ($1 * 10 + $2) * 1024 + $3 }')
if [ -z "$title_version" ]; then
    echo "core/version.h needs a version from 0.0.1 to 5.9.15"
    exit 1
fi
"${MAKEROM:-makerom}" -f cia -target t -exefslogo -o zalo3ds.cia \
    -elf build/3ds/zalo3ds.elf -icon build/3ds/zalo3ds.smdh -banner platform/3ds/banner.bnr \
    -rsf platform/3ds/app.rsf -DROMFS_DIR=romfs -ver "$title_version"
echo "Built zalo3ds.cia, version $version"
