// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Pure pixel work on RGB565 artwork. Everything a layout derives from a cover --
// its colour, its backdrop, a smaller copy -- is worked out here on the device, so
// changing layout never needs another upload.

typedef struct {
    const uint16_t *pixels;
    int width;
    int height;
} zd_image_t;

// A region of an image, in source pixels scaled by 256.
typedef struct {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} zd_crop_t;

static inline bool zd_image_valid(const zd_image_t *image)
{
    return image->pixels != NULL && image->width > 0 && image->height > 0;
}

// The largest centred region with the aspect of a width x height target. Portrait
// artwork is taken from slightly above the middle, where a box carries its title.
zd_crop_t zd_image_fill_crop(const zd_image_t *image, int width, int height);
zd_crop_t zd_image_whole(const zd_image_t *image);

// Colour at a point of the crop, given as a pixel of a width x height target.
// Bilinear, which is enough for the modest reductions used here.
uint16_t zd_image_sample(const zd_image_t *image, const zd_crop_t *crop, int x, int y, int width, int height);

// A scaled copy that fills width x height.
void zd_image_thumbnail(const zd_image_t *image, uint16_t *out, int width, int height);

// The artwork's most characteristic strong colour, brightened enough to read on a
// dark page. Returns fallback for artwork with no real colour in it.
uint16_t zd_image_accent(const zd_image_t *image, uint16_t fallback);

// color at level/15 of its brightness.
uint16_t zd_color_dim(uint16_t color, int level);
uint16_t zd_color_mix(uint16_t from, uint16_t to, int amount, int range);
