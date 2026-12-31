#!/bin/sh
# Unpacks zalo3ds.cia and compares it with what went in. Run make-cia.sh first.
# Needs ctrtool (https://github.com/3DSGuy/Project_CTR). Usage: ./check-cia.sh
set -e
cd "$(dirname "$0")"
CTRTOOL=${CTRTOOL:-ctrtool}
OUT=build/cia
rm -rf $OUT
mkdir -p $OUT

"$CTRTOOL" --verify --exefsdir=$OUT/exefs --romfsdir=$OUT/romfs zalo3ds.cia > $OUT/info.txt
fail() { echo "FAIL $1"; exit 1; }
expect() { grep -Eq "$1" $OUT/info.txt || fail "no match in $OUT/info.txt: $1"; }

diff -r romfs $OUT/romfs || fail "romfs differs"
cmp build/3ds/zalo3ds.smdh $OUT/exefs/icon.bin || fail "the icon differs"
cmp platform/3ds/banner.bnr $OUT/exefs/banner.bin || fail "the banner differs"
[ -s $OUT/exefs/code.bin ] || fail "there is no code"
# The signatures are never good: only Nintendo can sign. The hashes must be.
if grep -iE 'hash: *\((FAIL|BAD)' $OUT/info.txt; then fail "a hash is wrong"; fi
expect 'Title id: +0004000005a10300'
expect 'TitleVersion: .*\([1-9][0-9]*\)'
for service in APT:U fs:USER gsp::Gpu hid:USER ir:rst ps:ps ptm:sysm soc:U ssl:C; do
    expect "$service"
done
echo "zalo3ds.cia is good"
