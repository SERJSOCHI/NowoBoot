#ifndef NOWOBOOT_LCD_H
#define NOWOBOOT_LCD_H

/*
 * Common LCD module for NowoBoot: ILI9488 driver and bootloader status screen.
 *
 * Pin assignment follows the GD32F303CCT6 reference design in "123-2903"
 * (wiring.h and ILI9488.c), and the initialisation sequence is based on that
 * design.  The 480 x 320 panel uses RGB565 pixels over an 8-bit parallel bus.
 *
 *   PA0..PA7 : D0..D7 data bus
 *   PA11     : BL backlight (active high)
 *   PB1      : CS chip select (active low)
 *   PB2      : RS / DC (0 = command, 1 = data)
 *   PB10     : WR write strobe (active low)
 *
 * bootloader_lcd_init() clears GRAM, turns the backlight on, and draws the
 * initial empty progress bar.  The status screen consists of an 80 x 7 bitmap
 * caption and a ten-tile progress bar.  lcd_show_caption() and
 * lcd_draw_progress_bar() cache what is already on screen: repeating the same
 * caption or progress state returns without any LCD bus accesses.
 */

#include <stdint.h>
#include "gd32f30x.h"

#define LCD_DATA_PORT                   GPIOA
#define LCD_PIN_D0                      GPIO_PIN_0
#define LCD_PIN_D1                      GPIO_PIN_1
#define LCD_PIN_D2                      GPIO_PIN_2
#define LCD_PIN_D3                      GPIO_PIN_3
#define LCD_PIN_D4                      GPIO_PIN_4
#define LCD_PIN_D5                      GPIO_PIN_5
#define LCD_PIN_D6                      GPIO_PIN_6
#define LCD_PIN_D7                      GPIO_PIN_7
#define LCD_PIN_BL                      GPIO_PIN_11

#define LCD_CTRL_PORT                   GPIOB
#define LCD_PIN_CS                      GPIO_PIN_1
#define LCD_PIN_RS                      GPIO_PIN_2
#define LCD_PIN_WR                      GPIO_PIN_10

#define LCD_DATA_PINS_MASK              (LCD_PIN_D0 | LCD_PIN_D1 | LCD_PIN_D2 | LCD_PIN_D3 | \
                                         LCD_PIN_D4 | LCD_PIN_D5 | LCD_PIN_D6 | LCD_PIN_D7)
#define LCD_DATA_BYTE_MASK              (0x00FFU)
#define LCD_DATA_HIGH_BYTE_MASK         (0xFF00U)

#define LCD_RS_COMMAND                  (0U)
#define LCD_RS_DATA                     (1U)

#define LCD_WIDTH                       480
#define LCD_HEIGHT                      320

/* ILI9488 register */
#define ILI9488_REG_F7_ADJUST_CONTROL_3             0xF7
#define ILI9488_REG_F7_PAR_1                        0xA9
#define ILI9488_REG_F7_PAR_2                        0x51
#define ILI9488_REG_F7_PAR_3                        0x2C
#define ILI9488_REG_F7_PAR_4                        0x82

#define ILI9488_REG_C0_POWER_CONTROL_1              0xC0
#define ILI9488_REG_C0_PAR_1_VRH1                   0x0E
#define ILI9488_REG_C0_PAR_2_VRH2                   0x0E

#define ILI9488_REG_C1_POWER_CONTROL_2              0xC1
#define ILI9488_REG_C1_PAR_1_BT                     0x41

#define ILI9488_REG_C5_VCOM_CONTROL                 0xC5
#define ILI9488_REG_C5_PAR_1_nVM                    0x00
#define ILI9488_REG_C5_PAR_2_VCM_REG_VAL            0x12
#define ILI9488_REG_C5_PAR_3_VCM_REG_EN             0x80
#define ILI9488_REG_C5_PAR_4_VCM_OUT                0x00

#define ILI9488_REG_B1_FRAME_RATE_CONTROL           0xB1
#define ILI9488_REG_B1_PAR_1_FRS                    0xA0
#define ILI9488_REG_B1_PAR_1_DIVA                   0x00
#define ILI9488_REG_B1_PAR_2_RTNA                   0x11

#define ILI9488_REG_B4_DISPLAY_INVERSION_CONTROL    0xB4
#define ILI9488_REG_B4_PAR_1_DINV                   0x02

#define ILI9488_REG_B6_DISPLAY_FUNCTION_CONTROL     0xB6
#define ILI9488_REG_B6_PAR_1_PT                     0x02
#define ILI9488_REG_B6_PAR_1_PTG                    0x00
#define ILI9488_REG_B6_PAR_1_BYPASS                 0b10000000
#define ILI9488_REG_B6_PAR_1_RCM                    0b01000000
#define ILI9488_REG_B6_PAR_1_RM                     0b00100000
#define ILI9488_REG_B6_PAR_1_DM                     0b00010000
#define ILI9488_REG_B6_PAR_2_GS                     0b01000000
#define ILI9488_REG_B6_PAR_2_SS                     0b00100000
#define ILI9488_REG_B6_PAR_2_SM                     0b00010000
#define ILI9488_REG_B6_PAR_2_ISC                    0x02
#define ILI9488_REG_B6_PAR_3_NL                     0x3B

