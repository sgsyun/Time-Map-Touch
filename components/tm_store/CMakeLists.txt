idf_component_register(
    SRCS "tm_store.c"
    INCLUDE_DIRS "include"
    REQUIRES tm_core tm_engine spiffs json
)
