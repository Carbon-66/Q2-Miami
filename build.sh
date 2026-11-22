#!/bin/sh
# Builds q2-miami for the Shanling Q2 (Ingenic X2000, MIPS32r2 little-endian, glibc 2.28, o32 with
# FR=1 and NaN2008, as Q2 Pod's own q2video and q2-doom are built) and lays out the card folder.
#
#   ./build.sh            -> build/q2-miami and dist/.miami/ (copy .miami to the card's root)
#
# Two translation units: the game (game/main.c, which includes every other game file and, under
# -DQ2, q2/early.c, q2/input.c, q2/memory.c and q2/loop.c), freestanding with no libc headers as on
# UEFI; and the platform layer (q2/q2.c) with libc. rt/ is glibc's crt1 and libgcc's 64-bit division.
#
# Needs clang, ld.lld and python3, no MIPS sysroot: sysroot/include declares what q2.c uses, and the
# stub libraries made by sysroot/stubs/gen.py carry the real sonames and symbol versions, so on the
# Q2 the rootfs's own libc and libpthread are what run. _IO_stdin_used is exported because glibc
# looks it up in the program: without it, glibc takes the program for a libc5-era one.
set -e
cd "$(dirname "$0")"

TARGET="--target=mipsel-linux-gnu -march=mips32r2 -mabi=32 -mfp64 -mnan=2008 -mabs=2008"
# -G0: no $gp-relative small data. glibc calls main with its own $gp (libc is PIC), so a
# gp-relative global in our non-PIC code would land in libc's memory.
COMMON="$TARGET -mabicalls -fno-pic -G0 -O2 -fno-strict-aliasing -ffunction-sections -fdata-sections \
        -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables"
STRICT="-Wall -Wextra -Wno-unused-parameter -Werror"

mkdir -p build/obj
python3 sysroot/stubs/gen.py build/stubs

# the game: as the UEFI build compiles it (freestanding, no builtins), with -DQ2
(cd game && clang $COMMON -DQ2 -ffreestanding -fno-builtin -fno-math-errno -nostdlibinc \
    -Wall -Wno-unused-function -Werror -c main.c -o ../build/obj/game.o)
clang $COMMON -nostdlibinc -isystem sysroot/include $STRICT -c q2/q2.c -o build/obj/q2.o
for src in rt/*.c; do
    clang $COMMON -nostdlibinc -isystem sysroot/include -w -c "$src" -o build/obj/rt_$(basename "$src" .c).o
done

ld.lld -m elf32ltsmip -e __start --dynamic-linker /lib/ld-linux-mipsn8.so.1 \
    --image-base=0x400000 -z noexecstack --gc-sections --hash-style=sysv --build-id=none -s \
    --export-dynamic-symbol=_IO_stdin_used \
    --as-needed build/obj/*.o build/stubs/libpthread.so.0 build/stubs/libc.so.6 -o build/q2-miami

rm -rf dist
mkdir -p dist/.miami
cp build/q2-miami dist/.miami/q2-miami
cp card/q2app card/icon.png card/icon-40.png dist/.miami/
cp README.md dist/.miami/README.txt
cp game/MAP_DATA.txt game/PEOPLE_DATA.txt dist/.miami/
echo "built: build/q2-miami ($(wc -c < build/q2-miami) bytes), card folder: dist/.miami"
