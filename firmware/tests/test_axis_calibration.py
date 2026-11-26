import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
APP_CONFIG = ROOT / "components" / "app_config" / "include" / "app_config.h"
RC_INPUT = ROOT / "components" / "rc_input" / "rc_input.c"
REMOTE_UI = ROOT / "remote" / "main" / "main.c"


def read_int_define(source, name):
    match = re.search(rf"#define\s+{name}\s+\(?(-?\d+)\)?", source)
    if match is None:
        raise AssertionError(f"missing define {name}")
    return int(match.group(1))


def read_float_define(source, name):
    match = re.search(rf"#define\s+{name}\s+([0-9]*\.?[0-9]+)f", source)
    if match is None:
        raise AssertionError(f"missing float define {name}")
    return float(match.group(1))


def piecewise_map(value, minimum, center, maximum):
    if value == center:
        return 0
    if value < center:
        return int((value - center) * 1000 / (center - minimum))
    return int((value - center) * 1000 / (maximum - center))


def deadzone_delta(axis_mv, center_mv, deadzone_mv):
    delta = axis_mv - center_mv
    if abs(delta) <= deadzone_mv:
        return 0
    return delta


class AxisCalibrationContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.config = APP_CONFIG.read_text(encoding="utf-8")
        cls.input_source = RC_INPUT.read_text(encoding="utf-8")
        cls.remote_ui = REMOTE_UI.read_text(encoding="utf-8")

    def axis(self, prefix, expected_min, expected_center, expected_max):
        minimum = read_int_define(self.config, f"RC_AXIS_{prefix}_MIN_OUT")
        center = read_int_define(self.config, f"RC_AXIS_{prefix}_CENTER_OUT")
        maximum = read_int_define(self.config, f"RC_AXIS_{prefix}_MAX_OUT")
        self.assertEqual((minimum, center, maximum),
                         (expected_min, expected_center, expected_max))
        self.assertEqual(piecewise_map(center, minimum, center, maximum), 0)
        self.assertEqual(piecewise_map(minimum, minimum, center, maximum), -1000)
        self.assertEqual(piecewise_map(maximum, minimum, center, maximum), 1000)

    def test_all_axis_calibrations_are_centered_and_symmetric(self):
        for prefix in ("LX", "LY", "RX", "RY"):
            minimum = read_int_define(self.config, f"RC_AXIS_{prefix}_MIN_OUT")
            center = read_int_define(self.config, f"RC_AXIS_{prefix}_CENTER_OUT")
            maximum = read_int_define(self.config, f"RC_AXIS_{prefix}_MAX_OUT")
            self.assertLess(minimum, center)
            self.assertLess(center, maximum)
            self.assertEqual(center, 0)
            self.assertEqual(
                piecewise_map(minimum, minimum, center, maximum),
                -1000,
            )
            self.assertEqual(
                piecewise_map(maximum, minimum, center, maximum),
                1000,
            )

    def test_runtime_applies_axis_specific_calibration(self):
        self.assertIn("calibrate_axis_range", self.input_source)

    def test_hud_displays_calibrated_full_scale_axis_positions(self):
        self.assertIn("state->left_x", self.remote_ui)
        self.assertIn("state->right_y", self.remote_ui)
        self.assertIn("state->right_x", self.remote_ui)

    def test_remote_recalibrates_centers_every_boot(self):
        self.assertNotIn(
            "if (!rc_input_centers_ready())",
            self.remote_ui,
            "stale persisted centers must not skip startup centering",
        )
        self.assertIn(
            "rc_input_calibrate_centers(RC_JOY_CENTER_CAL_SAMPLES)",
            self.remote_ui,
        )

    def test_calibration_is_centered_after_runtime_normalization(self):
        for prefix in ("LX", "LY", "RX", "RY"):
            center = read_int_define(self.config, f"RC_AXIS_{prefix}_CENTER_OUT")
            self.assertEqual(
                center,
                0,
                f"{prefix} calibration must be relative to the freshly measured center",
            )

    def test_axis_diagnostics_log_raw_voltage_and_corrected_output(self):
        self.assertIn("axis mv LX=%d LY=%d RX=%d RY=%d", self.input_source)
        self.assertIn("out LX=%d LY=%d RX=%d RY=%d", self.input_source)

    def test_all_four_axes_use_the_configured_millivolt_deadzone(self):
        deadzone = read_int_define(self.config, "RC_JOY_DEADZONE_MV")
        self.assertGreater(deadzone, 0)
        self.assertLess(deadzone, read_int_define(self.config, "RC_JOY_ADC_MAX_MV") // 2)
        for delta in (-deadzone - 1, -deadzone, 0, deadzone, deadzone + 1):
            axis_mv = 1200 + delta
            expected = 0 if abs(delta) <= deadzone else delta
            self.assertEqual(
                deadzone_delta(axis_mv, 1200, deadzone),
                expected,
                f"unexpected deadzone behavior at {axis_mv} mV",
            )
        self.assertIn("RC_JOY_DEADZONE_MV", self.input_source)
        self.assertNotIn("RC_JOY_DEADZONE_PERMILLE", self.input_source)

    def test_all_four_axes_are_low_pass_filtered_at_voltage_layer(self):
        alpha = read_float_define(self.config, "RC_JOY_LOWPASS_ALPHA")
        self.assertGreater(alpha, 0.0)
        self.assertLessEqual(alpha, 0.25)
        self.assertIn("static float s_filtered_mv[AXIS_COUNT]", self.input_source)
        compact_source = re.sub(r"\s+", " ", self.input_source)
        self.assertIn(
            "s_filtered_mv[axis] += "
            "(axis_mv[axis] - s_filtered_mv[axis]) * RC_JOY_LOWPASS_ALPHA",
            compact_source,
        )

    def test_diagnostics_expose_filtered_axis_voltage(self):
        self.assertIn("f LX=%d LY=%d RX=%d RY=%d", self.input_source)


if __name__ == "__main__":
    unittest.main()
