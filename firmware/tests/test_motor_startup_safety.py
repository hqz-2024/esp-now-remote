import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
RC_MOTOR = ROOT / "components" / "rc_outputs" / "rc_motor.c"


class MotorStartupSafetyContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = RC_MOTOR.read_text(encoding="utf-8")

    def test_motor_gates_are_driven_low_before_ledc_attachment(self):
        precharge = self.source.index("gpio_set_level(RC_RX_MOTOR1_GPIO, 0)")
        ledc_timer = self.source.index("ledc_timer_config(&timer)")
        self.assertLess(precharge, ledc_timer)
        self.assertIn("gpio_set_level(RC_RX_MOTOR2_GPIO, 0)", self.source)

    def test_each_motor_channel_is_stopped_low_during_initialization(self):
        self.assertIn(
            "ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0)",
            self.source,
        )
        self.assertIn(
            "ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0)",
            self.source,
        )

    def test_motor_stop_uses_hardware_idle_low(self):
        stop_body = self.source[self.source.index("esp_err_t rc_motor_stop(void)"):]
        self.assertIn("LEDC_CHANNEL_0, 0", stop_body)
        self.assertIn("LEDC_CHANNEL_1, 0", stop_body)


if __name__ == "__main__":
    unittest.main()
