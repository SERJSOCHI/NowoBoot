#ifndef NOWOBOOT_METADATA_CRC_H
#define NOWOBOOT_METADATA_CRC_H

#include <stdint.h>

/*
 * CRC function for the XDM2041 boot metadata.
 *
 * The data format uses polynomial 0x1021 and tests bit 0x8000. The accumulator
 * is 32 bits wide and retains its full width after each shift. Each input byte
 * is sign-extended before it is inserted into the accumulator. The application
 * expects this exact value; a standard CRC-16/CCITT implementation produces a
 * different result.
 */
uint32_t metadata_crc_update(
    uint32_t crc_value,
    const volatile uint8_t *data,
    uint32_t length);

#endif /* NOWOBOOT_METADATA_CRC_H */
