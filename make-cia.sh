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
"${MAKEROM:-makerom}" -f cia -target t -exefslogo -o zalo3ds.cia \
    -elf build/3ds/zalo3ds.elf -icon build/3ds/zalo3ds.smdh -banner platform/3ds/banner.bnr \
    -rsf platform/3ds/app.rsf -DROMFS_DIR=romfs
echo "Built zalo3ds.cia"
