#include <stddef.h>

#include "gd32f30x.h"
#include "delay.h"
#include "lcd.h"

/*
 * High-level screen cache. All LCD updates run in the main loop, so the cache
 * needs no locking. Public direct-draw functions invalidate both entries
 * because they may overwrite the caption or progress bar. Internal raw drawing
 * used by the high-level widgets leaves the cache entries unchanged.
 */
static const uint8_t *g_displayed_caption;
static uint32_t g_progress_last_completed;
static uint32_t g_progress_last_maximum;
static uint32_t g_progress_drawn_tiles;
static uint8_t g_progress_cache_valid;

static void lcd_invalidate_screen_cache(void)
{
    g_displayed_caption = NULL;
    g_progress_last_completed = 0UL;
    g_progress_last_maximum = 0UL;
    g_progress_drawn_tiles = 0UL;
    g_progress_cache_valid = 0U;
}

/*
 * Low-level 8080-style write.  CS is asserted by the caller for a command or
 * data burst, RS selects command/data, the byte is driven on PA0..PA7 while
 * PA8..PA15 (including the PA11 backlight) are preserved, and WR is pulsed.
 * WR returns low after each byte, matching the panel interface used on this
 * board.
 */
static void lcd_send(uint8_t rs_level, uint8_t byte_value)
{
    uint16_t port_value;

    gpio_bit_write(LCD_CTRL_PORT, LCD_PIN_WR, RESET);
    gpio_bit_write(LCD_CTRL_PORT, LCD_PIN_RS, (rs_level == LCD_RS_DATA) ? SET : RESET);

    port_value = (uint16_t)byte_value;
    port_value |= (uint16_t)(gpio_output_port_get(LCD_DATA_PORT) & LCD_DATA_HIGH_BYTE_MASK);

    gpio_port_write(LCD_DATA_PORT, port_value);

    gpio_bit_write(LCD_CTRL_PORT, LCD_PIN_WR, SET);
    gpio_bit_write(LCD_CTRL_PORT, LCD_PIN_WR, RESET);
}

static void lcd_send_command(uint8_t command)
{
    lcd_send(LCD_RS_COMMAND, command);
}

static void lcd_send_data(uint8_t data)
{
    lcd_send(LCD_RS_DATA, data);
}

static void lcd_set_window(uint16_t column_start, uint16_t row_start, uint16_t column_end, uint16_t row_end)
{
    /* Column address set: start high/low, end high/low. */
    lcd_send_command(ILI9488_REG_2A_COLUMN_ADDRESS_SET);
    lcd_send_data((uint8_t)(column_start >> 8));
    lcd_send_data((uint8_t)(column_start & LCD_DATA_BYTE_MASK));
    lcd_send_data((uint8_t)(column_end >> 8));
    lcd_send_data((uint8_t)(column_end & LCD_DATA_BYTE_MASK));

    /* Page (row) address set: start high/low, end high/low. */
    lcd_send_command(ILI9488_REG_2B_PAGE_ADDRESS_SET);
    lcd_send_data((uint8_t)(row_start >> 8));
    lcd_send_data((uint8_t)(row_start & LCD_DATA_BYTE_MASK));
    lcd_send_data((uint8_t)(row_end >> 8));
    lcd_send_data((uint8_t)(row_end & LCD_DATA_BYTE_MASK));
}

static void lcd_send_color(uint16_t color)
{
    lcd_send_data((uint8_t)(color >> 8));
    lcd_send_data((uint8_t)(color & LCD_DATA_BYTE_MASK));
}

void lcd_backlight(uint8_t enabled)
{
    gpio_bit_write(LCD_DATA_PORT, LCD_PIN_BL, (enabled != 0U) ? SET : RESET);
}

static void lcd_draw_filled_rect_raw(
    uint16_t left,
    uint16_t top,
    uint16_t width,
    uint16_t height,
    uint16_t color)
{
    uint32_t pixel_count;

    if ((left >= LCD_WIDTH) || (top >= LCD_HEIGHT) ||
        (width == 0U) || (height == 0U)) {
        return;
    }

    if (((uint32_t)left + (uint32_t)width) > LCD_WIDTH) {
        width = (uint16_t)(LCD_WIDTH - left);
    }
    if (((uint32_t)top + (uint32_t)height) > LCD_HEIGHT) {
        height = (uint16_t)(LCD_HEIGHT - top);
    }

    gpio_bit_write(LCD_CTRL_PORT, LCD_PIN_CS, RESET);
    lcd_set_window(
        left,
        top,
        (uint16_t)((uint32_t)left + (uint32_t)width - 1UL),
        (uint16_t)((uint32_t)top + (uint32_t)height - 1UL));
    lcd_send_command(ILI9488_REG_2C_MEMORY_WRITE);

    pixel_count = (uint32_t)width * (uint32_t)height;
    while (pixel_count != 0UL) {
        lcd_send_color(color);
        pixel_count--;
    }

    gpio_bit_write(LCD_CTRL_PORT, LCD_PIN_CS, SET);
}

