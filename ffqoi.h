// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#ifndef FFQOI_H
#define FFQOI_H

#include <stddef.h>
#include <stdint.h>

enum ffqoi_format {
	FFQOI_RGBA8,
	FFQOI_XRGB32,
	FFQOI_PRGB32
};

struct ffqoi_image {
	uint32_t *pixels;
	uint32_t width;
	uint32_t height;
	uint8_t channels;
	uint8_t colorspace;
};

// Decode a complete QOI stream. Return zero on success and leave out
// untouched on failure. The caller releases pixels with ffqoi_free().
// Rows are tightly packed. RGBA8 stores straight RGBA bytes, XRGB32 stores
// opaque BGRA bytes, and PRGB32 stores premultiplied BGRA bytes.
uint32_t ffqoi_decode(const uint8_t *data, size_t size, enum ffqoi_format format, struct ffqoi_image *out);
void ffqoi_free(struct ffqoi_image *image);

#endif

#if defined(FFQOI_IMPLEMENTATION) && !defined(FFQOI_IMPLEMENTED)
#define FFQOI_IMPLEMENTED

#include <immintrin.h>
#include <stdlib.h>
#include <string.h>

#define FFQOI_PIXEL_MASK UINT64_C(0x00ff00ff00ff00ff)
#define FFQOI_RGB_MASK UINT64_C(0x000000ff00ff00ff)
#define FFQOI_DELTA_BYTES(r, g, b, bias) ((uint64_t)((b) + (bias)) | ((uint64_t)((g) + (bias)) << 16) | ((uint64_t)((r) + (bias)) << 32) | ((uint64_t)(uint8_t)(3 * (r) + 5 * (g) + 7 * (b)) << 58))
#define FFQOI_DIFF_ROW(r, g) FFQOI_DELTA_BYTES(r, g, -2, 256), FFQOI_DELTA_BYTES(r, g, -1, 256), FFQOI_DELTA_BYTES(r, g, 0, 256), FFQOI_DELTA_BYTES(r, g, 1, 256)
#define FFQOI_DIFF_BLOCK(r) FFQOI_DIFF_ROW(r, -2), FFQOI_DIFF_ROW(r, -1), FFQOI_DIFF_ROW(r, 0), FFQOI_DIFF_ROW(r, 1)
#define FFQOI_LUMA(g) FFQOI_DELTA_BYTES((g) - 8, g, (g) - 8, 256)
#define FFQOI_LUMA_BLOCK(g) FFQOI_LUMA(g), FFQOI_LUMA((g) + 1), FFQOI_LUMA((g) + 2), FFQOI_LUMA((g) + 3), FFQOI_LUMA((g) + 4), FFQOI_LUMA((g) + 5), FFQOI_LUMA((g) + 6), FFQOI_LUMA((g) + 7)
#define FFQOI_RESIDUAL(r, b) 0, 0, FFQOI_DELTA_BYTES(r, 0, b, 0), 0
#define FFQOI_RESIDUAL_ROW(r) FFQOI_RESIDUAL(r, 0), FFQOI_RESIDUAL(r, 1), FFQOI_RESIDUAL(r, 2), FFQOI_RESIDUAL(r, 3), FFQOI_RESIDUAL(r, 4), FFQOI_RESIDUAL(r, 5), FFQOI_RESIDUAL(r, 6), FFQOI_RESIDUAL(r, 7), FFQOI_RESIDUAL(r, 8), FFQOI_RESIDUAL(r, 9), FFQOI_RESIDUAL(r, 10), FFQOI_RESIDUAL(r, 11), FFQOI_RESIDUAL(r, 12), FFQOI_RESIDUAL(r, 13), FFQOI_RESIDUAL(r, 14), FFQOI_RESIDUAL(r, 15)

static uint64_t ffqoi_delta[128] = {
	FFQOI_DIFF_BLOCK(-2), FFQOI_DIFF_BLOCK(-1), FFQOI_DIFF_BLOCK(0), FFQOI_DIFF_BLOCK(1),
	FFQOI_LUMA_BLOCK(-32), FFQOI_LUMA_BLOCK(-24), FFQOI_LUMA_BLOCK(-16), FFQOI_LUMA_BLOCK(-8),
	FFQOI_LUMA_BLOCK(0), FFQOI_LUMA_BLOCK(8), FFQOI_LUMA_BLOCK(16), FFQOI_LUMA_BLOCK(24)
};

