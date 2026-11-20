idf_component_register(
    SRCS "rc_input.c"
    INCLUDE_DIRS "include"
    REQUIRES app_config rc_protocol espidf_skills driver nvs_flash esp_adc esp_timer
)
