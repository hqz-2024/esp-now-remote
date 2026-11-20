idf_component_register(
    SRCS
        "rc_motor.c"
        "rc_servo.c"
        "rc_status_led.c"
    INCLUDE_DIRS "include"
    REQUIRES app_config driver
)
