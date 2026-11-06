if(CONFIG_TM_ROLE_MAIN)
    set(TM_APP_SRC "main_main.c")
else()
    set(TM_APP_SRC "main_input.c")
endif()

idf_component_register(
    SRCS ${TM_APP_SRC}
    INCLUDE_DIRS "."
    REQUIRES
        tm_core
        tm_link
        tm_engine
        tm_store
        tm_usbdev
        tm_usbhost
        tm_web
        nvs_flash
        esp_timer
        esp_driver_gpio
        freertos
)
