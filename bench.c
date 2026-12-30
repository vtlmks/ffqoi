// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <linux/perf_event.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <blend2d/blend2d.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>

#define QOI_IMPLEMENTATION
#define QOI_NO_STDIO
#include <qoi.h>

#define FFQOI_IMPLEMENTATION
#include "ffqoi.h"

#define RUNS 5

struct decode_result {
	struct ffqoi_image ffqoi;
	BLImageCore blend2d;
	BLImageData blend2d_data;
};

struct totals {
	uint64_t pixels;
	uint64_t ns[2];
	uint64_t cycles[2];
	uint32_t files;
};

struct benchmark {
	int32_t counter;
	uint32_t verify_only;
	uint32_t reverse;
	uint32_t failed;
	struct totals all;
};

// [=]===^=[ now_ns ]==========================================================================[=]
static uint64_t now_ns(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000 + (uint64_t)ts.tv_nsec;

}

// [=]===^=[ cycle_count ]=====================================================================[=]
static uint64_t cycle_count(int32_t counter) {
	uint64_t cycles;

	if(read(counter, &cycles, sizeof(cycles)) == sizeof(cycles)) {
		return cycles;

	}

	perror("cycles");
	exit(EXIT_FAILURE);

}

// [=]===^=[ blend2d_decode ]==================================================================[=]
static uint32_t blend2d_decode(uint8_t *data, size_t len, struct decode_result *out) {
	bl_image_init(&out->blend2d);

	if(bl_image_read_from_data(&out->blend2d, data, len, NULL) == BL_SUCCESS) {
		if(bl_image_get_data(&out->blend2d, &out->blend2d_data) == BL_SUCCESS) {
			return 0;

		}
	}

	bl_image_destroy(&out->blend2d);
	return 1;

}

#ifdef FFQOI_PAIRS
#include "pairs.c"
#else

// [=]===^=[ verify_pixels ]===================================================================[=]
static uint32_t verify_pixels(uint8_t *qoi, size_t size, uint8_t *source, qoi_desc *desc, enum ffqoi_format format) {
	struct ffqoi_image straight;
	size_t pixels = (size_t)desc->width * desc->height;
	qoi_desc reference_desc;
	uint8_t *reference = qoi_decode(qoi, (int)size, &reference_desc, desc->channels);

	if(!reference) {
		return 1;

	}

	uint32_t failed = reference_desc.width != desc->width || reference_desc.height != desc->height || memcmp(reference, source, pixels * desc->channels);
	free(reference);

	if(failed || ffqoi_decode(qoi, size, FFQOI_RGBA8, &straight)) {
		return 1;

	}

	failed = straight.width != desc->width || straight.height != desc->height || straight.channels != desc->channels || straight.colorspace != desc->colorspace;

	for(size_t i = 0; i < pixels && !failed; ++i) {
		uint8_t *rgba = (uint8_t *)(straight.pixels + i);
		failed = memcmp(rgba, source + i * desc->channels, desc->channels) || (desc->channels == 3 && rgba[3] != 255);

	}

	ffqoi_free(&straight);

	struct decode_result check;

	if(!failed && !blend2d_decode(qoi, size, &check)) {
		BLImageData *blend = &check.blend2d_data;

		if(!ffqoi_decode(qoi, size, format, &check.ffqoi)) {
			failed = blend->size.w != (int32_t)desc->width || blend->size.h != (int32_t)desc->height || blend->format != (format == FFQOI_PRGB32 ? BL_FORMAT_PRGB32 : BL_FORMAT_XRGB32);

			for(uint32_t y = 0; y < desc->height && !failed; ++y) {
				uint8_t *row = (uint8_t *)blend->pixel_data + (intptr_t)y * blend->stride;
				failed = memcmp(row, check.ffqoi.pixels + (size_t)y * desc->width, (size_t)desc->width * 4);

			}

			ffqoi_free(&check.ffqoi);

		} else {
			failed = 1;

		}

		bl_image_destroy(&check.blend2d);

	} else {
		failed = 1;

	}

	return failed;

}

