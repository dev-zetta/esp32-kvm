if(IDF_TARGET STREQUAL "esp32s3")
    set(input_src "usb_inputs.c")
    set(input_deps usb)
elseif(IDF_TARGET STREQUAL "esp32")
    set(input_src "bt_inputs.c")
    set(input_deps esp_hid bt nvs_flash esp_timer)
endif()
idf_component_register(SRCS report.c ${input_src}
                       INCLUDE_DIRS include
                       REQUIRES common json
                       PRIV_REQUIRES ${input_deps})
