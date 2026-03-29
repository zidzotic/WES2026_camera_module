idf_component_register(SRCS take_picture.c link_crc.c uart_link_slave.c
                        PRIV_INCLUDE_DIRS .
                        PRIV_REQUIRES nvs_flash esp_psram fatfs sdmmc wifi_station) 
