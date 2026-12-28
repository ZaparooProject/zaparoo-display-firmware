// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#include "usb/reader_bridge.h"
#include "board/board.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tinyusb_cdc_acm.h"
#include "tusb.h"

static const char *TAG = "reader_port";

enum {
    READER_UART = UART_NUM_1,
    DEFAULT_BAUD = 115200, // A PN532 in HSU mode powers up at this rate.
    MIN_BAUD = 1200,
    MAX_BAUD = 921600,
    CHUNK_BYTES = 256,
    UART_BUFFER_BYTES = 1024,
    TASK_STACK_BYTES = 3072,
    // Above the main task, which spends half a second at a time drawing a frame.
    // A PN532 host times out waiting for an acknowledgement long before that.
    TASK_PRIORITY = ZD_USB_TASK_PRIORITY - 1,
    UART_POLL_MS = 10,
    // How long a host that has stopped reading can hold up the reader's output
    // before it is dropped. Holding it longer would only deliver a stale reply.
    HOST_WRITE_TIMEOUT_MS = 200,
};

static int s_port;
static TaskHandle_t s_to_reader_task;

static void on_receive(int port, cdcacm_event_t *event)
{
    (void)port;
    (void)event;
    xTaskNotifyGive(s_to_reader_task);
}

// The host sets the rate for a reader that has been switched away from the
// default. The rest of the line coding is ignored: every supported reader is 8N1.
static void on_line_coding(int port, cdcacm_event_t *event)
{
    const uint32_t baud = event->line_coding_changed_data.p_line_coding->bit_rate;

    (void)port;
    if (baud >= MIN_BAUD && baud <= MAX_BAUD) {
        uart_set_baudrate(READER_UART, baud);
    }
}

static void to_reader_task(void *arg)
{
    uint8_t chunk[CHUNK_BYTES];

    (void)arg;
    while (true) {
        size_t length = 0;

        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        while (tinyusb_cdcacm_read(s_port, chunk, sizeof(chunk), &length) == ESP_OK && length > 0) {
            // Blocks while the UART buffer is full, which leaves the rest in the
            // USB buffer and slows the host down instead of losing bytes.
            uart_write_bytes(READER_UART, chunk, length);
        }
    }
}

static void send_to_host(const uint8_t *data, size_t length)
{
    const TickType_t started = xTaskGetTickCount();
    size_t sent = 0;

    while (sent < length) {
        if (!tud_cdc_n_connected((uint8_t)s_port)) {
            return;
        }
        sent += tinyusb_cdcacm_write_queue(s_port, data + sent, length - sent);
        tinyusb_cdcacm_write_flush(s_port, 0);
        if (sent < length) {
            if (xTaskGetTickCount() - started > pdMS_TO_TICKS(HOST_WRITE_TIMEOUT_MS)) {
                return;
            }
            vTaskDelay(1);
        }
    }
}

static void to_host_task(void *arg)
{
    uint8_t chunk[CHUNK_BYTES];

    (void)arg;
    while (true) {
        // Wait for the first byte, then take whatever came with it, so a short
        // reply goes out at once rather than waiting to fill the chunk.
        if (uart_read_bytes(READER_UART, chunk, 1, portMAX_DELAY) != 1) {
            continue;
        }
        size_t waiting = 0;
        uart_get_buffered_data_len(READER_UART, &waiting);
        if (waiting > sizeof(chunk) - 1) {
            waiting = sizeof(chunk) - 1;
        }
        const int more =
            waiting > 0 ? uart_read_bytes(READER_UART, chunk + 1, waiting, pdMS_TO_TICKS(UART_POLL_MS)) : 0;
        send_to_host(chunk, 1 + (size_t)(more > 0 ? more : 0));
    }
}

esp_err_t zd_reader_bridge_init(int port)
{
    const zd_board_uart_pins_t *pins = &zd_board_get_profile()->reader;
    const uart_config_t uart = {
        .baud_rate = DEFAULT_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    s_port = port;
    ESP_RETURN_ON_ERROR(uart_driver_install(READER_UART, UART_BUFFER_BYTES, UART_BUFFER_BYTES, 0, NULL, 0), TAG,
                        "UART driver failed");
    ESP_RETURN_ON_ERROR(uart_param_config(READER_UART, &uart), TAG, "UART config failed");
    ESP_RETURN_ON_ERROR(uart_set_pin(READER_UART, pins->tx, pins->rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE), TAG,
                        "UART pins failed");
    // With no reader wired the input floats, and would otherwise read as noise.
    ESP_RETURN_ON_ERROR(gpio_pullup_en(pins->rx), TAG, "UART pull-up failed");

    ESP_RETURN_ON_FALSE(xTaskCreatePinnedToCore(to_reader_task, "to_reader", TASK_STACK_BYTES, NULL, TASK_PRIORITY,
                                                &s_to_reader_task, ZD_USB_CORE) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "task failed");
    ESP_RETURN_ON_FALSE(xTaskCreatePinnedToCore(to_host_task, "to_host", TASK_STACK_BYTES, NULL, TASK_PRIORITY, NULL,
                                                ZD_USB_CORE) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "task failed");

    const tinyusb_config_cdcacm_t config = {
        .cdc_port = (tinyusb_cdcacm_itf_t)port,
        .callback_rx = on_receive,
        .callback_line_coding_changed = on_line_coding,
    };
    return tinyusb_cdcacm_init(&config);
}
