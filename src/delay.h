#ifndef NOWOBOOT_DELAY_H
#define NOWOBOOT_DELAY_H

#include <stdint.h>

/*
 * Blocking millisecond delay using the Cortex-M4 SysTick timer without its
 * interrupt.  SysTick is left disabled on return, so the application started
 * by the bootloader can configure it independently.
 */
void delay_ms(uint32_t milliseconds);

#endif /* NOWOBOOT_DELAY_H */
