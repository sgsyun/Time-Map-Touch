idf_component_register(
    SRCS "tm_web.c"
    INCLUDE_DIRS "include"
    REQUIRES
        tm_core
        tm_engine
        tm_store
        tm_usbdev
        tm_link
        json
        esp_http_server
        esp_wifi
        esp_netif
        esp_event
        esp_timer
        nvs_flash
        freertos
    EMBED_FILES "www/index.html" "www/app.css" "www/app.js"
)
