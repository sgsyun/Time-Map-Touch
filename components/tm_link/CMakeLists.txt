idf_component_register(
    SRCS "tm_link.c"
    INCLUDE_DIRS "include"
    REQUIRES tm_core esp_driver_uart freertos esp_timer
)
