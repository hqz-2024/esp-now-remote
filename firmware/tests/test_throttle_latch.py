import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
APP_CONFIG = ROOT / "components" / "app_config" / "include" / "app_config.h"
RC_CONTROL = ROOT / "components" / "rc_control" / "rc_control.c"
REMOTE_UI = ROOT / "remote" / "main" / "main.c"


def read_int_define(source, name):
    match = re.search(rf"#define\s+{name}\s+\(?(-?\d+)\)?", source)
    if match is None:
        raise AssertionError(f"missing define {name}")
    return int(match.group(1))


def integrate_throttle(current, stick_permille, dt_seconds, rate_per_second):
    delta = int(stick_permille * rate_per_second * dt_seconds / 1000)
    return max(0, min(1000, current + delta))


class LatchedThrottleContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.config = APP_CONFIG.read_text(encoding="utf-8")
        cls.control = RC_CONTROL.read_text(encoding="utf-8")
        cls.remote_ui = REMOTE_UI.read_text(encoding="utf-8")

    def test_full_up_stick_increases_throttle_at_configured_rate(self):
        rate = read_int_define(
            self.config, "RC_THROTTLE_INTEGRAL_PERMILLE_PER_SECOND"
        )
        self.assertEqual(rate, 600)
        self.assertEqual(integrate_throttle(0, 1000, 0.5, rate), 300)
        self.assertGreater(
            integrate_throttle(0, 500, 0.5, rate),
            integrate_throttle(0, 250, 0.5, rate),
        )

    def test_center_stick_holds_current_throttle(self):
        self.assertEqual(integrate_throttle(437, 0, 1.0, 600), 437)

    def test_down_stick_decreases_and_output_is_clamped(self):
        self.assertEqual(integrate_throttle(437, -500, 0.5, 600), 287)
        self.assertEqual(integrate_throttle(10, -1000, 1.0, 600), 0)
        self.assertEqual(integrate_throttle(990, 1000, 1.0, 600), 1000)

    def test_runtime_uses_time_based_integrator(self):
        self.assertIn("integrate_latched_throttle(", self.control)
        self.assertIn("s_last_input_us", self.control)
        self.assertIn(
            "RC_THROTTLE_INTEGRAL_PERMILLE_PER_SECOND",
            self.control,
        )

    def test_throttle_can_be_adjusted_for_setup_without_receiver_link(self):
        compact = re.sub(r"\s+", " ", self.control)
        self.assertIn(
            "if (s_state.pca9554_ok) { "
            "s_state.throttle_permille = integrate_latched_throttle(",
            compact,
        )

    def test_arming_checks_latched_throttle_not_stick_position(self):
        self.assertNotIn(
            "input->left_y <= RC_ARM_LOW_THROTTLE_PERMILLE",
            self.control,
        )
        self.assertIn(
            "s_state.throttle_permille <= RC_ARM_LOW_THROTTLE_PERMILLE",
            self.control,
        )

    def test_safety_paths_force_latched_throttle_to_zero(self):
        self.assertGreaterEqual(
            self.control.count("s_state.throttle_permille = 0;"),
            3,
        )

    def test_safe_hud_distinguishes_held_throttle_from_zero(self):
        self.assertIn('"THROTTLE HOLD"', self.remote_ui)


if __name__ == "__main__":
    unittest.main()
