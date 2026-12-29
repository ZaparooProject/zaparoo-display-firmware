// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

// The device is one USB plug carrying two serial ports. The first is the
// zapdisplay protocol: stdout carries what the device says, and zd_usb_read what it
// hears. The second is a transparent bridge to the UART on the board's header, where
// an NFC reader can be wired, so a host drives that reader exactly as if it had its
// own USB adapter.
//
// zd_usb_ports_init brings both up and moves stdout onto the first.
// Call it only once the protocol loop is ready to run: the ports do not exist
// for the host until then, so nothing can be sent before something will read it.
esp_err_t zd_usb_ports_init(void);

// zd_usb_host_listening reports whether a host has the display port open and has
// had time to set it up. Anything the device says unprompted must wait for this.
//
// A host's terminal layer starts a newly plugged port in echo mode, and leaves it
// there until the program that opened it says otherwise. Output already waiting at
// that moment is sent straight back as if the host had typed it, and ends up in
// front of the host's first command.
bool zd_usb_host_listening(void);

// zd_usb_host_session changes each time a host opens the display port, so a reader
// can tell that a half-received line came from the one before.
unsigned zd_usb_host_session(void);

// zd_usb_read takes up to size bytes that have already arrived on the display port,
// and returns how many. It goes around stdin, whose driver hands over one byte at a
// time and stops at every byte that happens to look like a line ending: a cover took
// several times longer to receive that way than to send.
size_t zd_usb_read(void *buffer, size_t size);

// zd_usb_gets reads like fgets: up to and including a newline, or what has arrived so
// far. It returns NULL when nothing has.
char *zd_usb_gets(char *buffer, size_t size);

// zd_usb_wait_readable sleeps until more arrives on the display port, or the time is
// up. Only the protocol task may call it.
void zd_usb_wait_readable(unsigned milliseconds);

// zd_usb_restart_to_bootloader restarts into the chip's ROM download mode, ready
// for a flashing tool. The chip's own USB peripheral cannot do that on a tool's
// request while the firmware has the connector.
void zd_usb_restart_to_bootloader(void) __attribute__((noreturn));
