idf_component_register(SRCS "router.c" "management.c" "settings.c" "wire.c" "serial.c"
    INCLUDE_DIRS "include" REQUIRES json nvs_flash esp_driver_uart esp_timer esp_hw_support esp_app_format)
