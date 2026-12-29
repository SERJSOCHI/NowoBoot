#ifndef NOWOBOOT_BOOTLOADER_H
#define NOWOBOOT_BOOTLOADER_H

/*
 * UART bootloader core implementing the XDM2041 host protocol.
 *
 * main() calls, in order:
 *   1. bootloader_uart_init()       - USART0 + RX interrupt
 *   2. bootloader_lcd_init()        - display and initial status screen
 *   3. bootloader_prepare_session() - load metadata and prepare the session
 *   4. bootloader_run()             - state machine; never returns
 *
 * bootloader_lcd_init() is provided by the LCD module.  USART0 is already
 * listening during display initialisation, so the host may send "start"
 * before bootloader_prepare_session() is called.
 */

#define HOST_RETRY_WINDOW_MS        (100UL)      /* extra host search window */
#define HOST_RETRY_POLL_INTERVAL_MS (1UL)        /* "start" polling interval */

void bootloader_uart_init(void);
void bootloader_prepare_session(void);
void bootloader_run(void);

/* USART0 RX interrupt handler, exported to override the startup weak alias. */
void USART0_IRQHandler(void);

#endif /* NOWOBOOT_BOOTLOADER_H */
