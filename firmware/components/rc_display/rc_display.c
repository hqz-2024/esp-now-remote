#include "rc_display.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

#include "app_config.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "espidf_skills.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "rc_display";

#define ST7735_SWRESET       0x01
#define ST7735_SLPOUT        0x11
#define ST7735_NORON         0x13
#define ST7735_INVOFF        0x20
#define ST7735_INVON         0x21
#define ST7735_DISPON        0x29
#define ST7735_CASET         0x2A
#define ST7735_RASET         0x2B
#define ST7735_RAMWR         0x2C
#define ST7735_MADCTL        0x36
#define ST7735_COLMOD        0x3A
#define ST7735_FRMCTR1       0xB1
#define ST7735_FRMCTR2       0xB2
#define ST7735_FRMCTR3       0xB3
#define ST7735_INVCTR        0xB4
#define ST7735_PWCTR1        0xC0
#define ST7735_PWCTR2        0xC1
#define ST7735_PWCTR3        0xC2
#define ST7735_PWCTR4        0xC3
#define ST7735_PWCTR5        0xC4
#define ST7735_VMCTR1        0xC5
#define ST7735_GMCTRP1       0xE0
#define ST7735_GMCTRN1       0xE1
#define ST7735_MADCTL_LANDSCAPE_180 0xA8U

typedef struct {
    char code;
    uint8_t columns[5];
} glyph_5x7_t;

