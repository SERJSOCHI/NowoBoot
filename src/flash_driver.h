#ifndef NOWOBOOT_FLASH_DRIVER_H
#define NOWOBOOT_FLASH_DRIVER_H

#include <stdint.h>

typedef enum {
    FLASH_DRIVER_OK = 0,
    FLASH_DRIVER_ERROR = 1
} flash_driver_status_t;

/*
 * Optional progress observer for long Flash operations.  "completed" counts
 * successfully erased pages or successfully programmed bytes, and "total" is
 * the operation size.  Intermediate calls are monotonic.  A call with
 * completed == total follows successful completion of the whole operation.
 * If an operation fails, reporting stops at the last completed unit and
 * callbacks already made remain valid.
 *
 * The callback executes synchronously in the caller's context and must not
 * call back into the Flash driver.
 */
typedef void (*flash_driver_progress_callback_t)(uint32_t completed, uint32_t total);

/*
 * Program an arbitrary byte stream at an even Flash address.  The target
 * pages must already be erased.  Data is programmed as half-words through
 * the GD32F30x FMC SPL.  If the length is odd, the unused high byte of the
 * final half-word remains at 0xFF.
 */
flash_driver_status_t flash_driver_program_bytes(
    uint32_t address,
    const volatile uint8_t *data,
    uint32_t length);
flash_driver_status_t flash_driver_program_bytes_with_progress(
    uint32_t address,
    const volatile uint8_t *data,
    uint32_t length,
    flash_driver_progress_callback_t progress);

/* Erase a complete application or calibration region with optional progress. */
flash_driver_status_t flash_driver_erase_application_with_progress(
    flash_driver_progress_callback_t progress);
flash_driver_status_t flash_driver_erase_calibration_with_progress(
    flash_driver_progress_callback_t progress);

/*
 * Erase the metadata page and program it with exactly one 2 KiB page image.
 * The image is 512 little-endian 32-bit words.  Writing the complete page
 * keeps all bytes outside the 44-byte metadata object deterministic.
 */
flash_driver_status_t flash_driver_program_metadata_page(const uint32_t *page_words);

#endif /* NOWOBOOT_FLASH_DRIVER_H */
