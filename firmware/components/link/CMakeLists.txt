if(IDF_TARGET STREQUAL "esp32s3")
    idf_component_register(SRCS "link.c" "channel.c" INCLUDE_DIRS "include"
        REQUIRES common esp_wifi esp_netif esp_event mbedtls lwip)
endif()
