idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES
        app_config
        espidf_skills
        rc_battery
        rc_link
        rc_outputs
        rc_protocol
        rc_receiver
        esp_timer
)
