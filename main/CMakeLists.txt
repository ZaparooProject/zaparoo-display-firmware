idf_component_register(
    SRCS
        "app_main.c"
        "board/waveshare_esp32_s3_lcd_driver_board.c"
        "display/hd458002c40.c"
        "input/button.c"
        "input/input.c"
        "protocol/zapdisplay_protocol.c"
        "runtime/session.c"
        "runtime/tick.c"
        "settings/settings.c"
        "ui/canvas.c"
        "ui/generated_fonts.c"
        "ui/generated_logo.c"
        "ui/image.c"
        "ui/layouts.c"
        "ui/jpeg.c"
        "ui/scenes.c"
        "usb/reader_bridge.c"
        "usb/usb_ports.c"
    INCLUDE_DIRS "."
    REQUIRES esp_app_format esp_driver_gpio esp_driver_ledc esp_driver_uart esp_lcd esp_psram esp_timer espressif__esp_tinyusb nvs_flash spi_flash
)

# Drawing a frame is the one thing here that is short of time. The rest keeps the
# default optimization level, which is easier to debug.
set_source_files_properties("ui/canvas.c" "ui/image.c" "ui/jpeg.c" "ui/layouts.c" "ui/scenes.c" "display/hd458002c40.c"
                            PROPERTIES COMPILE_OPTIONS "-O2")
