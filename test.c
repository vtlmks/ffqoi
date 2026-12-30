// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#include <stdio.h>

#define FFQOI_IMPLEMENTATION
#include "ffqoi.h"

// [=]===^=[ main ]============================================================================[=]
int main(void) {
	uint8_t valid[] = {
		'q', 'o', 'i', 'f', 0, 0, 0, 8, 0, 0, 0, 2, 4, 0,
		0xc8, 0xff, 255, 255, 255, 128, 0x7f, 0xa1, 0x88, 0xfe, 17, 34, 51, 0x00, 0x10, 0xc0,
		0, 0, 0, 0, 0, 0, 0, 1
	};
	uint32_t expected[] = {
		0xff000000, 0xff000000, 0xff000000, 0xff000000, 0xff000000, 0xff000000, 0xff000000, 0xff000000, 0xff000000,
		0x80ffffff, 0x80000000, 0x80010101, 0x80332211, 0x80000000, 0, 0
	};
	struct ffqoi_image image;

	if(ffqoi_decode(valid, sizeof(valid), FFQOI_RGBA8, &image)) {
		fprintf(stderr, "Valid stream failed\n");
		return EXIT_FAILURE;

	}

	uint32_t failed = memcmp(expected, image.pixels, sizeof(expected));
	ffqoi_free(&image);

	if(failed) {
		fprintf(stderr, "Valid stream pixel mismatch\n");
		return EXIT_FAILURE;

	}

	valid[sizeof(valid) - 9] = 0x00;
	expected[9] = 0x80808080;
	expected[12] = 0x8009111a;

	if(ffqoi_decode(valid, sizeof(valid), FFQOI_PRGB32, &image)) {
		fprintf(stderr, "Premultiplied INDEX stream failed\n");
		return EXIT_FAILURE;

	}

	failed = memcmp(expected, image.pixels, sizeof(expected));
	ffqoi_free(&image);

	if(failed) {
		fprintf(stderr, "Premultiplied INDEX pixel mismatch\n");
		return EXIT_FAILURE;

	}

	uint8_t initial_run[] = {
		'q', 'o', 'i', 'f', 0, 0, 0, 2, 0, 0, 0, 1, 4, 0, 0xc0, 0x35,
		0, 0, 0, 0, 0, 0, 0, 1
	};

	if(ffqoi_decode(initial_run, sizeof(initial_run), FFQOI_PRGB32, &image)) {
		fprintf(stderr, "Initial RUN and INDEX stream failed\n");
		return EXIT_FAILURE;

	}

	failed = image.pixels[0] != 0xff000000 || image.pixels[1] != 0xff000000;
	ffqoi_free(&image);

	if(failed) {
		fprintf(stderr, "Initial RUN and INDEX pixel mismatch\n");
		return EXIT_FAILURE;

	}

	uint8_t invalid[] = {
		'q', 'o', 'i', 'f', 0, 0, 0, 1, 0, 0, 0, 1, 4, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 1
	};
	uint8_t invalid_tags[] = { 0xc1, 0xfe, 0xff, 0x80 };

	for(size_t i = 0; i < sizeof(invalid_tags); ++i) {
		invalid[14] = invalid_tags[i];

		if(!ffqoi_decode(invalid, sizeof(invalid), FFQOI_RGBA8, &image)) {
			fprintf(stderr, "Invalid final chunk accepted: 0x%02x\n", (uint32_t)invalid[14]);
			ffqoi_free(&image);
			return EXIT_FAILURE;

		}
	}

	puts("QOI chunk and end-of-stream checks passed");
	return EXIT_SUCCESS;

}
