idf_component_register(
    SRCS "tm_engine.c" "tm_profile_json.c"
    INCLUDE_DIRS "include"
    REQUIRES tm_core json freertos esp_timer
)
