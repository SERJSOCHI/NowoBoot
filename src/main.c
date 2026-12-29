#include "gd32f30x.h"
#include "bootloader.h"
#include "lcd.h"

int main(void)
{
    /*
     * SystemInit() has already selected 72 MHz PLL from IRC8M before main();
     * refresh SystemCoreClock from the RCU registers so delays and USART baud
     * generation use the actual 72 MHz value.
     */
    SystemCoreClockUpdate();

    /*
     * Startup order: USART0 first (so "start" sent during display
     * initialisation is captured by the RX interrupt), then the ILI9488 and
     * the bootloader status screen, then metadata handling and the main loop.
     */
    bootloader_uart_init();
    bootloader_lcd_init();
    bootloader_prepare_session();
    bootloader_run();

    /* bootloader_run() never returns. */
    for (;;) {
    }
}
