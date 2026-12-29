// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#include "usb/usb_ports.h"
#include "usb/reader_bridge.h"

#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/rtc_cntl_reg.h"
#include "tinyusb.h"
#include "tinyusb_cdc_acm.h"
#include "tinyusb_console.h"
#include "tinyusb_default_config.h"
#include "tusb.h"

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

// How long a host gets between opening the port and hearing anything it did not
// ask for. Setting a port up takes it a few milliseconds.
#define HOST_SETTLE_US (250 * 1000)

// The most one read takes. More than the library's buffer holds, so never the limit.
#define READ_MAX_BYTES 32768

// The task to wake when something arrives.
static _Atomic(TaskHandle_t) s_display_reader;

static atomic_bool s_host_open;
static atomic_uint s_host_session;
static _Atomic int64_t s_host_opened_us;

// on_display_line_state starts each host with a clean port, in both directions:
// whatever was left over belonged to the one before. It runs as the host opens the
// port, ahead of anything the host can send.
static void on_display_line_state(int port, cdcacm_event_t *event)
{
    const bool open = event->line_state_changed_data.dtr;

    if (open == atomic_load(&s_host_open)) {
        return;
    }
    if (open) {
        tud_cdc_n_write_clear((uint8_t)port);
        tud_cdc_n_read_flush((uint8_t)port);
        atomic_store(&s_host_opened_us, esp_timer_get_time());
        atomic_fetch_add(&s_host_session, 1);
    }
    atomic_store(&s_host_open, open);
}

bool zd_usb_host_listening(void)
{
    return atomic_load(&s_host_open) && esp_timer_get_time() - atomic_load(&s_host_opened_us) > HOST_SETTLE_US;
}

unsigned zd_usb_host_session(void)
{
    return atomic_load(&s_host_session);
}

// The log shares the display port, so it is unprompted output like any other.
static int log_to_host(const char *format, va_list args)
{
    return zd_usb_host_listening() ? vprintf(format, args) : 0;
}

static void on_display_receive(int port, cdcacm_event_t *event)
{
    const TaskHandle_t reader = atomic_load(&s_display_reader);

    (void)port;
    (void)event;
    if (reader != NULL) {
        xTaskNotifyGive(reader);
    }
}

size_t zd_usb_read(void *buffer, size_t size)
{
    // The library counts in 16 bits. A read of nothing still matters: it is what asks
    // the host for more once there is room.
    return tud_cdc_n_read(TINYUSB_CDC_ACM_0, buffer, size < READ_MAX_BYTES ? size : READ_MAX_BYTES);
}

char *zd_usb_gets(char *buffer, size_t size)
{
    size_t used = 0;

    while (used + 1 < size) {
        const int32_t c = tud_cdc_n_read_char(TINYUSB_CDC_ACM_0);
        if (c < 0) {
            break;
        }
        if (c == '\0') {
            continue; // Never part of a command, and would hide what follows it.
        }
        buffer[used++] = (char)c;
        if (c == '\n') {
            break;
        }
    }
    buffer[used] = '\0';
    return used > 0 ? buffer : NULL;
}

void zd_usb_wait_readable(unsigned milliseconds)
{
    atomic_store(&s_display_reader, xTaskGetCurrentTaskHandle());
    // Checked after registering, so data arriving in between is not slept through.
    if (tud_cdc_n_available(TINYUSB_CDC_ACM_0) == 0) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(milliseconds));
    }
}

static esp_err_t init_serial_number(void)
{
    uint8_t mac[6];

    ESP_RETURN_ON_ERROR(esp_efuse_mac_get_default(mac), TAG, "read MAC failed");
    snprintf(s_serial, sizeof(s_serial), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return ESP_OK;
}

void zd_usb_restart_to_bootloader(void)
{
    // Leave the bus long enough for the host to notice, then hand the connector
    // back to the chip's own peripheral. Both flags live in the RTC domain, which
    // a software restart does not clear.
    tud_disconnect();
    vTaskDelay(pdMS_TO_TICKS(200));
    REG_CLR_BIT(RTC_CNTL_USB_CONF_REG, RTC_CNTL_SW_HW_USB_PHY_SEL | RTC_CNTL_SW_USB_PHY_SEL);
    REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
    esp_restart();
}

esp_err_t zd_usb_ports_init(void)
{
    ESP_RETURN_ON_ERROR(init_serial_number(), TAG, "serial number failed");

    tinyusb_config_t config = TINYUSB_DEFAULT_CONFIG();
    config.task.priority = ZD_USB_TASK_PRIORITY;
    config.task.xCoreID = ZD_USB_CORE;
    config.descriptor.string = s_strings;
    config.descriptor.string_count = STR_COUNT;
    config.descriptor.full_speed_config = s_configuration;
    ESP_RETURN_ON_ERROR(tinyusb_driver_install(&config), TAG, "USB driver failed");

    const tinyusb_config_cdcacm_t display = {
        .cdc_port = TINYUSB_CDC_ACM_0,
        .callback_rx = on_display_receive,
        .callback_line_state_changed = on_display_line_state,
    };
    ESP_RETURN_ON_ERROR(tinyusb_cdcacm_init(&display), TAG, "display port failed");
    ESP_RETURN_ON_ERROR(zd_reader_bridge_init(TINYUSB_CDC_ACM_1), TAG, "reader port failed");
    ESP_RETURN_ON_ERROR(tinyusb_console_init(TINYUSB_CDC_ACM_0), TAG, "console failed");

    esp_log_set_vprintf(log_to_host);
    return ESP_OK;
}
