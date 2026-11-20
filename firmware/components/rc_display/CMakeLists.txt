idf_component_register(
    SRCS "rc_display.c"
    INCLUDE_DIRS "include"
    REQUIRES app_config espidf_skills driver esp_timer
)