void lcd_draw_filled_rect(
    uint16_t left,
    uint16_t top,
    uint16_t width,
    uint16_t height,
    uint16_t color)
{
    lcd_draw_filled_rect_raw(left, top, width, height, color);
    lcd_invalidate_screen_cache();
}

void lcd_fill_screen(uint16_t color)
{
    lcd_draw_filled_rect_raw(0U, 0U, LCD_WIDTH, LCD_HEIGHT, color);
    lcd_invalidate_screen_cache();
}

void bootloader_lcd_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOB);

    gpio_init(
        LCD_DATA_PORT,
        GPIO_MODE_OUT_PP,
        GPIO_OSPEED_2MHZ,
        (uint32_t)(LCD_DATA_PINS_MASK | LCD_PIN_BL));
    gpio_init(
        LCD_CTRL_PORT,
        GPIO_MODE_OUT_PP,
        GPIO_OSPEED_2MHZ,
        (uint32_t)(LCD_PIN_CS | LCD_PIN_RS | LCD_PIN_WR));

    gpio_bit_write(LCD_CTRL_PORT, LCD_PIN_CS, RESET);

    lcd_send_command(ILI9488_REG_F7_ADJUST_CONTROL_3);
    lcd_send_data(ILI9488_REG_F7_PAR_1);
    lcd_send_data(ILI9488_REG_F7_PAR_2);
    lcd_send_data(ILI9488_REG_F7_PAR_3);
    lcd_send_data(ILI9488_REG_F7_PAR_4);

    lcd_send_command(ILI9488_REG_C0_POWER_CONTROL_1);
    lcd_send_data(ILI9488_REG_C0_PAR_1_VRH1);
    lcd_send_data(ILI9488_REG_C0_PAR_2_VRH2);

    lcd_send_command(ILI9488_REG_C1_POWER_CONTROL_2);
    lcd_send_data(ILI9488_REG_C1_PAR_1_BT);

    lcd_send_command(ILI9488_REG_C5_VCOM_CONTROL);
    lcd_send_data(ILI9488_REG_C5_PAR_1_nVM);
    lcd_send_data(ILI9488_REG_C5_PAR_2_VCM_REG_VAL);
    lcd_send_data(ILI9488_REG_C5_PAR_3_VCM_REG_EN);
    lcd_send_data(ILI9488_REG_C5_PAR_4_VCM_OUT);

    lcd_send_command(ILI9488_REG_B1_FRAME_RATE_CONTROL);
    lcd_send_data(ILI9488_REG_B1_PAR_1_FRS | ILI9488_REG_B1_PAR_1_DIVA);
    lcd_send_data(ILI9488_REG_B1_PAR_2_RTNA);

    lcd_send_command(ILI9488_REG_B4_DISPLAY_INVERSION_CONTROL);
    lcd_send_data(ILI9488_REG_B4_PAR_1_DINV);

    lcd_send_command(ILI9488_REG_B6_DISPLAY_FUNCTION_CONTROL);
    lcd_send_data(ILI9488_REG_B6_PAR_1_PT);
    lcd_send_data(ILI9488_REG_B6_PAR_2_GS | ILI9488_REG_B6_PAR_2_ISC);
    lcd_send_data(ILI9488_REG_B6_PAR_3_NL);

    lcd_send_command(ILI9488_REG_B7_ENTRY_MODE_SET);
    lcd_send_data(ILI9488_REG_B7_PAR_1_GON | ILI9488_REG_B7_PAR_1_DTE);

    lcd_send_command(ILI9488_REG_BE_HS_LANES_CONTROL);
    lcd_send_data(ILI9488_REG_BE_PAR_1_BT_OTP);
    lcd_send_data(ILI9488_REG_BE_PAR_2_ENHIBIT);

    lcd_send_command(ILI9488_REG_36_MEMORY_ACCESS_CONTROL);
    lcd_send_data(
        ILI9488_REG_36_PAR_1_MX |
        ILI9488_REG_36_PAR_1_MV |
        ILI9488_REG_36_PAR_1_ML |
        ILI9488_REG_36_PAR_1_BGR);

    lcd_send_command(ILI9488_REG_3A_INTERFACE_PIXEL_FORMAT);
    lcd_send_data(ILI9488_REG_3A_PAR_1_DBI | ILI9488_REG_3A_PAR_1_DPI);

    lcd_send_command(ILI9488_REG_11_SLEEP_OUT);
    delay_ms(ILI9488_SLEEP_OUT_DELAY_MS);

    lcd_send_command(ILI9488_REG_29_DISPLAY_ON);

    lcd_fill_screen(LCD_COLOR_BLACK);

    delay_ms(ILI9488_INIT_DELAY_MS);

    gpio_bit_write(LCD_CTRL_PORT, LCD_PIN_CS, SET);

    lcd_backlight(LCD_BACKLIGHT_ON);

    lcd_draw_progress_bar(0U, LCD_PROGRESS_TILE_COUNT);
    delay_ms(LCD_PROGRESS_STEP_DELAY_MS);
}


