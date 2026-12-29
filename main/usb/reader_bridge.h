// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#pragma once

#include "esp_err.h"
#include "sdkconfig.h"

// Every task that touches a USB port runs on this core, below the USB task itself.
// TinyUSB marks a port free before it has stored what just arrived, and a task
// reading in between makes it accept more than there is room for: the extra bytes
// are dropped and an upload stalls. On one core the USB task always finishes first.
// The main task, which reads the display's port, is held here by
// CONFIG_ESP_MAIN_TASK_AFFINITY_CPU0.
#define ZD_USB_CORE 0
#define ZD_USB_TASK_PRIORITY 7
#if !CONFIG_ESP_MAIN_TASK_AFFINITY_CPU0
#error "the main task must share a core with the USB task"
#endif

// zd_reader_bridge_init connects a USB serial port to the UART on the board's
// header. Bytes pass through unread in both directions, so whatever is wired
// there is the host's business: the firmware holds no NFC code and works the
// same with nothing attached.
esp_err_t zd_reader_bridge_init(int port);
