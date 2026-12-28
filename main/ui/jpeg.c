// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#include "ui/jpeg.h"

#include <stdbool.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "rom/tjpgd.h"

// The decoder is TJpgDec from the chip's ROM. It wants about 3.1 KB to work in, and
// is much slower if that is not internal memory.
#define WORK_BYTES 4096

typedef struct {
    const uint8_t *data;
    size_t remaining;
    uint16_t *pixels;
    int width;
} stream_t;

static UINT read_input(JDEC *decoder, BYTE *buffer, UINT wanted)
{
    stream_t *stream = decoder->device;
    const size_t count = wanted < stream->remaining ? wanted : stream->remaining;

    // With no buffer it is only asking to skip ahead.
    if (buffer != NULL) {
        memcpy(buffer, stream->data, count);
    }
    stream->data += count;
    stream->remaining -= count;
    return count;
}

// write_block stores one decoded block. The decoder clips blocks to the image, so they
// always fit the buffer.
static UINT write_block(JDEC *decoder, void *bitmap, JRECT *area)
{
    const stream_t *stream = decoder->device;
    const uint8_t *rgb = bitmap;

    for (int y = area->top; y <= area->bottom; ++y) {
        uint16_t *out = stream->pixels + (size_t)y * stream->width + area->left;

        for (int x = area->left; x <= area->right; ++x, rgb += 3) {
            *out++ = (uint16_t)((rgb[0] & 0xF8) << 8 | (rgb[1] & 0xFC) << 3 | rgb[2] >> 3);
        }
    }
    return 1;
}

uint16_t *zd_jpeg_decode(const uint8_t *data, size_t length, int max_width, int max_height, int *width, int *height)
{
    void *work = heap_caps_malloc(WORK_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    stream_t stream = {.data = data, .remaining = length};
    JDEC decoder;
    bool decoded = false;

    if (work == NULL) {
        return NULL;
    }
    if (jd_prepare(&decoder, read_input, work, WORK_BYTES, &stream) == JDR_OK && decoder.width > 0 &&
        decoder.height > 0 && decoder.width <= (UINT)max_width && decoder.height <= (UINT)max_height) {
        stream.width = (int)decoder.width;
        stream.pixels =
            heap_caps_malloc(decoder.width * decoder.height * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        decoded = stream.pixels != NULL && jd_decomp(&decoder, write_block, 0) == JDR_OK;
    }
    heap_caps_free(work);
    if (!decoded) {
        heap_caps_free(stream.pixels);
        return NULL;
    }
    *width = (int)decoder.width;
    *height = (int)decoder.height;
    return stream.pixels;
}