static uint64_t ffqoi_residual[1024] = {
	FFQOI_RESIDUAL_ROW(0), FFQOI_RESIDUAL_ROW(1), FFQOI_RESIDUAL_ROW(2), FFQOI_RESIDUAL_ROW(3),
	FFQOI_RESIDUAL_ROW(4), FFQOI_RESIDUAL_ROW(5), FFQOI_RESIDUAL_ROW(6), FFQOI_RESIDUAL_ROW(7),
	FFQOI_RESIDUAL_ROW(8), FFQOI_RESIDUAL_ROW(9), FFQOI_RESIDUAL_ROW(10), FFQOI_RESIDUAL_ROW(11),
	FFQOI_RESIDUAL_ROW(12), FFQOI_RESIDUAL_ROW(13), FFQOI_RESIDUAL_ROW(14), FFQOI_RESIDUAL_ROW(15)
};

#undef FFQOI_RESIDUAL_ROW
#undef FFQOI_RESIDUAL
#undef FFQOI_LUMA_BLOCK
#undef FFQOI_LUMA
#undef FFQOI_DIFF_BLOCK
#undef FFQOI_DIFF_ROW
#undef FFQOI_DELTA_BYTES

// [=]===^=[ ffqoi_pack ]=======================================================================[=]
__attribute__((always_inline))
static inline uint32_t ffqoi_pack(uint64_t state, enum ffqoi_format format) {
	uint64_t output = state;

	if(format == FFQOI_PRGB32) {
		uint32_t alpha = (state >> 48) & 255;
		uint64_t biased = (state & FFQOI_RGB_MASK) * alpha + UINT64_C(0x0000008000800080);
		uint64_t rounded = biased + ((biased >> 8) & FFQOI_RGB_MASK);
		output = (state & UINT64_C(0x00ff000000000000)) | rounded;

	}

	uint32_t pixel = _pext_u64(output, format == FFQOI_PRGB32 ? UINT64_C(0x00ffff00ff00ff00) : FFQOI_PIXEL_MASK);

	if(format == FFQOI_RGBA8) {
		pixel = (__builtin_bswap32(pixel) >> 8) | (pixel & 0xff000000);

	} else if(format == FFQOI_XRGB32) {
		pixel |= 0xff000000;

	}

	return pixel;

}

// [=]===^=[ ffqoi_chunks ]=====================================================================[=]
// A channel's wrap by 256 leaves the hash unchanged modulo 64.
__attribute__((always_inline))
static inline uint32_t ffqoi_chunks(uint8_t *src, uint8_t *end, uint32_t *dst, uint32_t *limit, enum ffqoi_format format, uint32_t cache_index) {
	uint64_t entries[193];
	uint32_t packed_index[64] = { 0 };
	uint64_t state = UINT64_C(0x00ff000000000000) | (UINT64_C(53) << 58);
	uint32_t pixel = 0xff000000;
	uint32_t starts_with_run = *src - 192u < 62;
	memset(entries, 0, 64 * sizeof(*entries));
	memcpy(entries + 64, ffqoi_delta, sizeof(ffqoi_delta));
	entries[192] = 0;
	entries[state >> 58] = starts_with_run ? state : 0;
	packed_index[state >> 58] = starts_with_run ? pixel : 0;

	while(src < end && dst < limit) {
		uint32_t pair;
		memcpy(&pair, src, sizeof(pair));
		uint32_t tag = (uint8_t)pair;

		if(format != FFQOI_PRGB32 && tag <= 192 && dst + 1 < limit) {
			uint64_t base = state & (UINT64_C(0) - (tag >= 64));
			uint64_t delta = entries[tag] + ffqoi_residual[_bextr_u64(pair, 6, 10)];
			uint32_t length = 1 + ((int8_t)pair < -64);
			state = (base + delta) & UINT64_C(0xfcff00ff00ff00ff);
			entries[state >> 58] = state;
			pixel = ffqoi_pack(state, format);
			*dst++ = pixel;
			src += length;
			pair >>= length * 8;
			tag = (uint8_t)pair;

		}

		++src;

		if(tag <= 192) {
			if(cache_index && tag < 64) {
				state = entries[tag];
				pixel = packed_index[tag];
				*dst++ = pixel;

				if(__builtin_expect((tag != 0) & (state == 0), 0)) { // NOTE(peter): An unused slot yields transparent black, whose hash is zero.
					entries[0] = 0;
					packed_index[0] = 0;

				}

				continue;

			}

			uint64_t residual = _bextr_u64(pair, 6, 10);
			uint64_t base = cache_index ? state : state & (UINT64_C(0) - (tag >= 64));
			uint64_t delta = entries[tag] + ffqoi_residual[residual];
			src = (int8_t)pair < -64 ? src + 1 : src;
			state = (base + delta) & UINT64_C(0xfcff00ff00ff00ff);

		} else if(tag >= 254) {
			uint32_t literal;
			memcpy(&literal, src, sizeof(literal));
			src += tag - 251;
			uint32_t swapped = __builtin_bswap32(literal);
			uint64_t alpha = (tag & 1) ? (uint64_t)swapped << 48 : state;
			state = _pdep_u64(swapped >> 8, FFQOI_RGB_MASK) | (alpha & UINT64_C(0x00ff000000000000));
			uint64_t hash = (state * UINT64_C(0x000700050003000b)) >> 48;
			state |= hash << 58;

		} else {
			uint32_t run = tag - 191;

			if((size_t)(limit - dst) < run) {
				return 1;

			}

			if(run > 4) {
				__m128i pixels = _mm_set1_epi32((int32_t)pixel);
				uint32_t *last = dst + run - 4;

				do {
					_mm_storeu_si128((__m128i_u *)dst, pixels);
					dst += 4;

				} while(dst <= last);

				_mm_storeu_si128((__m128i_u *)last, pixels);
				dst = last + 4;

			} else {
				uint64_t pixels = (uint64_t)pixel * UINT64_C(0x100000001);
				memcpy(dst, &pixels, sizeof(pixels));
				dst += run;
				memcpy(dst - 2, &pixels, sizeof(pixels));

			}

			continue;

		}

		entries[state >> 58] = state;
		pixel = ffqoi_pack(state, format);

		if(cache_index) {
			packed_index[state >> 58] = pixel;

		}

		*dst++ = pixel;

	}

	return dst != limit || src != end;

}

