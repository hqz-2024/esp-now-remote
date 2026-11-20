idf_component_register(
    SRCS "rc_receiver.c"
    INCLUDE_DIRS "include"
    REQUIRES app_config rc_protocol esp_timer nvs_flash
)
