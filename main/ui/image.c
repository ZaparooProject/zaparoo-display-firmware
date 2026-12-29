// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#include "ui/image.h"

#include <stddef.h>

static int red_of(uint16_t color)
{
    return ((color >> 11) & 0x1F) * 255 / 31;
}

static int green_of(uint16_t color)
{
    return ((color >> 5) & 0x3F) * 255 / 63;
}

static int blue_of(uint16_t color)
{
    return (color & 0x1F) * 255 / 31;
}

static uint16_t pack(int red, int green, int blue)
{
    return (uint16_t)(((red * 31 + 127) / 255) << 11 | ((green * 63 + 127) / 255) << 5 | (blue * 31 + 127) / 255);
}

uint16_t zd_color_dim(uint16_t color, int level)
{
    return zd_color_mix(0x0000, color, level, 15);
}

uint16_t zd_color_mix(uint16_t from, uint16_t to, int amount, int range)
{
    if (amount <= 0) {
        return from;
    }
    if (amount >= range) {
        return to;
    }

    const int from_r = (from >> 11) & 0x1F;
    const int from_g = (from >> 5) & 0x3F;
    const int from_b = from & 0x1F;

    return (uint16_t)((from_r + (((to >> 11) & 0x1F) - from_r) * amount / range) << 11 |
                      (from_g + (((to >> 5) & 0x3F) - from_g) * amount / range) << 5 |
                      (from_b + ((to & 0x1F) - from_b) * amount / range));
}

zd_crop_t zd_image_whole(const zd_image_t *image)
{
    return (zd_crop_t){0, 0, image->width * 256, image->height * 256};
}

zd_crop_t zd_image_fill_crop(const zd_image_t *image, int width, int height)
{
    zd_crop_t crop = zd_image_whole(image);

    if ((int64_t)image->width * height > (int64_t)image->height * width) {
        crop.width = (int32_t)((int64_t)crop.height * width / height);
        crop.x = (image->width * 256 - crop.width) / 2;
    } else {
        crop.height = (int32_t)((int64_t)crop.width * height / width);
        crop.y = (image->height * 256 - crop.height) * 35 / 100;
    }
    return crop;
}

static uint16_t pixel_at(const zd_image_t *image, int x, int y)
{
    if (x < 0) {
        x = 0;
    }
    if (y < 0) {
        y = 0;
    }
    if (x >= image->width) {
        x = image->width - 1;
    }
    if (y >= image->height) {
        y = image->height - 1;
    }
    return image->pixels[(size_t)y * image->width + x];
}

uint16_t zd_image_sample(const zd_image_t *image, const zd_crop_t *crop, int x, int y, int width, int height)
{
    // Sample at pixel centres, so a copy at the original size is exact. The largest
    // artwork across the whole screen is 512 * 256 * 1920, which still fits 32 bits.
    const int32_t fx = crop->x + crop->width * (2 * x + 1) / (2 * width) - 128;
    const int32_t fy = crop->y + crop->height * (2 * y + 1) / (2 * height) - 128;
    const int ix = fx >> 8;
    const int iy = fy >> 8;
    const int ax = fx & 0xFF;
    const int ay = fy & 0xFF;
    const uint16_t top = zd_color_mix(pixel_at(image, ix, iy), pixel_at(image, ix + 1, iy), ax, 256);
    const uint16_t bottom = zd_color_mix(pixel_at(image, ix, iy + 1), pixel_at(image, ix + 1, iy + 1), ax, 256);

    return zd_color_mix(top, bottom, ay, 256);
}

void zd_image_thumbnail(const zd_image_t *image, uint16_t *out, int width, int height)
{
    const zd_crop_t crop = zd_image_fill_crop(image, width, height);

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            out[(size_t)y * width + x] = zd_image_sample(image, &crop, x, y, width, height);
        }
    }
}

// hue_sector places a colour in one of twelve slices of the colour wheel.
static int hue_sector(int red, int green, int blue, int max, int span)
{
    int angle;

    if (max == red) {
        angle = 120 * (green - blue) / span;
    } else if (max == green) {
        angle = 240 + 120 * (blue - red) / span;
    } else {
        angle = 480 + 120 * (red - green) / span;
    }
    return ((angle + 720 + 30) % 720) / 60;
}

uint16_t zd_image_accent(const zd_image_t *image, uint16_t fallback)
{
    enum { GRID = 40, SECTORS = 12, MIN_STRENGTH = 70, MIN_SHARE = 24 };

    struct {
        int32_t weight, red, green, blue;
    } sectors[SECTORS] = {0};
    int best = 0;

    if (!zd_image_valid(image)) {
        return fallback;
    }
    for (int row = 0; row < GRID; ++row) {
        for (int col = 0; col < GRID; ++col) {
            const uint16_t color =
                pixel_at(image, (2 * col + 1) * image->width / (2 * GRID), (2 * row + 1) * image->height / (2 * GRID));
            const int red = red_of(color);
            const int green = green_of(color);
            const int blue = blue_of(color);
            const int max = red > green ? (red > blue ? red : blue) : (green > blue ? green : blue);
            const int min = red < green ? (red < blue ? red : blue) : (green < blue ? green : blue);
            // How far the colour is from grey, which is what makes it memorable.
            const int strength = max - min;

            if (strength < MIN_STRENGTH) {
                continue;
            }
            const int sector = hue_sector(red, green, blue, max, strength);
            sectors[sector].weight += strength;
            sectors[sector].red += red * strength / 16;
            sectors[sector].green += green * strength / 16;
            sectors[sector].blue += blue * strength / 16;
        }
    }
    for (int i = 1; i < SECTORS; ++i) {
        if (sectors[i].weight > sectors[best].weight) {
            best = i;
        }
    }
    if (sectors[best].weight < MIN_SHARE * MIN_STRENGTH) {
        return fallback;
    }

    const int weight = sectors[best].weight / 16;
    int red = sectors[best].red / weight;
    int green = sectors[best].green / weight;
    int blue = sectors[best].blue / weight;
    const int max = red > green ? (red > blue ? red : blue) : (green > blue ? green : blue);

    red = red * 240 / max;
    green = green * 240 / max;
    blue = blue * 240 / max;
    return pack(red, green, blue);
}
