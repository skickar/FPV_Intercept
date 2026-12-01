set(app "${CMAKE_CURRENT_LIST_DIR}/../../../main")
idf_component_register(SRCS "bringup.c" "${app}/fpv_lcd.c" "${app}/fpv_sd.c"
    PRIV_INCLUDE_DIRS "${app}"
    REQUIRES esp_lcd esp_driver_spi esp_driver_i2c esp_driver_gpio esp_psram fatfs sdmmc
             esp_driver_sdspi nvs_flash esp_timer esp_driver_usb_serial_jtag esp_rom)
