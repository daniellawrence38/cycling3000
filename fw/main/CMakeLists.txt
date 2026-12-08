idf_component_register(
    SRCS main.c link_gatt.c sensors.c hal_esp.c hal_display_esp.c hal_i2c_esp.c hal_touch_esp.c hal_nrf_esp.c nrf_proto.c hal_gnss_esp.c nmea.c ble_parse.c sens_logic.c fs_null.c hal_fs_esp.c fat_probe.c dump_fmt.c emmc_dump_esp.c mem_esp.c log_file_esp.c
    INCLUDE_DIRS .
    PRIV_REQUIRES cc700 lvgl__lvgl bt esp_app_format esp_timer esp_system esp_lcd esp_driver_gpio esp_driver_ledc esp_driver_i2c esp_driver_uart fatfs sdmmc esp_driver_sdmmc esp_driver_usb_serial_jtag)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
# make fw-export builds the /CC700 read-out with -DCC700_FS_EMMC_MODE=4 (board_pins.h).
if(DEFINED CC700_FS_EMMC_MODE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FS_EMMC_MODE=${CC700_FS_EMMC_MODE})
endif()
# make fw-tonefind builds the bell tone finder with -DCC700_BELL_TONE_FINDER=1 (board_pins.h).
if(DEFINED CC700_BELL_TONE_FINDER)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BELL_TONE_FINDER=${CC700_BELL_TONE_FINDER})
endif()
# make fw-lcdvendor builds with -DCC700_LCD_VENDOR_INIT=1 (board_pins.h): the ST7789 vendor register init.
if(DEFINED CC700_LCD_VENDOR_INIT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LCD_VENDOR_INIT=${CC700_LCD_VENDOR_INIT})
endif()
# LVGL's allocator lives in mem_esp.c (CONFIG_LV_USE_CUSTOM_MALLOC). liblvgl.a is linked after this
# component and nothing here calls lv_malloc_core, so without this the archive member that defines it
# might never be pulled in and the link would fail with undefined lv_*_core symbols.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u lv_malloc_core")
# The phone link's IDF-free helpers (host-tested by core/tests/test_fw_phone_bond.c). Kept off the SRCS
# line above so that branches adding sources there merge without a conflict.
target_sources(${COMPONENT_LIB} PRIVATE phone_bond.c link_trace.c boot_logic.c boot_guard.c)
# ANT+ sensors (QUESTIONS Q61): the pure page decoders and manager, and the glue to the nRF task.
target_sources(${COMPONENT_LIB} PRIVATE ant_pages.c ant_mgr.c ant_esp.c)
