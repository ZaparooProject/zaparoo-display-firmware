// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#pragma once

#include "esp_err.h"

// zd_reader_bridge_init connects a USB serial port to the UART on the board's
// header. Bytes pass through unread in both directions, so whatever is wired
// there is the host's business: the firmware holds no NFC code and works the
// same with nothing attached.
esp_err_t zd_reader_bridge_init(int port);
