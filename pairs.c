// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#include <ffpng.h>
#include <magicqoi.h>
#include <png.h>
#include <spng.h>
#include <wuffs-v0.4.c>

enum engine {
	FFQOI,
	BLEND_QOI,
	REFERENCE,
	MAGIC,
	FFPNG,
	BLEND_PNG,
	LIBPNG,
	WUFFS,
	SPNG,
	STB
};

struct input {
	uint8_t *data;
	size_t size;
	uint32_t channels;
};

struct output {
	struct decode_result image;
	struct ffpng_image png;
	uint8_t *pixels;
	intptr_t stride;
	uint32_t width;
	uint32_t height;
};

static char *names[] = { "ffqoi", "Blend2D-QOI", "qoi_ref", "magicqoi", "ffpng", "Blend2D-PNG", "libpng", "Wuffs", "spng", "stb_image" };
static char *images[] = { "dice", "edgecase", "kodim10", "kodim23", "qoi_logo", "testcard", "wikipedia_008" };
static char *image_name;
static char *operation;

// [=]===^=[ fail ]=============================================================================[=]
static void fail(char *reason) {
	fprintf(stderr, "%s %s: %s\n", image_name, operation, reason);
	exit(EXIT_FAILURE);

}

// [=]===^=[ allocate ]=========================================================================[=]
static uint8_t *allocate(size_t bytes) {
	uint8_t *pixels = malloc(bytes);

	if(!pixels) {
		fail("allocation failed");

	}

	return pixels;

}