// [=]===^=[ time_image ]======================================================================[=]
static uint32_t time_image(uint8_t *qoi, size_t size, enum ffqoi_format format, uint32_t engine, int32_t counter, uint64_t *ns, uint64_t *cycles) {
	uint64_t first = counter >= 0 ? cycle_count(counter) : 0;
	uint64_t total = 0;

	for(uint32_t run = 0; run < RUNS; ++run) {
		struct decode_result result;
		uint64_t start = now_ns();

		if(engine == 0) {
			if(ffqoi_decode(qoi, size, format, &result.ffqoi)) {
				return 1;

			}

			ffqoi_free(&result.ffqoi);

		} else {
			if(blend2d_decode(qoi, size, &result)) {
				return 1;

			}

			bl_image_destroy(&result.blend2d);

		}

		total += now_ns() - start;

	}

	*ns = total / RUNS;
	*cycles = counter >= 0 ? cycle_count(counter) - first : 0;
	return 0;

}

// [=]===^=[ bench_image ]=====================================================================[=]
static uint32_t bench_image(char *path, struct benchmark *bench, struct totals *dir) {
	int width;
	int height;
	int channels;

	if(stbi_info(path, &width, &height, &channels)) {
		channels = channels == 3 ? 3 : 4;
		uint8_t *source = stbi_load(path, &width, &height, NULL, channels);

		if(source) {
			qoi_desc desc = { .width = (uint32_t)width, .height = (uint32_t)height, .channels = (uint8_t)channels, .colorspace = QOI_SRGB };
			int size;
			uint8_t *qoi = qoi_encode(source, &desc, &size);

			if(qoi) {
				enum ffqoi_format format = channels == 3 ? FFQOI_XRGB32 : FFQOI_PRGB32;
				uint32_t failed = verify_pixels(qoi, (size_t)size, source, &desc, format);

				if(!failed) {
					uint64_t ns[2] = { 0 };
					uint64_t cycles[2] = { 0 };
					uint32_t first = bench->reverse;
					uint32_t second = first ^ 1;

					if(!bench->verify_only) {
						failed = time_image(qoi, (size_t)size, format, first, bench->counter, ns + first, cycles + first) || time_image(qoi, (size_t)size, format, second, bench->counter, ns + second, cycles + second);

					}

					if(!failed) {
						uint64_t pixels = (uint64_t)width * height;
						dir->files++;
						dir->pixels += pixels;
						bench->all.files++;
						bench->all.pixels += pixels;

						for(uint32_t i = 0; i < 2; ++i) {
							dir->ns[i] += ns[i];
							dir->cycles[i] += cycles[i];
							bench->all.ns[i] += ns[i];
							bench->all.cycles[i] += cycles[i];

						}
					}
				}

				free(qoi);
				stbi_image_free(source);
				return failed;

			} else {
				fprintf(stderr, "%s: reference QOI encoding failed\n", path);

			}

			stbi_image_free(source);

		} else {
			fprintf(stderr, "%s: PNG decode failed (%s)\n", path, stbi_failure_reason());

		}
	} else {
		fprintf(stderr, "%s: PNG header failed (%s)\n", path, stbi_failure_reason());

	}

	return 1;

}

// [=]===^=[ report ]==========================================================================[=]
static void report(char *name, struct totals *sum, struct benchmark *bench) {
	if(bench->verify_only) {
		printf("%-24s %5" PRIu32 " %13" PRIu64 "\n", name, sum->files, sum->pixels);

	} else {
		double ffqoi = (double)sum->pixels * 1000 / sum->ns[0];
		double blend2d = (double)sum->pixels * 1000 / sum->ns[1];
		printf("%-24s %5" PRIu32 " %13" PRIu64 " %11.2f %13.2f %9.2f%%", name, sum->files, sum->pixels, ffqoi, blend2d, (ffqoi / blend2d - 1) * 100);

		if(bench->counter >= 0) {
			double pixels = (double)sum->pixels * RUNS;
			printf(" %12.3f %14.3f %10.3f %12.3f", sum->cycles[0] / pixels, sum->cycles[1] / pixels, sum->cycles[0] / ((double)sum->ns[0] * RUNS), sum->cycles[1] / ((double)sum->ns[1] * RUNS));

		}

		putchar('\n');

	}

}

