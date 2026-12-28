// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#pragma once

#include "esp_err.h"

// The device is one USB plug carrying two serial ports. The first is the
// zapdisplay protocol, on stdin and stdout. The second is a transparent bridge
// to the UART on the board's header, where an NFC reader can be wired, so a host
// drives that reader exactly as if it had its own USB adapter.
//
// zd_usb_ports_init brings both up and moves stdin and stdout onto the first.
// Call it only once the protocol loop is ready to run: the ports do not exist
// for the host until then, so nothing can be sent before something will read it.
esp_err_t zd_usb_ports_init(void);