// [=]===^=[ decode ]===========================================================================[=]
static void decode(enum engine engine, struct input *input, struct output *out) {
	uint8_t *data = input->data;
	size_t size = input->size;
	uint32_t channels = input->channels;
	uint8_t *src = NULL;

	switch(engine) {
		case FFQOI: {
			struct ffqoi_image *image = &out->image.ffqoi;

			if(ffqoi_decode(data, size, channels == 3 ? FFQOI_XRGB32 : FFQOI_PRGB32, image)) {
				fail("decode failed");

			}

			out->width = image->width;
			out->height = image->height;
			out->pixels = (uint8_t *)image->pixels;
			out->stride = image->width * 4;
			return;

		}

		case BLEND_QOI:
		case BLEND_PNG: {
			if(blend2d_decode(data, size, &out->image)) {
				fail("decode failed");

			}

			BLImageData *image = &out->image.blend2d_data;
			out->width = image->size.w;
			out->height = image->size.h;
			out->pixels = image->pixel_data;
			out->stride = image->stride;
			return;

		}

		case REFERENCE: {
			qoi_desc desc;
			src = qoi_decode(data, (int)size, &desc, 0);

			if(!src) {
				fail("decode failed");

			}

			out->width = desc.width;
			out->height = desc.height;
			channels = desc.channels;

		} break;

		case MAGIC: {
			uint8_t *(*volatile decode_mem)(const uint8_t *, size_t, uint32_t *, uint32_t *, uint32_t *) = magicqoi_decode_mem; // NOTE(peter): The header marks this function const despite writes through the output pointers.
			src = decode_mem(data, size, &out->width, &out->height, &channels);

			if(!src) {
				fail("decode failed");

			}
		} break;

		case FFPNG: {
			if(ffpng_decode(data, size, &out->png)) {
				fail("decode failed");

			}

			src = out->png.pixels;
			out->width = out->png.width;
			out->height = out->png.height;
			channels = out->png.channels;

		} break;

		case LIBPNG: {
			png_image image = { .version = PNG_IMAGE_VERSION };

			if(!png_image_begin_read_from_memory(&image, data, size)) {
				fail(image.message);

			}

			image.format = channels == 3 ? PNG_FORMAT_RGB : PNG_FORMAT_RGBA;
			src = allocate(PNG_IMAGE_SIZE(image));

			if(!png_image_finish_read(&image, NULL, src, 0, NULL)) {
				fail(image.message);

			}

			out->width = image.width;
			out->height = image.height;
			png_image_free(&image);

		} break;

		case WUFFS: {
			wuffs_png__decoder *decoder = wuffs_png__decoder__alloc();
			wuffs_base__io_buffer reader = wuffs_base__ptr_u8__reader(data, size, true);
			wuffs_base__image_config config;
			wuffs_base__pixel_buffer buffer;

			if(!decoder) {
				fail("decoder allocation failed");

			}

			wuffs_base__status status = wuffs_png__decoder__decode_image_config(decoder, &config, &reader);

			if(status.repr) {
				fail("image config failed");

			}

			out->width = wuffs_base__pixel_config__width(&config.pixcfg);
			out->height = wuffs_base__pixel_config__height(&config.pixcfg);
			wuffs_base__pixel_config__set(&config.pixcfg, channels == 3 ? WUFFS_BASE__PIXEL_FORMAT__RGB : WUFFS_BASE__PIXEL_FORMAT__RGBA_NONPREMUL, WUFFS_BASE__PIXEL_SUBSAMPLING__NONE, out->width, out->height);
			size_t bytes = wuffs_base__pixel_config__pixbuf_len(&config.pixcfg);
			src = allocate(bytes);
			status = wuffs_base__pixel_buffer__set_from_slice(&buffer, &config.pixcfg, wuffs_base__make_slice_u8(src, bytes));

			if(status.repr) {
				fail("pixel buffer setup failed");

			}

			size_t work_size = wuffs_png__decoder__workbuf_len(decoder).max_incl;
			uint8_t *work = allocate(work_size);
			status = wuffs_png__decoder__decode_frame(decoder, &buffer, &reader, WUFFS_BASE__PIXEL_BLEND__SRC, wuffs_base__make_slice_u8(work, work_size), NULL);
			free(work);
			free(decoder);

			if(status.repr) {
				fail("frame decode failed");

			}
		} break;

		case SPNG: {
			spng_ctx *ctx = spng_ctx_new(0);
			struct spng_ihdr header;
			size_t bytes;

			if(!ctx || spng_set_png_buffer(ctx, data, size) || spng_get_ihdr(ctx, &header) || spng_decoded_image_size(ctx, SPNG_FMT_PNG, &bytes)) {
				fail("header failed");

			}

			src = allocate(bytes);

			if(spng_decode_image(ctx, src, bytes, SPNG_FMT_PNG, 0)) {
				fail("decode failed");

			}

			out->width = header.width;
			out->height = header.height;
			spng_ctx_free(ctx);

		} break;

		case STB: {
			int width;
			int height;
			int count;
			src = stbi_load_from_memory(data, (int)size, &width, &height, &count, 0);

			if(!src) {
				fail("decode failed");

			}

			out->width = width;
			out->height = height;
			channels = count;

		} break;
	}

	BLPixelConverterCore converter;
	BLFormatInfo source = { .depth = channels * 8, .flags = channels == 3 ? BL_FORMAT_FLAG_RGB : BL_FORMAT_FLAG_RGBA, .r_size = 8, .g_size = 8, .b_size = 8, .a_size = channels == 4 ? 8 : 0, .g_shift = 8, .b_shift = 16, .a_shift = channels == 4 ? 24 : 0 };
	bl_pixel_converter_init(&converter);

	if(bl_pixel_converter_create(&converter, &bl_format_info[BL_FORMAT_PRGB32], &source, 0) != BL_SUCCESS) {
		fail("converter setup failed");

	}

	out->stride = out->width * 4;
	out->pixels = channels == 4 ? src : allocate((size_t)out->stride * out->height);

	if(bl_pixel_converter_convert(&converter, out->pixels, out->stride, src, (intptr_t)out->width * channels, out->width, out->height, NULL) != BL_SUCCESS) {
		fail("conversion failed");

	}

	bl_pixel_converter_destroy(&converter);

	if(channels == 3) {
		free(src);

	}
}

// [=]===^=[ release ]==========================================================================[=]
static void release(enum engine engine, struct output *out) {
	if(engine == FFQOI) {
		ffqoi_free(&out->image.ffqoi);

	} else if(engine == BLEND_QOI || engine == BLEND_PNG) {
		bl_image_destroy(&out->image.blend2d);

	} else {
		free(out->pixels);

	}
}