/*
 * Progress bar geometry.  These integer constants reproduce the original
 * 20 px left margin, 44 px tile pitch, 35 px tile width and 290 px top
 * coordinate without floating-point calculations.
 */
#define LCD_PROGRESS_TILE_WIDTH         35U
#define LCD_PROGRESS_TILE_HEIGHT        10U
#define LCD_PROGRESS_TILE_PITCH         44U
#define LCD_PROGRESS_FIRST_TILE_X       24U
#define LCD_PROGRESS_TOP_Y              290U
#define LCD_PROGRESS_COLOR_EMPTY        LCD_COLOR_GREY
#define LCD_PROGRESS_COLOR_FILLED       LCD_COLOR_YELLOW

_Static_assert(
    ((LCD_PROGRESS_FIRST_TILE_X +
      ((LCD_PROGRESS_TILE_COUNT - 1U) * LCD_PROGRESS_TILE_PITCH) +
      LCD_PROGRESS_TILE_WIDTH) <= LCD_WIDTH) &&
    ((LCD_PROGRESS_TOP_Y + LCD_PROGRESS_TILE_HEIGHT) <= LCD_HEIGHT),
    "Progress bar geometry must fit inside the LCD");

/*
 * Return floor(current * LCD_PROGRESS_TILE_COUNT / maximum) without
 * overflowing an intermediate product.  Repeated addition keeps the
 * accumulator below maximum, including for large uint32_t arguments.
 */
static uint32_t lcd_progress_filled_tiles(uint32_t current, uint32_t maximum)
{
    uint32_t accumulator = 0UL;
    uint32_t filled_tiles = 0UL;
    uint32_t tile_index;

    if ((maximum == 0UL) || (current == 0UL)) {
        return 0UL;
    }
    if (current >= maximum) {
        return (uint32_t)LCD_PROGRESS_TILE_COUNT;
    }

    for (tile_index = 0UL; tile_index < LCD_PROGRESS_TILE_COUNT; tile_index++) {
        if (current >= (maximum - accumulator)) {
            accumulator = accumulator - (maximum - current);
            filled_tiles++;
        } else {
            accumulator += current;
        }
    }
    return filled_tiles;
}

void lcd_draw_progress_bar(uint32_t completed, uint32_t total)
{
    uint32_t filled_tiles;
    uint32_t tile_index;

    if ((g_progress_cache_valid != 0U) &&
        (completed == g_progress_last_completed) &&
        (total == g_progress_last_maximum)) {
        return;
    }

    filled_tiles = lcd_progress_filled_tiles(completed, total);
    for (tile_index = 0UL; tile_index < LCD_PROGRESS_TILE_COUNT; tile_index++) {
        uint32_t should_fill = (tile_index < filled_tiles) ? 1UL : 0UL;

        if ((g_progress_cache_valid != 0U) &&
            (should_fill == ((tile_index < g_progress_drawn_tiles) ? 1UL : 0UL))) {
            continue;
        }

        lcd_draw_filled_rect_raw(
            (uint16_t)(LCD_PROGRESS_FIRST_TILE_X + (tile_index * LCD_PROGRESS_TILE_PITCH)),
            (uint16_t)LCD_PROGRESS_TOP_Y,
            (uint16_t)LCD_PROGRESS_TILE_WIDTH,
            (uint16_t)LCD_PROGRESS_TILE_HEIGHT,
            (uint16_t)((should_fill != 0UL) ?
                       LCD_PROGRESS_COLOR_FILLED : LCD_PROGRESS_COLOR_EMPTY));
    }

    g_progress_last_completed = completed;
    g_progress_last_maximum = total;
    g_progress_drawn_tiles = filled_tiles;
    g_progress_cache_valid = 1U;
}