#define ILI9488_REG_B7_ENTRY_MODE_SET               0xB7
#define ILI9488_REG_B7_PAR_1_EPF                    0b00000000
#define ILI9488_REG_B7_PAR_1_DSTB                   0b00001000
#define ILI9488_REG_B7_PAR_1_GON                    0b00000100
#define ILI9488_REG_B7_PAR_1_DTE                    0b00000010
#define ILI9488_REG_B7_PAR_1_GAS                    0b00000001

#define ILI9488_REG_BE_HS_LANES_CONTROL             0xBE
#define ILI9488_REG_BE_PAR_1_DC_Swap                0b01000000
#define ILI9488_REG_BE_PAR_1_PN_Inv                 0b00100000
#define ILI9488_REG_BE_PAR_1_BT_FROM_OTP            0b00001000
#define ILI9488_REG_BE_PAR_1_BT_OTP                 0x00
#define ILI9488_REG_BE_PAR_2_ENHIBIT                0x04

#define ILI9488_REG_36_MEMORY_ACCESS_CONTROL        0x36
#define ILI9488_REG_36_PAR_1_MY                     0b10000000
#define ILI9488_REG_36_PAR_1_MX                     0b01000000
#define ILI9488_REG_36_PAR_1_MV                     0b00100000
#define ILI9488_REG_36_PAR_1_ML                     0b00010000
#define ILI9488_REG_36_PAR_1_BGR                    0b00001000
#define ILI9488_REG_36_PAR_1_MH                     0b00000100

#define ILI9488_REG_3A_INTERFACE_PIXEL_FORMAT       0x3A
#define ILI9488_REG_3A_PAR_1_DBI                    0x05
#define ILI9488_REG_3A_PAR_1_DPI                    0x50

#define ILI9488_REG_2A_COLUMN_ADDRESS_SET           0x2A
#define ILI9488_REG_2B_PAGE_ADDRESS_SET             0x2B
#define ILI9488_REG_2C_MEMORY_WRITE                 0x2C

#define ILI9488_REG_11_SLEEP_OUT                    0x11
#define ILI9488_REG_29_DISPLAY_ON                   0x29

/* ILI9488 timing */
#define ILI9488_SLEEP_OUT_DELAY_MS                  (10UL)
#define ILI9488_INIT_DELAY_MS                       (100UL)


/* Bootloader status screen. */
#define LCD_PROGRESS_TILE_COUNT                     (10U)
#define LCD_PROGRESS_STEP_DELAY_MS                  (50UL)

#define LCD_BACKLIGHT_ON                (1U)
#define LCD_BACKLIGHT_OFF               (0U)


#define LCD_COLOR_BLACK         0x0000
#define LCD_COLOR_NAVY          0x000F
#define LCD_COLOR_DARKGREEN     0x03E0
#define LCD_COLOR_DARKCYAN      0x03EF
#define LCD_COLOR_MAROON        0x7800
#define LCD_COLOR_PURPLE        0x780F
#define LCD_COLOR_OLIVE         0x7BE0
#define LCD_COLOR_LIGHTGREY     0xC618
#define LCD_COLOR_DARKGREY      0x7BEF
#define LCD_COLOR_BLUE          0x001F
#define LCD_COLOR_GREEN         0x07E0
#define LCD_COLOR_CYAN          0x07FF
#define LCD_COLOR_RED           0xF800
#define LCD_COLOR_MAGENTA       0xF81F
#define LCD_COLOR_YELLOW        0xFFE0
#define LCD_COLOR_WHITE         0xFFFF
#define LCD_COLOR_ORANGE        0xFD20
#define LCD_COLOR_GREENYELLOW   0xAFE5
#define LCD_COLOR_GREY          0x52AA
#define LCD_COLOR_SKYBLUE       0x867D
#define LCD_COLOR_VIOLET        0x915C

typedef enum {
    LCD_CAPTION_LOADING_APP = 0,
    LCD_CAPTION_WRITING_APP,
    LCD_CAPTION_WRITING_CAL,
    LCD_CAPTION_RECEIVING_CAL,
    LCD_CAPTION_ERASING_APP,
    LCD_CAPTION_ERASING_CAL
} lcd_caption_t;


void bootloader_lcd_init(void);
void lcd_backlight(uint8_t enabled);

/*
 * Direct draw primitives.  They invalidate the cached caption and progress
 * bar, so the next high-level update repaints the affected screen content.
 */
void lcd_fill_screen(uint16_t color);
void lcd_draw_filled_rect(
    uint16_t left,
    uint16_t top,
    uint16_t width,
    uint16_t height,
    uint16_t color);

/*
 * High-level status screen updates. A caption update redraws the caption when
 * its state changes. A progress update redraws the bar when its filled-tile
 * count changes and writes the tiles whose state changed.
 *
 * Progress is clamped to [0, maximum]. A zero maximum is accepted and displays
 * an empty bar; the calculation avoids division by zero.
 */
void lcd_show_caption(lcd_caption_t caption);
void lcd_draw_progress_bar(uint32_t completed, uint32_t total);

#endif /* NOWOBOOT_LCD_H */