static const glyph_5x7_t s_font[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00}},
    {'!', {0x00, 0x00, 0x5F, 0x00, 0x00}},
    {'%', {0x23, 0x13, 0x08, 0x64, 0x62}},
    {'+', {0x08, 0x08, 0x3E, 0x08, 0x08}},
    {',', {0x00, 0x50, 0x30, 0x00, 0x00}},
    {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
    {'.', {0x00, 0x60, 0x60, 0x00, 0x00}},
    {'/', {0x20, 0x10, 0x08, 0x04, 0x02}},
    {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}},
    {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
    {'2', {0x42, 0x61, 0x51, 0x49, 0x46}},
    {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}},
    {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}},
    {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
    {'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}},
    {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
    {'8', {0x36, 0x49, 0x49, 0x49, 0x36}},
    {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}},
    {':', {0x00, 0x36, 0x36, 0x00, 0x00}},
    {'<', {0x08, 0x14, 0x22, 0x41, 0x00}},
    {'=', {0x14, 0x14, 0x14, 0x14, 0x14}},
    {'>', {0x00, 0x41, 0x22, 0x14, 0x08}},
    {'?', {0x02, 0x01, 0x51, 0x09, 0x06}},
    {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}},
    {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
    {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}},
    {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
    {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}},
    {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
    {'G', {0x3E, 0x41, 0x49, 0x49, 0x7A}},
    {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
    {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}},
    {'J', {0x20, 0x40, 0x41, 0x3F, 0x01}},
    {'K', {0x7F, 0x08, 0x14, 0x22, 0x41}},
    {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
    {'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}},
    {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
    {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}},
    {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
    {'Q', {0x3E, 0x41, 0x51, 0x21, 0x5E}},
    {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
    {'S', {0x46, 0x49, 0x49, 0x49, 0x31}},
    {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
    {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}},
    {'V', {0x1F, 0x20, 0x40, 0x20, 0x1F}},
    {'W', {0x7F, 0x20, 0x18, 0x20, 0x7F}},
    {'X', {0x63, 0x14, 0x08, 0x14, 0x63}},
    {'Y', {0x03, 0x04, 0x78, 0x04, 0x03}},
    {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}},
    {'[', {0x00, 0x7F, 0x41, 0x41, 0x00}},
    {']', {0x00, 0x41, 0x41, 0x7F, 0x00}},
    {'_', {0x40, 0x40, 0x40, 0x40, 0x40}},
};

static spi_device_handle_t s_spi;
static bool s_initialized;
static uint8_t s_framebuffer[RC_TX_LCD_WIDTH * RC_TX_LCD_HEIGHT * 2];

/* Select command mode and send one ST7735 command byte. */
static esp_err_t write_command(uint8_t command)
{
    ESP_RETURN_ON_ERROR(skills_gpio_set_level(RC_TX_LCD_DC_GPIO, 0), TAG, "DC command");
    spi_transaction_t transaction = {
        .length = 8,
        .tx_buffer = &command,
    };
    return spi_device_polling_transmit(s_spi, &transaction);
}

/* Select data mode and send a byte span. */
static esp_err_t write_data(const void *data, size_t length)
{
    if (data == NULL || length == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    ESP_RETURN_ON_ERROR(skills_gpio_set_level(RC_TX_LCD_DC_GPIO, 1), TAG, "DC data");
    spi_transaction_t transaction = {
        .length = length * 8,
        .tx_buffer = data,
    };
    return spi_device_polling_transmit(s_spi, &transaction);
}

/* Send one command followed by a byte payload. */
static esp_err_t write_command_data(uint8_t command, const uint8_t *data, size_t length)
{
    ESP_RETURN_ON_ERROR(write_command(command), TAG, "write command");
    if (length > 0) {
        ESP_RETURN_ON_ERROR(write_data(data, length), TAG, "write command data");
    }
    return ESP_OK;
}

/* Program the ST7735S controller using the known-good reference panel values. */
static esp_err_t panel_init_sequence(void)
{
    ESP_RETURN_ON_ERROR(write_command(ST7735_SLPOUT), TAG, "sleep out");
    vTaskDelay(pdMS_TO_TICKS(50));

    const uint8_t frmctr[] = {0x05, 0x3C, 0x3C};
    const uint8_t partial[] = {0x05, 0x3C, 0x3C, 0x05, 0x3C, 0x3C};
    const uint8_t invctr = 0x03;
    const uint8_t pwctr1[] = {0x0E, 0x0E, 0x04};
    const uint8_t pwctr2 = 0xC5;
    const uint8_t pwctr3[] = {0x0D, 0x00};
    const uint8_t pwctr4[] = {0x8D, 0x2A};
    const uint8_t pwctr5[] = {0x8D, 0xEE};
    const uint8_t vmctr = 0x06;
    const uint8_t gamma_p[] = {
        0x0B, 0x17, 0x0A, 0x0D, 0x1A, 0x19, 0x16, 0x1D,
        0x21, 0x26, 0x37, 0x3C, 0x00, 0x09, 0x05, 0x10,
    };
    const uint8_t gamma_n[] = {
        0x0C, 0x19, 0x09, 0x0D, 0x1B, 0x19, 0x15, 0x1D,
        0x21, 0x26, 0x39, 0x3E, 0x00, 0x09, 0x05, 0x10,
    };
    const uint8_t color_mode = 0x55;
    const uint8_t madctl = ST7735_MADCTL_LANDSCAPE_180;

    ESP_RETURN_ON_ERROR(write_command_data(ST7735_FRMCTR1, frmctr, sizeof(frmctr)), TAG, "frame rate 1");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_FRMCTR2, frmctr, sizeof(frmctr)), TAG, "frame rate 2");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_FRMCTR3, partial, sizeof(partial)), TAG, "frame rate 3");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_INVCTR, &invctr, 1), TAG, "inversion control");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_PWCTR1, pwctr1, sizeof(pwctr1)), TAG, "power control 1");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_PWCTR2, &pwctr2, 1), TAG, "power control 2");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_PWCTR3, pwctr3, sizeof(pwctr3)), TAG, "power control 3");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_PWCTR4, pwctr4, sizeof(pwctr4)), TAG, "power control 4");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_PWCTR5, pwctr5, sizeof(pwctr5)), TAG, "power control 5");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_VMCTR1, &vmctr, 1), TAG, "VCOM");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_MADCTL, &madctl, 1), TAG, "landscape MADCTL");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_COLMOD, &color_mode, 1), TAG, "RGB565");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_GMCTRP1, gamma_p, sizeof(gamma_p)), TAG, "positive gamma");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_GMCTRN1, gamma_n, sizeof(gamma_n)), TAG, "negative gamma");
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_RETURN_ON_ERROR(write_command(ST7735_DISPON), TAG, "display on");
    return ESP_OK;
}

