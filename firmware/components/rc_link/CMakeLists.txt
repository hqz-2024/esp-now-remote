idf_component_register(
    SRCS "rc_link.c"
    INCLUDE_DIRS "include"
    REQUIRES app_config rc_protocol espidf_skills esp_wifi esp_netif esp_event
)
