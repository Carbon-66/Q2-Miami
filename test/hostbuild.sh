#!/bin/sh
# host build of the whole game and platform layer (x86-64 Linux), for the tests
set -e
cd "$(dirname "$0")/.."
mkdir -p build/host
(cd game && clang -DQ2 $HOSTDEFS -O2 -g -ffreestanding -fno-builtin -fno-math-errno -fno-stack-protector -Wall -Wno-unused-function -Werror -c main.c -o ../build/host/game.o)
clang -O2 -g $HOSTDEFS -Wall -Wextra -Werror -c q2/q2.c -o build/host/q2.o
clang -pthread build/host/game.o build/host/q2.o -o build/host/q2-miami
clang -shared -fPIC -O1 -w test/fbshim.c -o build/host/fbshim.so -ldl
