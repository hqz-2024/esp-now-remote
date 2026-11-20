idf_component_register(
    SRCS "rc_control.c"
    INCLUDE_DIRS "include"
    REQUIRES app_config rc_protocol rc_input esp_timer
)
