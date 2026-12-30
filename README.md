# ffqoi

ffqoi is a single-header C99 decoder for QOI 1.0 on x86-64. It reads a
complete QOI stream from memory and produces tightly packed straight RGBA,
opaque BGRX, or premultiplied BGRA. The standard build uses BMI1 and
BMI2 with AVX2 disabled.

On the Ryzen 9 9950X3D, ffqoi delivered **41.39% higher decode throughput
than Blend2D 0.21.3** across 2,848 images from the QOI benchmark corpus.
Both decoders read the same in-memory streams and produced matching output.
ffqoi led in all 13 categories.

| Decoder | MP/s | Core cycles/pixel | Effective GHz |
|---|---:|---:|---:|
| ffqoi | 835.60 | 6.716 | 5.612 |
| Blend2D 0.21.3 | 591.00 | 9.547 | 5.642 |

The table and chart show the run with ffqoi timed first. With Blend2D
first, ffqoi reached 841.45 MP/s versus 595.83 MP/s, a 41.22% lead.

<picture>
	<source media="(prefers-color-scheme: dark)" srcset="charts/throughput-advantage-dark.svg">
	<source media="(prefers-color-scheme: light)" srcset="charts/throughput-advantage-light.svg">
	<img src="charts/throughput-advantage-light.svg" alt="ffqoi's throughput advantage over Blend2D overall and by image category, with both decoders' speeds in MP/s">
</picture>

## Correctness and benchmark method

The benchmark uses the 2,848 PNG images shared with ffpng, covering
1,321,975,407 pixels in 13 categories. It uses stb_image 2.30 to load each
PNG and the reference QOI encoder to produce one in-memory stream for both
decoders. RGB source images are encoded as RGB and all other source layouts
as RGBA, matching qoibench's input preparation. The reference round trip and
ffqoi's straight RGBA output are checked against the source pixels.
The benchmark also compares ffqoi's XRGB32 or PRGB32 output with Blend2D
row by row. All 2,848 images passed these checks in both timing orders.

