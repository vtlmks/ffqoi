#!/bin/sh
# Copyright (c) 2026 Peter Fors
# SPDX-License-Identifier: MIT

set -eu

cc=${CC:-cc}
cxx=${CXX:-c++}
blend2d_dir=${BLEND2D_DIR:-ext/blend2d}
qoi_dir=${QOI_DIR:-ext/qoi}
stb_dir=${STB_DIR:-../ffpng/ext}

if [ ! -f "$blend2d_dir/CMakeLists.txt" ] || [ ! -f "$qoi_dir/qoi.h" ] || [ ! -f "$stb_dir/stb_image.h" ]; then
	printf '%s\n' 'Missing benchmark sources. See README.md for the required revisions.' >&2
	exit 1
fi

cmake -S "$blend2d_dir" -B build/blend2d -G Ninja -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_BUILD_TYPE=Release -DBLEND2D_STATIC=ON -DBLEND2D_NO_JIT=OFF -DBLEND2D_TEST=OFF -DBLEND2D_NO_INSTALL=ON
cmake --build build/blend2d --parallel "${BUILD_JOBS:-8}"

"$cc" -std=c99 -O3 -march=x86-64-v3 -mno-avx2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L -DBL_STATIC -isystem "$blend2d_dir" -isystem "$qoi_dir" -isystem "$stb_dir" bench.c build/blend2d/libblend2d.a -lstdc++ -lm -pthread -ldl -o build/bench
"$cc" -std=c99 -O3 -march=x86-64-v3 -mno-avx2 -Wall -Wextra test.c -o build/test

if [ "${PAIRS:-0}" = 1 ]; then
	"$cc" -std=c99 -O2 -march=x86-64-v3 -mbmi -mbmi2 -mpclmul -falign-functions=32 -falign-loops=64:47 -funroll-all-loops -fno-plt -fwrapv -fno-stack-protector -fno-pie -fcf-protection=none -ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables -U_FORTIFY_SOURCE -Wall -Wextra -DFFPNG_IMPLEMENTATION -x c -c ../ffpng/ffpng.h -o build/ffpng.o
	"$cc" -std=c11 -O3 -march=x86-64-v3 -DNDEBUG -c ext/magicqoi/magicqoi/magicqoi.c -o build/magicqoi.o
	"$cc" -std=c99 -O3 -march=x86-64-v3 -DWUFFS_IMPLEMENTATION -DWUFFS_CONFIG__MODULES -DWUFFS_CONFIG__MODULE__BASE -DWUFFS_CONFIG__MODULE__ADLER32 -DWUFFS_CONFIG__MODULE__CRC32 -DWUFFS_CONFIG__MODULE__DEFLATE -DWUFFS_CONFIG__MODULE__ZLIB -DWUFFS_CONFIG__MODULE__PNG -c ext/wuffs/wuffs-v0.4.c -o build/wuffs.o
	"$cc" -std=c99 -O3 -march=x86-64-v3 -mno-avx2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L -DBL_STATIC -DFFQOI_PAIRS -isystem "$blend2d_dir" -isystem "$qoi_dir" -isystem "$stb_dir" -isystem ext/magicqoi/magicqoi -isystem ext/wuffs -I../ffpng bench.c build/ffpng.o build/magicqoi.o build/wuffs.o build/blend2d/libblend2d.a -no-pie -lpng -lspng -lstdc++ -lm -pthread -ldl -o build/pairs
fi
