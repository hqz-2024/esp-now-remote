#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RC_COLOR_BLACK       0x0000U
#define RC_COLOR_WHITE       0xFFFFU
#define RC_COLOR_RED         0xF800U
#define RC_COLOR_GREEN       0x07E0U
#define RC_COLOR_BLUE        0x001FU
#define RC_COLOR_CYAN        0x07FFU
#define RC_COLOR_YELLOW      0xFFE0U
#define RC_COLOR_ORANGE      0xFD20U
#define RC_COLOR_GRAY        0x8410U
#define RC_COLOR_DARK_GRAY   0x3186U
#define RC_COLOR_NAVY        0x0841U
#define RC_COLOR_BG          0x10A2U
#define RC_COLOR_PANEL       0x2104U

/* ESP-NOW RC 160x80 flight HUD palette (RGB565). */
#define RC_COLOR_HUD_BG          0x00A3U
#define RC_COLOR_HUD_HEADER      0x0906U
#define RC_COLOR_HUD_PANEL       0x0926U
#define RC_COLOR_HUD_PRIMARY     0xF7DFU
#define RC_COLOR_HUD_SECONDARY   0x8D36U
#define RC_COLOR_HUD_CYAN        0x25FDU
#define RC_COLOR_HUD_YELLOW      0xFE67U
#define RC_COLOR_HUD_SAFE        0xFD67U
#define RC_COLOR_HUD_ARMED       0x3ED1U
#define RC_COLOR_HUD_FAILSAFE    0xFA6BU
#define RC_COLOR_HUD_BORDER      0x224CU

/* Initialize SPI and the ST7735S panel in 160x80 landscape orientation. */
esp_err_t rc_display_init(void);

/* Clear the software framebuffer. */
void rc_display_clear(uint16_t color);

/* Draw a single pixel in the framebuffer. */
void rc_display_draw_pixel(int x, int y, uint16_t color);

/* Fill a clipped rectangle in the framebuffer. */
void rc_display_fill_rect(int x, int y, int width, int height, uint16_t color);

/* Draw a clipped rectangle outline. */
void rc_display_draw_rect(int x, int y, int width, int height, uint16_t color);

/* Draw a single line using integer Bresenham rasterization. */
void rc_display_draw_line(int x0, int y0, int x1, int y1, uint16_t color);

/* Draw ASCII text and return the advanced x coordinate. Scale is normally 1 or 2. */
int rc_display_draw_text(int x, int y, const char *text, uint16_t color, uint8_t scale);

/* Push the complete 160x80 framebuffer to the panel. */
esp_err_t rc_display_flush(void);

/* Turn the panel backlight transistor on or off. */
esp_err_t rc_display_set_backlight(bool enabled);

#ifdef __cplusplus
}
#endif
