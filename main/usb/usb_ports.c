// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#include "usb/usb_ports.h"
#include "usb/reader_bridge.h"

#include <stdint.h>
#include <stdio.h>

#include "esp_check.h"
#include "esp_mac.h"
#include "tinyusb.h"
#include "tinyusb_cdc_acm.h"
#include "tinyusb_console.h"
#include "tinyusb_default_config.h"
#include "tusb.h"
#include "vfs_tinyusb.h"

static const char *TAG = "usb";

// The order is the wire contract: hosts that number a composite device's ports
// see the display first.
enum {
    ITF_DISPLAY = 0,
    ITF_DISPLAY_DATA,
    ITF_READER,
    ITF_READER_DATA,
    ITF_TOTAL,
};

enum {
    EP_DISPLAY_NOTIFY = 1,
    EP_DISPLAY_DATA,
    EP_READER_NOTIFY,
    EP_READER_DATA,
};

enum {
    STR_LANGUAGE = 0,
    STR_MANUFACTURER,
    STR_PRODUCT,
    STR_SERIAL,
    STR_DISPLAY,
    STR_READER,
    STR_COUNT,
};

enum {
    NOTIFY_PACKET_SIZE = 8,
    DATA_PACKET_SIZE = 64,
    // The panel backlight, the ESP32-S3 and an NFC reader's field together.
    BUS_POWER_MA = 500,
    CONFIG_LENGTH = TUD_CONFIG_DESC_LEN + 2 * TUD_CDC_DESC_LEN,
};

static char s_serial[13];

// The interface names are how a host tells the two ports apart, because they
// share one vendor ID, product ID and serial number. Zaparoo Core matches on
// them, so renaming one is a protocol change.
static const char *s_strings[STR_COUNT] = {
    [STR_LANGUAGE] = (const char[]){0x09, 0x04}, // English
    [STR_MANUFACTURER] = "Zaparoo",
    [STR_PRODUCT] = "Zaparoo Display",
    [STR_SERIAL] = s_serial,
    [STR_DISPLAY] = "Zaparoo Display",
    [STR_READER] = "Zaparoo Reader Port",
};

static const uint8_t s_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_TOTAL, 0, CONFIG_LENGTH, 0, BUS_POWER_MA),
    TUD_CDC_DESCRIPTOR(ITF_DISPLAY, STR_DISPLAY, 0x80 | EP_DISPLAY_NOTIFY, NOTIFY_PACKET_SIZE, EP_DISPLAY_DATA,
                       0x80 | EP_DISPLAY_DATA, DATA_PACKET_SIZE),
    TUD_CDC_DESCRIPTOR(ITF_READER, STR_READER, 0x80 | EP_READER_NOTIFY, NOTIFY_PACKET_SIZE, EP_READER_DATA,
                       0x80 | EP_READER_DATA, DATA_PACKET_SIZE),
};

// on_display_line_state drops output nobody was there to read. With no host the
// transmit buffer fills with READY heartbeats, and a host opening the port would
// otherwise start its session by reading a backlog.
static void on_display_line_state(int port, cdcacm_event_t *event)
{
    if (event->line_state_changed_data.dtr) {
        tud_cdc_n_write_clear((uint8_t)port);
    }
}

static esp_err_t init_serial_number(void)
{
    uint8_t mac[6];

    ESP_RETURN_ON_ERROR(esp_efuse_mac_get_default(mac), TAG, "read MAC failed");
    snprintf(s_serial, sizeof(s_serial), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return ESP_OK;
}

esp_err_t zd_usb_ports_init(void)
{
    ESP_RETURN_ON_ERROR(init_serial_number(), TAG, "serial number failed");

    tinyusb_config_t config = TINYUSB_DEFAULT_CONFIG();
    config.descriptor.string = s_strings;
    config.descriptor.string_count = STR_COUNT;
    config.descriptor.full_speed_config = s_configuration;
    ESP_RETURN_ON_ERROR(tinyusb_driver_install(&config), TAG, "USB driver failed");

    const tinyusb_config_cdcacm_t display = {
        .cdc_port = TINYUSB_CDC_ACM_0,
        .callback_line_state_changed = on_display_line_state,
    };
    ESP_RETURN_ON_ERROR(tinyusb_cdcacm_init(&display), TAG, "display port failed");
    ESP_RETURN_ON_ERROR(zd_reader_bridge_init(TINYUSB_CDC_ACM_1), TAG, "reader port failed");
    ESP_RETURN_ON_ERROR(tinyusb_console_init(TINYUSB_CDC_ACM_0), TAG, "console failed");

    // Raw asset payloads share this stream with command lines, so received bytes
    // must arrive exactly as sent.
    esp_vfs_tusb_cdc_set_rx_line_endings(ESP_LINE_ENDINGS_LF);
    return ESP_OK;
}
