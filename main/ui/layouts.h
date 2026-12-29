// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#pragma once

#include <stdbool.h>

#include "ui/canvas.h"
#include "ui/state.h"

// The layouts a person flips through, and the attract screen shown when nothing is
// running. Like every scene they are pure functions of the state. dx and dy are the
// retention offset, applied to everything that would otherwise rest in one place.

void zd_layout_draw_playing(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy);

void zd_layout_draw_attract(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy, bool headline,
                            bool clock, bool last_played);