/* Set the active panel window using the vendor-specific 160x80 offsets. */
static esp_err_t set_window(int x0, int y0, int x1, int y1)
{
    if (x0 < 0 || y0 < 0 || x1 >= RC_TX_LCD_WIDTH || y1 >= RC_TX_LCD_HEIGHT || x0 > x1 || y0 > y1) {
        return ESP_ERR_INVALID_ARG;
    }
    const uint16_t xs = (uint16_t)(x0 + RC_TX_LCD_X_OFFSET);
    const uint16_t xe = (uint16_t)(x1 + RC_TX_LCD_X_OFFSET);
    const uint16_t ys = (uint16_t)(y0 + RC_TX_LCD_Y_OFFSET);
    const uint16_t ye = (uint16_t)(y1 + RC_TX_LCD_Y_OFFSET);
    const uint8_t caset[] = {xs >> 8, xs & 0xFF, xe >> 8, xe & 0xFF};
    const uint8_t raset[] = {ys >> 8, ys & 0xFF, ye >> 8, ye & 0xFF};
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_CASET, caset, sizeof(caset)), TAG, "column address");
    ESP_RETURN_ON_ERROR(write_command_data(ST7735_RASET, raset, sizeof(raset)), TAG, "row address");
    return ESP_OK;
}

/* Find a 5x7 glyph, folding lowercase ASCII to uppercase. */
static const uint8_t *find_glyph(char character)
{
    char code = (char)toupper((unsigned char)character);
    for (size_t i = 0; i < sizeof(s_font) / sizeof(s_font[0]); ++i) {
        if (s_font[i].code == code) {
            return s_font[i].columns;
        }
    }
    return s_font[0].columns;
}

esp_err_t rc_display_init(void)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_RETURN_ON_ERROR(skills_gpio_output_init(RC_TX_LCD_DC_GPIO, 0), TAG, "DC GPIO");
    ESP_RETURN_ON_ERROR(skills_gpio_output_init(RC_TX_LCD_RST_GPIO, 1), TAG, "reset GPIO");
    ESP_RETURN_ON_ERROR(skills_gpio_output_init(RC_TX_LCD_BLK_GPIO, 0), TAG, "backlight GPIO");

    const spi_bus_config_t bus_cfg = {
        .mosi_io_num = RC_TX_LCD_MOSI_GPIO,
        .miso_io_num = -1,
        .sclk_io_num = RC_TX_LCD_SCK_GPIO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = sizeof(s_framebuffer),
    };
    ESP_RETURN_ON_ERROR(
        spi_bus_initialize(RC_TX_LCD_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO),
        TAG,
        "SPI bus");

    const spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = RC_TX_LCD_SPI_HZ,
        .mode = 0,
        .spics_io_num = -1,
        .queue_size = 4,
    };
    ESP_RETURN_ON_ERROR(
        spi_bus_add_device(RC_TX_LCD_SPI_HOST, &dev_cfg, &s_spi),
        TAG,
        "SPI device");

    ESP_RETURN_ON_ERROR(skills_gpio_set_level(RC_TX_LCD_RST_GPIO, 0), TAG, "reset low");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(skills_gpio_set_level(RC_TX_LCD_RST_GPIO, 1), TAG, "reset high");
    vTaskDelay(pdMS_TO_TICKS(20));

    ESP_RETURN_ON_ERROR(panel_init_sequence(), TAG, "panel init");
    s_initialized = true;
    rc_display_clear(RC_COLOR_BG);
    ESP_RETURN_ON_ERROR(rc_display_flush(), TAG, "initial flush");
    ESP_RETURN_ON_ERROR(rc_display_set_backlight(true), TAG, "backlight on");

    ESP_LOGI(
        TAG,
        "ST7735S ready: %dx%d, MADCTL=0x%02x, offsets=(%d,%d)",
        RC_TX_LCD_WIDTH,
        RC_TX_LCD_HEIGHT,
        ST7735_MADCTL_LANDSCAPE_180,
        RC_TX_LCD_X_OFFSET,
        RC_TX_LCD_Y_OFFSET);
    return ESP_OK;
}

