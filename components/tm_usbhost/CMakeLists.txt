idf_component_register(
    SRCS "tm_usbhost.c"
    INCLUDE_DIRS "include"
    REQUIRES tm_core tm_link usb_host_hid usb freertos esp_timer
)