/* Caption geometry: an 80 x 7 bitmap drawn as 3 x 3 dots on a 5 px pitch. */
#define LCD_CAPTION_WIDTH               80U
#define LCD_CAPTION_HEIGHT              7U
#define LCD_CAPTION_PITCH               5U
#define LCD_CAPTION_MARGIN              2U
#define LCD_CAPTION_LEFT                25U
#define LCD_CAPTION_TOP                 25U
#define LCD_CAPTION_COLOR               LCD_COLOR_YELLOW

/* Captions by https://javl.github.io/image2cpp/, vertical 1-bit-per-pixel. */

static const uint8_t caption_loading_app[] = {
    0x80, 0xbf, 0xbf, 0xbf, 0xbf, 0xff, 0xc1, 0xbe, 0xbe, 0xbe, 0xc1, 0xff, 0x81, 0xee, 0xee, 0xee,
    0x81, 0xff, 0x80, 0xbe, 0xbe, 0xbe, 0xc1, 0xff, 0xbe, 0xbe, 0x80, 0xbe, 0xbe, 0xff, 0x80, 0xfb,
    0xf7, 0xef, 0x80, 0xff, 0xc1, 0xbe, 0xb6, 0xb6, 0x85, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xbf, 0xff,
    0xff, 0xbf, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
};

static const uint8_t caption_writing_cal[] = {
    0xc0, 0xbf, 0xc7, 0xbf, 0xc0, 0xff, 0x80, 0xf6, 0xe6, 0xd6, 0xb9, 0xff, 0xbe, 0xbe, 0x80, 0xbe,
    0xbe, 0xff, 0xfe, 0xfe, 0x80, 0xfe, 0xfe, 0xff, 0xbe, 0xbe, 0x80, 0xbe, 0xbe, 0xff, 0x80, 0xfb,
    0xf7, 0xef, 0x80, 0xff, 0xc1, 0xbe, 0xb6, 0xb6, 0x85, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xc1, 0xbe, 0xbe, 0xbe, 0xdd, 0xff, 0x81, 0xee, 0xee, 0xee, 0x81, 0xff, 0x80, 0xbf, 0xbf, 0xbf,
    0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
};

static const uint8_t caption_receiving_cal[] = {
    0x80, 0xf6, 0xe6, 0xd6, 0xb9, 0xff, 0x80, 0xb6, 0xb6, 0xb6, 0xb6, 0xff, 0xc1, 0xbe, 0xbe, 0xbe,
    0xdd, 0xff, 0x80, 0xb6, 0xb6, 0xb6, 0xb6, 0xff, 0xbe, 0xbe, 0x80, 0xbe, 0xbe, 0xff, 0xe0, 0xdf,
    0xbf, 0xdf, 0xe0, 0xff, 0xbe, 0xbe, 0x80, 0xbe, 0xbe, 0xff, 0x80, 0xfb, 0xf7, 0xef, 0x80, 0xff,
    0xc1, 0xbe, 0xb6, 0xb6, 0x85, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xc1, 0xbe, 0xbe, 0xbe,
    0xdd, 0xff, 0x81, 0xee, 0xee, 0xee, 0x81, 0xff, 0x80, 0xbf, 0xbf, 0xbf, 0xbf, 0xff, 0xff, 0xff
};

static const uint8_t caption_writing_app[] = {
    0xc0, 0xbf, 0xc7, 0xbf, 0xc0, 0xff, 0x80, 0xf6, 0xe6, 0xd6, 0xb9, 0xff, 0xbe, 0xbe, 0x80, 0xbe,
    0xbe, 0xff, 0xfe, 0xfe, 0x80, 0xfe, 0xfe, 0xff, 0xbe, 0xbe, 0x80, 0xbe, 0xbe, 0xff, 0x80, 0xfb,
    0xf7, 0xef, 0x80, 0xff, 0xc1, 0xbe, 0xb6, 0xb6, 0x85, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0x81, 0xee, 0xee, 0xee, 0x81, 0xff, 0x80, 0xf6, 0xf6, 0xf6, 0xf9, 0xff, 0x80, 0xf6, 0xf6, 0xf6,
    0xf9, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
};