The timed paths include allocation, decoding, conversion to the same pixel
format, and freeing the decoded image. The benchmark calls Blend2D's public
image decoder and uses its XRGB32 output for RGB inputs and PRGB32 for RGBA
inputs. PNG loading, QOI encoding, and comparisons run outside the timed
interval. The correctness decode warms each timed path. Each decoder then
runs five consecutive timed calls per image. Throughput is total pixels
divided by the sum of the per-image arithmetic mean decode times.
[qoibench source](https://github.com/phoboslab/qoi/blob/master/qoibench.c)

Both decoders ran on logical CPU 9 with boost enabled and normal
`SCHED_OTHER` scheduling. SMT was enabled, with CPU 25 as the sibling.
Linux 7.3.4-arch1-1 used amd-pstate-epp with the performance governor and
energy preference. CPU 9 was in the isolated and nohz_full CPU lists.
Firmware was version 3222 and CPU microcode was 0xb404023. GCC 16.2.0 built
ffqoi with `-O3 -march=x86-64-v3 -mno-avx2` and Blend2D with its static Release
configuration and JIT enabled. Blend2D uses its 64-bit scalar QOI path.
User-mode core-cycle counts bracket each batch of five timed decodes and
include batch and timestamp overhead. Effective frequency divides those
cycles by the aggregate timed duration.

## How the decoder works

ffqoi keeps the four channels in separate 16-bit lanes of a 64-bit word
and the six-bit color hash in the high bits. DIFF and LUMA update the
channels and the hash with the same addition. A channel wrap by 256 leaves
the hash unchanged modulo 64. RGB and RGBA literals use one packed multiply
to compute the hash.

A single table holds 64 indexed colors, 128 DIFF and LUMA deltas, and a
zero delta for a one-pixel RUN. INDEX clears the previous state before
adding the table entry, so the loop needs no branch between INDEX and
delta operations. A second, 8 KiB table supplies the LUMA residual.
`BEXTR` combines the two opcode bits with the following byte to select an
entry. Only LUMA can select a nonzero residual, so the loop needs no
separate LUMA mask.

For straight RGBA and opaque BGRX, a 32-bit load can supply two chunks.
After an INDEX, DIFF, LUMA, or one-pixel RUN, `SHRX` moves the next tag
into place without waiting for another load from the updated input
pointer. The decoder stores the first pixel in the color index before
processing the second chunk, which can refer to it.

For premultiplied BGRA, `PEXT` extracts the high bytes of the rounded
color products and the original alpha in one operation. Images of up to
4,096 pixels also cache packed BGRA colors so INDEX can skip
premultiplication. INDEX supplies 14.8% of pixels on 64px icons and 5.5%
on 512px icons. On those two sets, 41.3% and 27.5% of INDEX chunks
follow another INDEX.

Runs of two to four pixels use two 64-bit stores at the start and end
of the run. Longer runs use 128-bit stores.

## Throughput by category

| Category | Images | ffqoi MP/s | Blend2D MP/s | ffqoi advantage |
|---|---:|---:|---:|---:|
| icon_512 | 213 | 2059.16 | 1279.75 | +60.90% |
| icon_64 | 213 | 1394.90 | 1108.22 | +25.87% |
| photo_kodak | 24 | 596.74 | 388.83 | +53.47% |
| photo_tecnick | 100 | 595.91 | 435.58 | +36.81% |
| photo_wikipedia | 49 | 548.33 | 419.18 | +30.81% |
| pngimg | 187 | 995.91 | 706.54 | +40.96% |
| screenshot_game | 618 | 857.51 | 585.34 | +46.50% |
| screenshot_web | 14 | 1718.05 | 1306.06 | +31.54% |
| textures_photo | 20 | 615.44 | 437.74 | +40.60% |
| textures_pk | 1002 | 540.93 | 353.74 | +52.92% |
| textures_pk01 | 113 | 583.72 | 437.11 | +33.54% |
| textures_pk02 | 235 | 522.52 | 387.13 | +34.97% |
| textures_plants | 60 | 1071.03 | 754.19 | +42.01% |

## Use ffqoi

```c
#define FFQOI_IMPLEMENTATION
#include "ffqoi.h"
```

Define the implementation macro in one translation unit and build with
`-std=c99 -O3 -march=x86-64-v3 -mno-avx2`. Call
`ffqoi_decode(data, size, FFQOI_RGBA8, &image)` for straight RGBA.
On success call `ffqoi_free(&image)` when the pixels are no longer needed.

## Build and run the benchmark

`build.sh` uses Ninja and CMake to build the unmodified Blend2D v0.21.3
and AsmJit benchmark dependencies. It compiles the first-party code as a C99
unity build. `STB_DIR` can point to another directory containing stb_image
2.30. The default reuses the copy in the sibling ffpng checkout.

```sh
mkdir -p ext/qoi ext/blend2d/3rdparty/asmjit
curl -fL https://raw.githubusercontent.com/phoboslab/qoi/00e34217/qoi.h -o ext/qoi/qoi.h
curl -fL https://codeload.github.com/blend2d/blend2d/tar.gz/58ca9460b4138af6e793184682e9324e0a8053b2 | tar xz -C ext/blend2d --strip-components=1
curl -fL https://codeload.github.com/asmjit/asmjit/tar.gz/104a10ea4dbf3d02152e49122871a0f64f9b98e7 | tar xz -C ext/blend2d/3rdparty/asmjit --strip-components=1
./build.sh
./build/test
./build/bench --verify ../ffpng/images
chrt --other 0 taskset -c 9 ./build/bench ../ffpng/images
chrt --other 0 taskset -c 9 ./build/bench --reverse ../ffpng/images
```

The [official QOI benchmark page](https://qoiformat.org/benchmark/) links
the original PNG archive.

Run `python3 chart.py` with Matplotlib to regenerate both charts from the
recorded README tables.
