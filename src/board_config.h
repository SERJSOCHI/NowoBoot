#ifndef NOWOBOOT_BOARD_CONFIG_H
#define NOWOBOOT_BOARD_CONFIG_H

/*
 * NowoBoot - XDM2041 bootloader for GD32F303CCT6.
 *
 * Hardware configuration: target guard, Flash/SRAM geometry, the Flash
 * partition map and USART0 pin/peripheral selection. Protocol constants and
 * metadata layout are defined in bootloader.c; LCD definitions reside in
 * lcd.h.
 *
 * Target: GD32F303CCT6 (Cortex-M4, 256 KiB main Flash, 48 KiB SRAM).  Flash
 * pages on this high-density GD32F30x part are 2 KiB.
 */

#include <stdint.h>
#include "gd32f30x.h"

#if !defined(GD32F303) || !defined(GD32F30X_HD)
#error "NowoBoot must be built for GD32F303 high-density (GD32F303CCT6, GD32F30X_HD)."
#endif

/* ------------------------------------------------------------------------- */
/* Flash geometry                                                             */
/* ------------------------------------------------------------------------- */

#define FLASH_BASE_ADDRESS              (0x08000000UL)
#define FLASH_TOTAL_SIZE_BYTES          (0x00040000UL)   /* 256 KiB */
#define FLASH_END_ADDRESS               (FLASH_BASE_ADDRESS + FLASH_TOTAL_SIZE_BYTES)
#define FLASH_PAGE_SIZE_BYTES           (0x00000800UL)   /* 2 KiB on GD32F303CC */
#define FLASH_PAGE_ALIGNMENT_MASK       (FLASH_PAGE_SIZE_BYTES - 1UL)

/*
 * Memory map for the 256 KiB GD32F303CCT6.
 *
 *   bootloader   0x08000000 .. 0x080027FF   10 KiB (5 pages)
 *   application  0x08002800 .. 0x0803CFFF  234 KiB (117 pages)
 *   reserved     0x0803D000 .. 0x0803EFFF    8 KiB (kept untouched)
 *   metadata     0x0803F000 .. 0x0803F7FF    2 KiB (1 page)
 *   calibration  0x0803F800 .. 0x0803FFFF    2 KiB (1 page)
 *
 * The metadata page immediately precedes the final calibration page.
 */

#define BOOTLOADER_BASE_ADDRESS         (0x08000000UL)
#define BOOTLOADER_SIZE_BYTES           (0x00002800UL)   /* 10 KiB partition */

#define APP_BASE_ADDRESS                (0x08002800UL)
#define APP_END_ADDRESS_EXCLUSIVE       (0x0803D000UL)
#define APP_LAST_VALID_ADDRESS          (APP_END_ADDRESS_EXCLUSIVE - 1UL)
#define APP_SIZE_BYTES                  (APP_END_ADDRESS_EXCLUSIVE - APP_BASE_ADDRESS)
#define APP_ERASE_PAGE_COUNT            (APP_SIZE_BYTES / FLASH_PAGE_SIZE_BYTES)

#define RESERVED_GAP_BASE_ADDRESS       (0x0803D000UL)
#define RESERVED_GAP_END_ADDRESS        (0x0803F000UL)
#define RESERVED_GAP_SIZE_BYTES         (RESERVED_GAP_END_ADDRESS - RESERVED_GAP_BASE_ADDRESS)

#define METADATA_BASE_ADDRESS           (0x0803F000UL)
#define METADATA_PAGE_SIZE_BYTES        (0x00000800UL)   /* one 2 KiB Flash page */
#define METADATA_ERASE_PAGE_COUNT       (METADATA_PAGE_SIZE_BYTES / FLASH_PAGE_SIZE_BYTES)

#define CALIBRATION_BASE_ADDRESS        (0x0803F800UL)
#define CALIBRATION_SIZE_BYTES          (0x00000800UL)   /* last 2 KiB of Flash */
#define CALIBRATION_END_ADDRESS         (CALIBRATION_BASE_ADDRESS + CALIBRATION_SIZE_BYTES)
#define CALIBRATION_ERASE_PAGE_COUNT    (CALIBRATION_SIZE_BYTES / FLASH_PAGE_SIZE_BYTES)

/* ------------------------------------------------------------------------- */
/* SRAM geometry                                                              */
/* ------------------------------------------------------------------------- */

#define SRAM_BASE_ADDRESS               (0x20000000UL)
#define SRAM_SIZE_BYTES                 (0x0000C000UL)   /* 48 KiB on GD32F303CC */
#define SRAM_END_ADDRESS                (SRAM_BASE_ADDRESS + SRAM_SIZE_BYTES)

/* ------------------------------------------------------------------------- */
/* USART0 hardware resources for the host link                                */
/* ------------------------------------------------------------------------- */

#define BOOT_UART_PERIPH                USART0
#define BOOT_UART_IRQN                  USART0_IRQn
#define BOOT_UART_CLOCK                 RCU_USART0
#define BOOT_UART_GPIO_PORT             GPIOA
#define BOOT_UART_GPIO_CLOCK            RCU_GPIOA
#define BOOT_UART_TX_PIN                GPIO_PIN_9   /* PA9 = USART0_TX */
#define BOOT_UART_RX_PIN                GPIO_PIN_10  /* PA10 = USART0_RX */

/* ------------------------------------------------------------------------- */
/* Compile-time sanity checks                                                 */
/* ------------------------------------------------------------------------- */

#if (FLASH_TOTAL_SIZE_BYTES != 0x00040000UL)
#error "NowoBoot is configured for a 256 KiB GD32F303CC Flash."
#endif

#if (BOOTLOADER_BASE_ADDRESS + BOOTLOADER_SIZE_BYTES) != APP_BASE_ADDRESS
#error "Bootloader partition must end at the application base address."
#endif

#if APP_END_ADDRESS_EXCLUSIVE != RESERVED_GAP_BASE_ADDRESS
#error "Reserved gap must immediately follow the application region."
#endif

#if (RESERVED_GAP_BASE_ADDRESS + RESERVED_GAP_SIZE_BYTES) != METADATA_BASE_ADDRESS
#error "Metadata page must immediately follow the reserved gap."
#endif

#if (APP_SIZE_BYTES % FLASH_PAGE_SIZE_BYTES) != 0
#error "Application window must be an integral number of GD32F303CC Flash pages."
#endif

#if ((APP_BASE_ADDRESS & FLASH_PAGE_ALIGNMENT_MASK) != 0) || \
    ((APP_END_ADDRESS_EXCLUSIVE & FLASH_PAGE_ALIGNMENT_MASK) != 0)
#error "Application window must start and end on GD32F303CC Flash page boundaries."
#endif

#if (CALIBRATION_SIZE_BYTES != FLASH_PAGE_SIZE_BYTES)
#error "Calibration area must be exactly one GD32F303CC Flash page (2 KiB)."
#endif

#if (METADATA_BASE_ADDRESS + METADATA_PAGE_SIZE_BYTES) != CALIBRATION_BASE_ADDRESS
#error "Metadata page must immediately precede the calibration page."
#endif

#if (CALIBRATION_END_ADDRESS != FLASH_END_ADDRESS)
#error "Calibration area must be the last page of Flash."
#endif

#endif /* NOWOBOOT_BOARD_CONFIG_H */
