// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#pragma once

#include <stdint.h>
#include <stddef.h>

// zd_jpeg_decode unpacks a baseline JPEG into little-endian RGB565, no larger than the
// given bounds. It returns a buffer in PSRAM for the caller to free, or NULL when the
// image is damaged, of a kind the decoder does not know, or too large.
uint16_t *zd_jpeg_decode(const uint8_t *data, size_t length, int max_width, int max_height, int *width, int *height);
