#include "metadata_crc.h"

#define METADATA_CRC_POLYNOMIAL     (0x00001021UL)
#define METADATA_CRC_TEST_MASK      (0x00008000UL)
#define METADATA_CRC_BYTE_SHIFT     (8U)
#define METADATA_CRC_BITS_PER_BYTE  (8U)

uint32_t metadata_crc_update(uint32_t crc_value,
                             const volatile uint8_t *data,
                             uint32_t length)
{
    uint32_t byte_index;
    uint32_t bit_index;

    for (byte_index = 0UL; byte_index < length; byte_index++) {
        int32_t signed_byte = (int32_t)(int8_t)data[byte_index];

        crc_value ^= ((uint32_t)signed_byte) << METADATA_CRC_BYTE_SHIFT;

        for (bit_index = 0UL; bit_index < METADATA_CRC_BITS_PER_BYTE; bit_index++) {
            if ((crc_value & METADATA_CRC_TEST_MASK) != 0UL) {
                crc_value = (crc_value << 1) ^ METADATA_CRC_POLYNOMIAL;
            } else {
                crc_value <<= 1;
            }
        }
    }

    return crc_value;
}