// [=]===^=[ main ]=============================================================================[=]
int main(void) {
	uint32_t failures = 0;
	struct perf_event_attr attr = { .type = PERF_TYPE_HARDWARE, .size = sizeof(attr), .config = PERF_COUNT_HW_CPU_CYCLES, .exclude_kernel = 1, .exclude_hv = 1 };
	int32_t counter = syscall(SYS_perf_event_open, &attr, 0, -1, -1, PERF_FLAG_FD_CLOEXEC);
	BLRuntimeBuildInfo build;
	bl_runtime_query_info(BL_RUNTIME_INFO_TYPE_BUILD, &build);
	printf("Blend2D %u.%u.%u %s, libpng %s, spng %s, Wuffs %s, runs %u\n", build.major_version, build.minor_version, build.patch_version, build.compiler_info, png_get_libpng_ver(NULL), spng_version_string(), WUFFS_VERSION_STRING, (uint32_t)RUNS);

	if(counter < 0) {
		perror("cycles");

	}

	printf("image decoder pixels mean_ns batch_cycles\n");

	for(size_t i = 0; i < sizeof(images) / sizeof(images[0]); ++i) {
		BLArrayCore files[2];
		struct input inputs[2];
		image_name = images[i];

		for(uint32_t j = 0; j < 2; ++j) {
			char path[128];
			operation = j ? "png" : "qoi";
			snprintf(path, sizeof(path), "ext/qoi_test_images/%s.%s", image_name, operation);
			bl_array_init(&files[j], BL_OBJECT_TYPE_ARRAY_UINT8);

			if(bl_file_system_read_file(path, &files[j], 0, BL_FILE_READ_NO_FLAGS) != BL_SUCCESS) {
				fail("read failed");

			}

			inputs[j].data = (uint8_t *)bl_array_get_data(&files[j]);
			inputs[j].size = bl_array_get_size(&files[j]);

		}

		int width;
		int height;
		int channels;
		qoi_desc desc;
		uint8_t *rgba = stbi_load_from_memory(inputs[1].data, (int)inputs[1].size, &width, &height, &channels, 4);

		if(!rgba || inputs[1].data[24] != 8 || !((inputs[1].data[25] == 2 && channels == 3) || (inputs[1].data[25] == 6 && channels == 4))) {
			fail("expected 8-bit RGB or RGBA PNG");

		}

		operation = "qoi_ref";
		uint8_t *reference = qoi_decode(inputs[0].data, (int)inputs[0].size, &desc, 4);
		size_t pixels = (size_t)width * height;

		if(!reference || desc.width != (uint32_t)width || desc.height != (uint32_t)height || memcmp(reference, rgba, pixels * 4)) {
			fail("QOI and PNG differ");

		}

		free(reference);
		inputs[0].channels = desc.channels;
		inputs[1].channels = channels;

		for(size_t j = 0; j < pixels; ++j) {
			uint8_t *pixel = rgba + j * 4;
			uint32_t alpha = pixel[3];
			uint32_t red = pixel[0];
			pixel[0] = (pixel[2] * alpha + 127) / 255;
			pixel[1] = (pixel[1] * alpha + 127) / 255;
			pixel[2] = (red * alpha + 127) / 255;

		}

		for(enum engine current = FFQOI; current <= STB; ++current) {
			struct input *input = &inputs[current >= FFPNG];
			struct output out;
			size_t mismatches = 0;
			operation = names[current];
			decode(current, input, &out);

			if(out.width != desc.width || out.height != desc.height) {
				fail("dimensions differ");

			}

			for(uint32_t y = 0; y < desc.height; ++y) {
				uint8_t *row = out.pixels + y * out.stride;
				uint8_t *expected = rgba + (size_t)y * desc.width * 4;

				if(memcmp(row, expected, desc.width * 4)) {
					for(uint32_t x = 0; x < desc.width; ++x) {
						if(memcmp(row + x * 4, expected + x * 4, 4)) {
							if(!mismatches) {
								fprintf(stderr, "%s %s: first mismatch at (%u,%u), alpha %u vs %u\n", image_name, operation, x, y, row[x * 4 + 3], expected[x * 4 + 3]);

							}

							++mismatches;

						}
					}
				}
			}

			release(current, &out);

			if(mismatches) {
				fprintf(stderr, "%s %s: %zu mismatched pixels, timing skipped\n", image_name, operation, mismatches);
				++failures;
				continue;

			}

			uint64_t total = 0;
			uint64_t first = counter >= 0 ? cycle_count(counter) : 0;

			for(uint32_t run = 0; run < RUNS; ++run) {
				uint64_t start = now_ns();
				decode(current, input, &out);
				release(current, &out);
				total += now_ns() - start;

			}

			uint64_t cycles = counter >= 0 ? cycle_count(counter) - first : 0;
			printf("%s %s %zu %" PRIu64 " %" PRIu64 "\n", images[i], names[current], pixels, total / RUNS, cycles);

		}

		stbi_image_free(rgba);
		bl_array_destroy(&files[1]);
		bl_array_destroy(&files[0]);

	}

	ffpng_free_thread_cache();

	if(counter >= 0) {
		close(counter);

	}

	return failures ? EXIT_FAILURE : EXIT_SUCCESS;

}
