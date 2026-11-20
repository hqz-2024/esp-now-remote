import re
import unittest
from pathlib import Path


FIRMWARE_ROOT = Path(__file__).resolve().parents[1]
APP_CONFIG = FIRMWARE_ROOT / "components" / "app_config" / "include" / "app_config.h"
LCD_DRIVER = FIRMWARE_ROOT / "components" / "rc_display" / "rc_display.c"


class LcdInitContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.config = APP_CONFIG.read_text(encoding="utf-8")
        cls.driver = LCD_DRIVER.read_text(encoding="utf-8")

    def test_landscape_window_uses_reference_panel_offsets(self):
        self.assertRegex(self.config, r"#define\s+RC_TX_LCD_X_OFFSET\s+0\b")
        self.assertRegex(self.config, r"#define\s+RC_TX_LCD_Y_OFFSET\s+24\b")

    def test_panel_power_and_vcom_match_working_reference(self):
        self.assertIn("const uint8_t pwctr1[] = {0x0E, 0x0E, 0x04};", self.driver)
        self.assertIn("const uint8_t pwctr4[] = {0x8D, 0x2A};", self.driver)
        self.assertIn("const uint8_t vmctr = 0x06;", self.driver)

    def test_panel_gamma_matches_working_reference(self):
        self.assertRegex(
            self.driver,
            re.compile(
                r"const uint8_t gamma_p\[\]\s*=\s*\{(?P<body>.*?)\};",
                re.S,
            ),
        )
        match = re.search(
            r"const uint8_t gamma_p\[\]\s*=\s*\{(?P<body>.*?)\};",
            self.driver,
            re.S,
        )
        values = re.findall(r"0x[0-9A-Fa-f]{2}", match.group("body"))
        self.assertEqual(
            values,
            [
                "0x0B", "0x17", "0x0A", "0x0D",
                "0x1A", "0x19", "0x16", "0x1D",
                "0x21", "0x26", "0x37", "0x3C",
                "0x00", "0x09", "0x05", "0x10",
            ],
        )

    def test_init_does_not_apply_extra_reset_inversion_or_panel_fc(self):
        self.assertNotRegex(self.driver, r"write_command\(ST7735_SWRESET\)")
        self.assertNotRegex(self.driver, r"write_command\(ST7735_INVON\)")
        self.assertNotRegex(self.driver, r"write_command_data\(0xFC")

    def test_spi_mode_and_color_mode_match_reference(self):
        self.assertRegex(self.driver, r"\.mode\s*=\s*0\b")
        self.assertIn("const uint8_t color_mode = 0x55;", self.driver)


if __name__ == "__main__":
    unittest.main()
