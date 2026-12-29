#include "gd32f30x.h"
#include "delay.h"

/*
 * SysTick reload for exactly one millisecond.
 * SystemCoreClock is 72,000,000 Hz (see system_gd32f30x.c), therefore the
 * reload value is 72,000 - 1.  SysTick counts down from LOAD to 0 and sets
 * COUNTFLAG on the 1 -> 0 transition.
 */
#define MILLISECONDS_PER_SECOND         (1000UL)
#define SYSTICK_CYCLES_PER_MILLISECOND  (SystemCoreClock / MILLISECONDS_PER_SECOND)
#define SYSTICK_RELOAD_VALUE           (SYSTICK_CYCLES_PER_MILLISECOND - 1UL)

void delay_ms(uint32_t milliseconds)
{
    if (milliseconds == 0UL) {
        return;
    }

    /*
     * CLKSOURCE = 1 selects the processor clock (HCLK), ENABLE starts the
     * counter and TICKINT remains 0 because this delay only polls COUNTFLAG.
     */
    SysTick->LOAD = SYSTICK_RELOAD_VALUE;
    SysTick->VAL = 0UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

    while (milliseconds != 0UL) {
        while ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) == 0UL) {
            /* Wait for one complete millisecond period. */
        }
        milliseconds--;
    }

    SysTick->CTRL = 0UL;
    SysTick->VAL = 0UL;
}
