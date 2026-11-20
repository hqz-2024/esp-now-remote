idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES
        app_config
        espidf_skills
        rc_control
        rc_display
        rc_input
        rc_link
        rc_protocol
        esp_timer
)
