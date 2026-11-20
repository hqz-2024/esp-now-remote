idf_component_register(
    SRCS "espidf_skills.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_wifi nvs_flash esp_http_client esp_https_ota esp_driver_gpio
)