void rc_display_clear(uint16_t color)
{
    for (size_t i = 0; i < sizeof(s_framebuffer); i += 2) {
        s_framebuffer[i] = color >> 8;
        s_framebuffer[i + 1] = color & 0xFF;
    }
}

void rc_display_draw_pixel(int x, int y, uint16_t color)
{
    if (x < 0 || y < 0 || x >= RC_TX_LCD_WIDTH || y >= RC_TX_LCD_HEIGHT) {
        return;
    }
    const size_t offset = ((size_t)y * RC_TX_LCD_WIDTH + (size_t)x) * 2;
    s_framebuffer[offset] = color >> 8;
    s_framebuffer[offset + 1] = color & 0xFF;
}

void rc_display_fill_rect(int x, int y, int width, int height, uint16_t color)
{
    if (width <= 0 || height <= 0) {
        return;
    }
    const int x0 = x < 0 ? 0 : x;
    const int y0 = y < 0 ? 0 : y;
    const int x1 = x + width > RC_TX_LCD_WIDTH ? RC_TX_LCD_WIDTH : x + width;
    const int y1 = y + height > RC_TX_LCD_HEIGHT ? RC_TX_LCD_HEIGHT : y + height;
    for (int py = y0; py < y1; ++py) {
        for (int px = x0; px < x1; ++px) {
            rc_display_draw_pixel(px, py, color);
        }
    }
}

void rc_display_draw_rect(int x, int y, int width, int height, uint16_t color)
{
    if (width <= 0 || height <= 0) {
        return;
    }
    rc_display_fill_rect(x, y, width, 1, color);
    rc_display_fill_rect(x, y + height - 1, width, 1, color);
    rc_display_fill_rect(x, y, 1, height, color);
    rc_display_fill_rect(x + width - 1, y, 1, height, color);
}

void rc_display_draw_line(int x0, int y0, int x1, int y1, uint16_t color)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;

    while (true) {
        rc_display_draw_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        const int e2 = 2 * error;
        if (e2 >= dy) {
            error += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            error += dx;
            y0 += sy;
        }
    }
}

int rc_display_draw_text(int x, int y, const char *text, uint16_t color, uint8_t scale)
{
    if (text == NULL || scale == 0) {
        return x;
    }

    int cursor = x;
    while (*text != '\0') {
        const uint8_t *glyph = find_glyph(*text);
        for (int column = 0; column < 5; ++column) {
            for (int row = 0; row < 7; ++row) {
                if (glyph[column] & (1U << row)) {
                    rc_display_fill_rect(
                        cursor + column * scale,
                        y + row * scale,
                        scale,
                        scale,
                        color);
                }
            }
        }
        cursor += 6 * scale;
        ++text;
    }
    return cursor;
}

esp_err_t rc_display_flush(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_RETURN_ON_ERROR(set_window(0, 0, RC_TX_LCD_WIDTH - 1, RC_TX_LCD_HEIGHT - 1), TAG, "full window");
    ESP_RETURN_ON_ERROR(write_command(ST7735_RAMWR), TAG, "RAM write");
    return write_data(s_framebuffer, sizeof(s_framebuffer));
}

esp_err_t rc_display_set_backlight(bool enabled)
{
    return skills_gpio_set_level(RC_TX_LCD_BLK_GPIO, enabled ? 1 : 0);
}
