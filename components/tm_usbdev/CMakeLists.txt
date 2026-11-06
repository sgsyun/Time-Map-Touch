idf_component_register(
    SRCS "tm_usbdev.c"
    INCLUDE_DIRS "include"
    REQUIRES tm_core esp_tinyusb esp_timer freertos
)