// [=]===^=[ bench_directory ]=================================================================[=]
static void bench_directory(char *path, char *name, struct benchmark *bench) {
	struct dirent **entries;
	int count = scandir(path, &entries, NULL, alphasort);

	if(count < 0) {
		perror(path);
		bench->failed++;
		return;

	}

	struct totals dir = { 0 };

	for(int i = 0; i < count; ++i) {
		char *child = entries[i]->d_name;
		size_t len = strlen(child);

		if(strcmp(child, ".") && strcmp(child, "..")) {
			char *full;

			if(asprintf(&full, "%s/%s", path, child) >= 0) {
				struct stat st;

				if(stat(full, &st) == 0) {
					if(S_ISDIR(st.st_mode)) {
						bench_directory(full, child, bench);

					} else if(S_ISREG(st.st_mode) && len >= 4 && !strcmp(child + len - 4, ".png")) {
						if(bench_image(full, bench, &dir)) {
							fprintf(stderr, "%s: image failed\n", full);
							bench->failed++;

						}
					}
				} else {
					perror(full);
					bench->failed++;

				}

				free(full);

			} else {
				perror("asprintf");
				bench->failed++;

			}
		}

		free(entries[i]);

	}

	free(entries);

	if(dir.files) {
		report(name, &dir, bench);

	}

}

// [=]===^=[ main ]============================================================================[=]
int main(int argc, char **argv) {
	struct benchmark bench = { .counter = -1 };
	char *path = NULL;

	for(int32_t i = 1; i < argc; ++i) {
		if(!strcmp(argv[i], "--verify")) {
			bench.verify_only = 1;

		} else if(!strcmp(argv[i], "--reverse")) {
			bench.reverse = 1;

		} else if(!path && argv[i][0] != '-') {
			path = argv[i];

		} else {
			path = NULL;
			break;

		}
	}

	if(!path) {
		fprintf(stderr, "Usage: %s [--verify] [--reverse] PNG_DIRECTORY\n", argv[0]);
		return EXIT_FAILURE;

	}

	if(!bench.verify_only) {
		struct perf_event_attr attr = { .type = PERF_TYPE_HARDWARE, .size = sizeof(attr), .config = PERF_COUNT_HW_CPU_CYCLES, .exclude_kernel = 1, .exclude_hv = 1 };
		bench.counter = (int32_t)syscall(SYS_perf_event_open, &attr, 0, -1, -1, PERF_FLAG_FD_CLOEXEC);

		if(bench.counter < 0) {
			fprintf(stderr, "Core cycles unavailable (%s)\n", strerror(errno));

		}

		BLRuntimeBuildInfo build;
		bl_runtime_query_info(BL_RUNTIME_INFO_TYPE_BUILD, &build);
		printf("Blend2D %" PRIu32 ".%" PRIu32 ".%" PRIu32 ", %s\n", build.major_version, build.minor_version, build.patch_version, build.compiler_info);
		printf("%" PRIu32 " timed decodes per image, %s first\n", (uint32_t)RUNS, bench.reverse ? "Blend2D" : "ffqoi");

	}

	printf("%-24s %5s %13s", "category", "files", "pixels");

	if(!bench.verify_only) {
		printf(" %11s %13s %10s", "ffqoi MP/s", "Blend2D MP/s", "advantage");

		if(bench.counter >= 0) {
			printf(" %12s %14s %10s %12s", "ffqoi cy/px", "Blend2D cy/px", "ffqoi GHz", "Blend2D GHz");

		}
	}

	putchar('\n');
	bench_directory(path, ".", &bench);

	if(bench.all.files) {
		report("total", &bench.all, &bench);

	}

	if(bench.counter >= 0) {
		close(bench.counter);

	}

	if(bench.failed || !bench.all.files) {
		fprintf(stderr, "%" PRIu32 " passed, %" PRIu32 " failed\n", bench.all.files, bench.failed);
		return EXIT_FAILURE;

	}

	return EXIT_SUCCESS;

}

#endif