// [=]===^=[ ffqoi_decode ]=====================================================================[=]
uint32_t ffqoi_decode(const uint8_t *data, size_t size, enum ffqoi_format format, struct ffqoi_image *out) {
	if(!data || !out || size < 23 || size > PTRDIFF_MAX || (uint32_t)format > FFQOI_PRGB32 || memcmp(data, "qoif", 4) || memcmp(data + size - 8, "\0\0\0\0\0\0\0\1", 8)) {
		return 1;

	}

	uint32_t width;
	uint32_t height;
	memcpy(&width, data + 4, sizeof(width));
	memcpy(&height, data + 8, sizeof(height));
	width = __builtin_bswap32(width);
	height = __builtin_bswap32(height);
	uint8_t channels = data[12];
	uint8_t colorspace = data[13];
	uint64_t count = (uint64_t)width * height;

	if(!count || count > PTRDIFF_MAX / sizeof(uint32_t) || (channels != 3 && channels != 4) || colorspace > 1 || (count + 61) / 62 > size - 22) {
		return 1;

	}

	uint32_t *pixels = malloc(count * sizeof(*pixels));

	if(pixels) {
		uint8_t *src = (uint8_t *)data + 14;
		uint8_t *end = (uint8_t *)data + size - 8;
		uint32_t *limit = pixels + count;
		uint32_t failed;

		if(format == FFQOI_RGBA8) {
			failed = ffqoi_chunks(src, end, pixels, limit, FFQOI_RGBA8, 0);

		} else if(format == FFQOI_XRGB32) {
			failed = ffqoi_chunks(src, end, pixels, limit, FFQOI_XRGB32, 0);

		} else if(count <= 4096) {
			failed = ffqoi_chunks(src, end, pixels, limit, FFQOI_PRGB32, 1);

		} else {
			failed = ffqoi_chunks(src, end, pixels, limit, FFQOI_PRGB32, 0);

		}

		if(!failed) {
			*out = (struct ffqoi_image){ .pixels = pixels, .width = width, .height = height, .channels = channels, .colorspace = colorspace };
			return 0;

		}

		free(pixels);

	}

	return 1;

}

// [=]===^=[ ffqoi_free ]=======================================================================[=]
void ffqoi_free(struct ffqoi_image *image) {
	free(image->pixels);

}

#undef FFQOI_RGB_MASK
#undef FFQOI_PIXEL_MASK

#endif