static const uint8_t caption_erasing_app[] = {
    0x80, 0xb6, 0xb6, 0xb6, 0xb6, 0xff, 0x80, 0xf6, 0xe6, 0xd6, 0xb9, 0xff, 0x81, 0xee, 0xee, 0xee,
    0x81, 0xff, 0xb9, 0xb6, 0xb6, 0xb6, 0xce, 0xff, 0xbe, 0xbe, 0x80, 0xbe, 0xbe, 0xff, 0x80, 0xfb,
    0xf7, 0xef, 0x80, 0xff, 0xc1, 0xbe, 0xb6, 0xb6, 0x85, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0x81, 0xee, 0xee, 0xee, 0x81, 0xff, 0x80, 0xf6, 0xf6, 0xf6, 0xf9, 0xff, 0x80, 0xf6, 0xf6, 0xf6,
    0xf9, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
};

static const uint8_t caption_erasing_cal[] = {
    0x80, 0xb6, 0xb6, 0xb6, 0xb6, 0xff, 0x80, 0xf6, 0xe6, 0xd6, 0xb9, 0xff, 0x81, 0xee, 0xee, 0xee,
    0x81, 0xff, 0xb9, 0xb6, 0xb6, 0xb6, 0xce, 0xff, 0xbe, 0xbe, 0x80, 0xbe, 0xbe, 0xff, 0x80, 0xfb,
    0xf7, 0xef, 0x80, 0xff, 0xc1, 0xbe, 0xb6, 0xb6, 0x85, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xc1, 0xbe, 0xbe, 0xbe, 0xdd, 0xff, 0x81, 0xee, 0xee, 0xee, 0x81, 0xff, 0x80, 0xbf, 0xbf, 0xbf,
    0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xbf, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
};

_Static_assert(sizeof(caption_loading_app) == LCD_CAPTION_WIDTH,
               "Loading caption width mismatch");
_Static_assert(sizeof(caption_writing_app) == LCD_CAPTION_WIDTH,
               "Application write caption width mismatch");
_Static_assert(sizeof(caption_writing_cal) == LCD_CAPTION_WIDTH,
               "Calibration write caption width mismatch");
_Static_assert(sizeof(caption_receiving_cal) == LCD_CAPTION_WIDTH,
               "Calibration receive caption width mismatch");
_Static_assert(sizeof(caption_erasing_app) == LCD_CAPTION_WIDTH,
               "Application erase caption width mismatch");
_Static_assert(sizeof(caption_erasing_cal) == LCD_CAPTION_WIDTH,
               "Calibration erase caption width mismatch");

static const uint8_t *lcd_caption_bitmap(lcd_caption_t caption)
{
    switch (caption) {
    case LCD_CAPTION_WRITING_APP:
        return caption_writing_app;
    case LCD_CAPTION_WRITING_CAL:
        return caption_writing_cal;
    case LCD_CAPTION_RECEIVING_CAL:
        return caption_receiving_cal;
    case LCD_CAPTION_ERASING_APP:
        return caption_erasing_app;
    case LCD_CAPTION_ERASING_CAL:
        return caption_erasing_cal;
    case LCD_CAPTION_LOADING_APP:
    default:
        return caption_loading_app;
    }
}

void lcd_show_caption(lcd_caption_t caption)
{
    const uint8_t *caption_bitmap = lcd_caption_bitmap(caption);
    uint16_t caption_dot_size = (uint16_t)(LCD_CAPTION_PITCH - LCD_CAPTION_MARGIN);
    uint32_t caption_pos_x;

    if (caption_bitmap == g_displayed_caption) {
        return;
    }

    for (caption_pos_x = 0UL; caption_pos_x < LCD_CAPTION_WIDTH; caption_pos_x++) {
        uint8_t caption_byte = caption_bitmap[caption_pos_x];
        uint32_t caption_pos_y;

        for (caption_pos_y = 0UL; caption_pos_y < LCD_CAPTION_HEIGHT; caption_pos_y++) {
            uint16_t left = (uint16_t)(LCD_CAPTION_LEFT +
                                       (caption_pos_x * LCD_CAPTION_PITCH));
            uint16_t top = (uint16_t)(LCD_CAPTION_TOP +
                                      (caption_pos_y * LCD_CAPTION_PITCH));
            uint16_t color = (((caption_byte >> caption_pos_y) & 1U) != 0U) ?
                             (uint16_t)LCD_COLOR_BLACK : (uint16_t)LCD_CAPTION_COLOR;

            lcd_draw_filled_rect_raw(left, top, caption_dot_size, caption_dot_size, color);
        }
    }
    g_displayed_caption = caption_bitmap;
}
