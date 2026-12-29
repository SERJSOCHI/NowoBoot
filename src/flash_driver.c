#include "gd32f30x.h"
#include "board_config.h"
#include "flash_driver.h"

#define FLASH_METADATA_WORD_COUNT (METADATA_PAGE_SIZE_BYTES / sizeof(uint32_t))
#define FLASH_HALFWORD_SIZE_BYTES (2UL)
#define FLASH_WORD_SIZE_BYTES     (4UL)
#define FLASH_ODD_TAIL_HIGH_BYTE  (0x0000FF00UL)
#define FLASH_HALFWORD_HIGH_BYTE_SHIFT (8U)
#define FLASH_PROGRESS_CHUNK_BYTES      (128UL)

/*
 * FMC status flags are write-one-to-clear.  fmc_flag_clear() accepts a single
 * flag per call, therefore the three bank-0 flags are cleared separately.
 * Only bank 0 exists on a 256 KiB GD32F303CC.
 */
static void flash_clear_bank0_flags(void)
{
    fmc_flag_clear(FMC_FLAG_BANK0_END);
    fmc_flag_clear(FMC_FLAG_BANK0_WPERR);
    fmc_flag_clear(FMC_FLAG_BANK0_PGERR);
}

static void flash_report_progress(
    flash_driver_progress_callback_t progress,
    uint32_t completed,
    uint32_t total)
{
    if (progress != 0) {
        progress(completed, total);
    }
}

static flash_driver_status_t flash_driver_erase_pages_with_progress(
    uint32_t address,
    uint32_t page_count,
    flash_driver_progress_callback_t progress)
{
    uint32_t page_index;
    flash_driver_status_t status = FLASH_DRIVER_OK;

    if (page_count == 0UL) {
        return FLASH_DRIVER_OK;
    }

    if ((address < FLASH_BASE_ADDRESS) ||
        (address >= FLASH_END_ADDRESS) ||
        ((address & FLASH_PAGE_ALIGNMENT_MASK) != 0UL) ||
        (page_count > ((FLASH_END_ADDRESS - address) / FLASH_PAGE_SIZE_BYTES))) {
        return FLASH_DRIVER_ERROR;
    }

    fmc_unlock();
    flash_clear_bank0_flags();

    for (page_index = 0UL; page_index < page_count; page_index++) {
        fmc_state_enum operation_state =
            fmc_page_erase(address + (page_index * FLASH_PAGE_SIZE_BYTES));
        if (operation_state != FMC_READY) {
            status = FLASH_DRIVER_ERROR;
            break;
        }
        if ((page_index + 1UL) < page_count) {
            flash_report_progress(progress, page_index + 1UL, page_count);
        }
    }

    flash_clear_bank0_flags();
    fmc_lock();
    if ((status == FLASH_DRIVER_OK) && (page_count != 0UL)) {
        flash_report_progress(progress, page_count, page_count);
    }
    return status;
}

static flash_driver_status_t flash_driver_erase_pages(uint32_t address, uint32_t page_count)
{
    return flash_driver_erase_pages_with_progress(address, page_count, 0);
}

flash_driver_status_t flash_driver_program_bytes_with_progress(
    uint32_t address,
    const volatile uint8_t *data,
    uint32_t length,
    flash_driver_progress_callback_t progress)
{
    uint32_t byte_offset = 0UL;
    uint32_t reported_bytes = 0UL;
    flash_driver_status_t status = FLASH_DRIVER_OK;

    if (length == 0UL) {
        return FLASH_DRIVER_OK;
    }

    if ((data == 0) ||
        (address < FLASH_BASE_ADDRESS) ||
        (address >= FLASH_END_ADDRESS) ||
        ((address & (FLASH_HALFWORD_SIZE_BYTES - 1UL)) != 0UL) ||
        (length > (FLASH_END_ADDRESS - address))) {
        return FLASH_DRIVER_ERROR;
    }

    fmc_unlock();
    flash_clear_bank0_flags();

    while (byte_offset < length) {
        uint16_t halfword_value = (uint16_t)data[byte_offset];
        fmc_state_enum operation_state;

        if ((byte_offset + 1UL) < length) {
            halfword_value |= (uint16_t)(
                (uint16_t)data[byte_offset + 1UL] << FLASH_HALFWORD_HIGH_BYTE_SHIFT);
        } else {
            /* Keep the unused byte of an odd-sized image in the erased state. */
            halfword_value |= (uint16_t)FLASH_ODD_TAIL_HIGH_BYTE;
        }

        operation_state = fmc_halfword_program(address + byte_offset, halfword_value);
        if (operation_state != FMC_READY) {
            status = FLASH_DRIVER_ERROR;
            break;
        }
        byte_offset += FLASH_HALFWORD_SIZE_BYTES;

        if (progress != 0) {
            uint32_t completed_bytes = (byte_offset > length) ? length : byte_offset;

            if ((completed_bytes < length) &&
                ((completed_bytes - reported_bytes) >= FLASH_PROGRESS_CHUNK_BYTES)) {
                flash_report_progress(progress, completed_bytes, length);
                reported_bytes = completed_bytes;
            }
        }
    }

    flash_clear_bank0_flags();
    fmc_lock();
    if ((status == FLASH_DRIVER_OK) && (length != 0UL)) {
        flash_report_progress(progress, length, length);
    }
    return status;
}

flash_driver_status_t flash_driver_program_bytes(
    uint32_t address,
    const volatile uint8_t *data,
    uint32_t length)
{
    return flash_driver_program_bytes_with_progress(address, data, length, 0);
}

flash_driver_status_t flash_driver_erase_application_with_progress(
    flash_driver_progress_callback_t progress)
{
    return flash_driver_erase_pages_with_progress(APP_BASE_ADDRESS, APP_ERASE_PAGE_COUNT, progress);
}

flash_driver_status_t flash_driver_erase_calibration_with_progress(
    flash_driver_progress_callback_t progress)
{
    return flash_driver_erase_pages_with_progress(
        CALIBRATION_BASE_ADDRESS,
        CALIBRATION_ERASE_PAGE_COUNT,
        progress);
}

static flash_driver_status_t flash_driver_erase_metadata(void)
{
    return flash_driver_erase_pages(METADATA_BASE_ADDRESS, METADATA_ERASE_PAGE_COUNT);
}

flash_driver_status_t flash_driver_program_metadata_page(const uint32_t *page_words)
{
    uint32_t saved_primask;
    flash_driver_status_t status;

    if (page_words == 0) {
        return FLASH_DRIVER_ERROR;
    }

    /*
     * Metadata is rewritten after a successful final application packet and
     * when the stay flag is cleared during exit.  Mask interrupts for the
     * erase+program sequence so UART activity cannot stall on FMC access.
     */
    saved_primask = __get_PRIMASK();
    __disable_irq();

    status = flash_driver_erase_metadata();
    if (status == FLASH_DRIVER_OK) {
        fmc_unlock();
        flash_clear_bank0_flags();

        for (uint32_t word_index = 0; word_index < FLASH_METADATA_WORD_COUNT; word_index++) {
            fmc_state_enum operation_state = fmc_word_program(
                METADATA_BASE_ADDRESS + (word_index * FLASH_WORD_SIZE_BYTES),
                page_words[word_index]);
            if (operation_state != FMC_READY) {
                status = FLASH_DRIVER_ERROR;
                break;
            }
        }

        flash_clear_bank0_flags();
        fmc_lock();
    }

    __set_PRIMASK(saved_primask);
    return status;
}
