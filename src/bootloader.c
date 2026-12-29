#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "gd32f30x.h"
#include "board_config.h"
#include "bootloader.h"
#include "delay.h"
#include "flash_driver.h"
#include "lcd.h"
#include "metadata_crc.h"

/* ------------------------------------------------------------------------- */
/* Host link and protocol constants                                           */
/* ------------------------------------------------------------------------- */

/*
 * Host protocol used by tools/xdm2041_bootloader.py and
 * tools/xdm2041_load_calibration.py:
 *
 *   host -> "start"    bootloader -> '7' (ACK)
 *   host -> 0x05       erase application, ACK
 *   host -> packet_cnt ACK
 *   host -> N packets  ACK after every complete packet (the last packet is
 *                       committed after one second of RX silence), then ACK
 *   host -> 0x02       erase calibration, ACK
 *   host -> 0x01       ACK
 *   host -> 2048 bytes commit after one second of RX silence, ACK
 *   host -> 0x14       ACK immediately, then clear the stay flag if needed and
 *                      attempt to start the application (no second ACK)
 */

#define PROTOCOL_START_PATTERN          "start"
#define PROTOCOL_START_PATTERN_LENGTH   ((uint8_t)(sizeof(PROTOCOL_START_PATTERN) - 1U))
#define PROTOCOL_ACK_CHARACTER          ((uint8_t)'7')
#define BOOT_UART_BAUDRATE              (115200UL)

#define PROTOCOL_COMMAND_APP_AREA       (0x05U)
#define PROTOCOL_COMMAND_CALIBRATION    (0x02U)
#define PROTOCOL_COMMAND_EXIT           (0x14U)

#define PROTOCOL_PACKET_SIZE_BYTES      (10240UL)        /* host packet size: 10 KiB */
#define PROTOCOL_RX_BUFFER_SIZE_BYTES   (PROTOCOL_PACKET_SIZE_BYTES)
#define PROTOCOL_APP_MAX_PACKET_COUNT \
    ((APP_SIZE_BYTES + PROTOCOL_PACKET_SIZE_BYTES - 1UL) / PROTOCOL_PACKET_SIZE_BYTES)
#define PROTOCOL_CALIBRATION_PACKET_COUNT (1UL)          /* calibration uses one packet */
#define PROTOCOL_PACKET_END_QUIET_MS    (1000UL)         /* RX-silence interval ending the last packet */
#define PROTOCOL_RX_PROGRESS_POLL_MS    (10UL)           /* display refresh during quiet wait */

#define BOOT_UART_IRQ_GROUP             NVIC_PRIGROUP_PRE2_SUB2
#define BOOT_UART_IRQ_PREEMPTION        (1U)
#define BOOT_UART_IRQ_SUBPRIORITY       (1U)

/* ------------------------------------------------------------------------- */
/* Persistent metadata and application-launch constants                      */
/* ------------------------------------------------------------------------- */

#define METADATA_STRUCT_SIZE_BYTES      (44UL)           /* metadata object size */
#define METADATA_CRC_OFFSET_BYTES       (4UL)            /* metadata CRC word offset */
#define METADATA_BOOT_FLAG_OFFSET_BYTES (8UL)            /* stay-in-bootloader flag offset */

/* Value found at metadata offset 8 which forces the bootloader to stay active. */
#define METADATA_STAY_IN_BOOTLOADER_MAGIC (0x0000A5A5UL)

/*
 * While the stay flag is set and no host session has started, the main loop
 * allows this many passes for the host to connect. Once a valid host command
 * starts the session, this pass limit is lifted; the session ends explicitly
 * with command 0x14.
 */
#define STAY_IN_BOOTLOADER_TIMEOUT_ITERATIONS (10000000UL)

#define SRAM_STACK_ALIGNMENT_BYTES      (4UL)            /* AAPCS stack alignment */

/*
 * Initial MSP validation combines the compatibility mask
 * (initial_msp & 0x2FFE0000) == 0x20000000 with the actual SRAM bounds and
 * 4-byte alignment.  The reset vector must have the Thumb bit set and point
 * inside the application Flash window.
 */
#define APP_INITIAL_SP_VALID_MASK       (0x2FFE0000UL)
#define APP_INITIAL_SP_VALID_VALUE      (0x20000000UL)
#define APP_RESET_VECTOR_OFFSET_BYTES   (4UL)
#define CORTEX_M_THUMB_BIT              (1UL)
#define APP_VECTOR_TABLE_OFFSET_BYTES   (APP_BASE_ADDRESS - BOOTLOADER_BASE_ADDRESS)

#if (PROTOCOL_APP_MAX_PACKET_COUNT > 255UL)
#error "Host packet count is sent as one byte."
#endif

#if (PROTOCOL_RX_BUFFER_SIZE_BYTES < CALIBRATION_SIZE_BYTES)
#error "The shared RX buffer must hold a complete calibration image."
#endif

/*
 * The 44-byte metadata object stored at the beginning of the metadata page.
 * The bootloader uses two fields:
 *   - offset 4: CRC accumulator stored after an application upload
 *   - offset 8: 0x0000A5A5 requests that the bootloader remain active
 * All other bytes are preserved when the page is rewritten.
 */
typedef struct {
    uint32_t reserved_word_00;
    uint32_t firmware_crc;
    uint32_t bootloader_stay_flag;
    uint8_t reserved_tail[METADATA_STRUCT_SIZE_BYTES - (3UL * sizeof(uint32_t))];
} boot_metadata_t;

_Static_assert(sizeof(boot_metadata_t) == METADATA_STRUCT_SIZE_BYTES,
               "Metadata object size mismatch");
_Static_assert(offsetof(boot_metadata_t, firmware_crc) == METADATA_CRC_OFFSET_BYTES,
               "Metadata CRC offset mismatch");
_Static_assert(offsetof(boot_metadata_t, bootloader_stay_flag) == METADATA_BOOT_FLAG_OFFSET_BYTES,
               "Metadata stay-flag offset mismatch");

/* Bootloader protocol states. */
typedef enum {
    BOOT_STATE_WAIT_FOR_START = 0,
    BOOT_STATE_ACTIVE = 1,
    BOOT_STATE_ERASE_APP = 2,
    BOOT_STATE_WAIT_APP_PACKET_COUNT = 3,
    BOOT_STATE_RECEIVE_APP = 4,
    BOOT_STATE_ERASE_CALIBRATION = 5,
    BOOT_STATE_WAIT_CALIBRATION_PACKET_COUNT = 6,
    BOOT_STATE_RECEIVE_CALIBRATION = 7,
    BOOT_STATE_EXIT = 8
} boot_state_t;

/* Host link state shared between the USART0 ISR and the main loop. */
static volatile boot_state_t g_bootloader_state;
/* Command byte received in ACTIVE and pending consumption by the main loop. */
static volatile uint8_t g_pending_command_byte;
/* Last count byte received in a WAIT_*_PACKET_COUNT state. */
static volatile uint32_t g_requested_packet_count;
/* Validated application packet count used while receiving application data. */
static volatile uint32_t g_expected_app_packet_count;
static volatile uint32_t g_current_packet_index;
/* Number of payload bytes received for the current packet. */
static volatile uint32_t g_packet_received_length;
/* Set when the buffer holds a complete non-final application packet. */
static volatile uint8_t g_nonfinal_packet_ready;

/*
 * Sliding-window matcher state for the literal "start".  Keeping the last
 * PROTOCOL_START_PATTERN_LENGTH bytes lets a failed window overlap the next
 * candidate, including when both end and start with the letter 's'.
 */
static volatile uint8_t g_start_match_index;
static volatile uint8_t g_start_detected;
static volatile uint8_t g_start_match_buffer[PROTOCOL_START_PATTERN_LENGTH];

/* Receive area: 10 KiB for application packets, also holds 2 KiB calibration. */
static volatile uint8_t g_receive_buffer[PROTOCOL_RX_BUFFER_SIZE_BYTES];

/*
 * g_metadata holds the 44-byte object.  The metadata page is rewritten as a
 * full 2 KiB page image: bootloader_build_metadata_page() copies these 44 bytes
 * into a zero-filled page, so bytes outside the object are deterministic.
 */
static boot_metadata_t g_metadata;
static uint32_t g_metadata_page_words[METADATA_PAGE_SIZE_BYTES / sizeof(uint32_t)];

/* Main-loop bookkeeping. */
static uint32_t g_progress_tiles_drawn;
static uint32_t g_stay_iteration_count;
static uint32_t g_tail_candidate_length;
static uint8_t g_host_session_active;

static int bootloader_stay_requested(void)
{
    return g_metadata.bootloader_stay_flag == METADATA_STAY_IN_BOOTLOADER_MAGIC;
}

static const volatile uint8_t *bootloader_received_data(void)
{
    /*
     * The ISR fills the receive buffer. Main-loop callers access the byte
     * range confirmed by the protocol state and treat the buffer as read-only.
     */
    return g_receive_buffer;
}

static void bootloader_build_metadata_page(void)
{
    memset(g_metadata_page_words, 0, sizeof(g_metadata_page_words));
    memcpy(g_metadata_page_words, &g_metadata, sizeof(g_metadata));
}

static int bootloader_write_metadata_page(void)
{
    bootloader_build_metadata_page();
    return flash_driver_program_metadata_page(g_metadata_page_words) == FLASH_DRIVER_OK;
}

static void bootloader_transmit_byte(uint8_t byte_value)
{
    usart_data_transmit(BOOT_UART_PERIPH, (uint32_t)byte_value);
    while (usart_flag_get(BOOT_UART_PERIPH, USART_FLAG_TBE) == RESET) {
    }
    /* Wait for the stop bit to leave the shifter before returning to the caller. */
    while (usart_flag_get(BOOT_UART_PERIPH, USART_FLAG_TC) == RESET) {
    }
}

static void bootloader_send_ack(void)
{
    bootloader_transmit_byte(PROTOCOL_ACK_CHARACTER);
}

static void bootloader_show_flash_progress(uint32_t completed, uint32_t total)
{
    lcd_draw_progress_bar(completed, total);
}

static void bootloader_show_calibration_receive_progress(void)
{
    lcd_draw_progress_bar(g_packet_received_length, CALIBRATION_SIZE_BYTES);
}

static void bootloader_reset_start_matcher(void)
{
    g_start_match_index = 0U;
    g_start_detected = 0U;
    for (uint32_t index = 0UL; index < PROTOCOL_START_PATTERN_LENGTH; index++) {
        g_start_match_buffer[index] = 0U;
    }
}

static int bootloader_start_pattern_matches(void)
{
    for (uint32_t index = 0UL; index < PROTOCOL_START_PATTERN_LENGTH; index++) {
        if (g_start_match_buffer[index] != (uint8_t)PROTOCOL_START_PATTERN[index]) {
            return 0;
        }
    }
    return 1;
}

static void bootloader_accept_start(void)
{
    g_host_session_active = 1U;
    g_stay_iteration_count = 0UL;
    bootloader_reset_start_matcher();
    g_pending_command_byte = 0U;
    g_bootloader_state = BOOT_STATE_ACTIVE;
    bootloader_send_ack();
}

static void bootloader_reset_receive_window(void)
{
    g_packet_received_length = 0UL;
    g_nonfinal_packet_ready = 0U;
    g_tail_candidate_length = 0UL;
}

static void bootloader_clear_receive_state(void)
{
    bootloader_reset_receive_window();
    g_requested_packet_count = 0UL;
    g_expected_app_packet_count = 0UL;
    g_pending_command_byte = 0U;
}

static uint8_t bootloader_take_command_byte(void)
{
    uint32_t saved_primask;
    uint8_t command_byte;

    /*
     * Snapshot and clear the byte atomically with respect to the RX interrupt,
     * so a command arriving in the same few cycles cannot be lost.
     */
    saved_primask = __get_PRIMASK();
    __disable_irq();
    command_byte = g_pending_command_byte;
    g_pending_command_byte = 0U;
    __set_PRIMASK(saved_primask);
    return command_byte;
}

static uint32_t bootloader_take_requested_packet_count(void)
{
    uint32_t saved_primask;
    uint32_t requested_count;

    saved_primask = __get_PRIMASK();
    __disable_irq();
    requested_count = g_requested_packet_count;
    g_requested_packet_count = 0UL;
    __set_PRIMASK(saved_primask);
    return requested_count;
}

static void bootloader_abort_transfer(void)
{
    bootloader_clear_receive_state();
    g_bootloader_state = BOOT_STATE_WAIT_FOR_START;
}

static void bootloader_finish_receive(void)
{
    g_nonfinal_packet_ready = 0U;
    g_tail_candidate_length = 0UL;
    g_packet_received_length = 0UL;
    g_current_packet_index = 0UL;
    g_expected_app_packet_count = 0UL;
    g_requested_packet_count = 0UL;
    g_pending_command_byte = 0U;
    g_bootloader_state = BOOT_STATE_ACTIVE;
    bootloader_send_ack();
}

/*
 * The last application packet and calibration have no length field.  They end
 * when the non-zero received byte count has remained unchanged for one quiet
 * interval.
 */
typedef enum {
    BOOT_TAIL_WAITING = 0,
    BOOT_TAIL_READY
} boot_tail_state_t;

typedef void (*bootloader_wait_progress_t)(void);

static boot_tail_state_t bootloader_wait_for_packet_end(
    uint32_t *confirmed_length,
    bootloader_wait_progress_t progress)
{
    uint32_t received_length = g_packet_received_length;

    if (received_length == 0UL) {
        return BOOT_TAIL_WAITING;
    }
    if (received_length != g_tail_candidate_length) {
        g_tail_candidate_length = received_length;
        if (progress == 0) {
            delay_ms(PROTOCOL_PACKET_END_QUIET_MS);
        } else {
            uint32_t elapsed = 0UL;

            while (elapsed < PROTOCOL_PACKET_END_QUIET_MS) {
                uint32_t step = PROTOCOL_PACKET_END_QUIET_MS - elapsed;

                if (step > PROTOCOL_RX_PROGRESS_POLL_MS) {
                    step = PROTOCOL_RX_PROGRESS_POLL_MS;
                }
                delay_ms(step);
                elapsed += step;
                progress();
            }
        }
        return BOOT_TAIL_WAITING;
    }

    g_tail_candidate_length = 0UL;
    *confirmed_length = received_length;
    return BOOT_TAIL_READY;
}

/*
 * Called from USART0_IRQHandler for every received byte. The active protocol
 * state determines how each byte is handled.
 */
static void bootloader_process_received_byte(uint8_t received_value)
{
    switch (g_bootloader_state) {
    case BOOT_STATE_WAIT_FOR_START:
        if (g_start_detected != 0U) {
            break;
        }
        if (g_start_match_index < PROTOCOL_START_PATTERN_LENGTH) {
            g_start_match_buffer[g_start_match_index] = received_value;
            g_start_match_index++;
        } else {
            for (uint32_t index = 1UL; index < PROTOCOL_START_PATTERN_LENGTH; index++) {
                g_start_match_buffer[index - 1UL] = g_start_match_buffer[index];
            }
            g_start_match_buffer[PROTOCOL_START_PATTERN_LENGTH - 1U] = received_value;
        }
        if (g_start_match_index == PROTOCOL_START_PATTERN_LENGTH) {
            if (bootloader_start_pattern_matches() != 0) {
                g_start_detected = 1U;
                g_start_match_index = 0U;
            }
        }
        break;

    case BOOT_STATE_ACTIVE:
        g_pending_command_byte = received_value;
        break;

    case BOOT_STATE_WAIT_APP_PACKET_COUNT:
    case BOOT_STATE_WAIT_CALIBRATION_PACKET_COUNT:
        /* Packet counts are transmitted as one byte. */
        g_requested_packet_count = (uint32_t)received_value;
        break;

    case BOOT_STATE_RECEIVE_APP:
        if ((g_nonfinal_packet_ready == 0U) &&
            (g_current_packet_index < g_expected_app_packet_count)) {
            uint32_t received_length = g_packet_received_length;

            if (received_length < PROTOCOL_PACKET_SIZE_BYTES) {
                g_receive_buffer[received_length] = received_value;
                received_length++;
                g_packet_received_length = received_length;
            }
            /*
             * The ISR flags complete non-last packets as ready here. The main
             * loop commits the last packet after the quiet interval.
             */
            if (((g_current_packet_index + 1UL) < g_expected_app_packet_count) &&
                (received_length == PROTOCOL_PACKET_SIZE_BYTES)) {
                g_nonfinal_packet_ready = 1U;
            }
        }
        break;

    case BOOT_STATE_RECEIVE_CALIBRATION:
        if (g_packet_received_length < CALIBRATION_SIZE_BYTES) {
            uint32_t received_length = g_packet_received_length;
            g_receive_buffer[received_length] = received_value;
            g_packet_received_length = received_length + 1UL;
        }
        break;

    default:
        /* Other states ignore payload bytes. */
        break;
    }
}

void USART0_IRQHandler(void)
{
    if (usart_interrupt_flag_get(BOOT_UART_PERIPH, USART_INT_FLAG_RBNE) != RESET) {
        uint8_t received_value = (uint8_t)usart_data_receive(BOOT_UART_PERIPH);
        bootloader_process_received_byte(received_value);
    }
}

void bootloader_uart_init(void)
{
    g_bootloader_state = BOOT_STATE_WAIT_FOR_START;
    g_pending_command_byte = 0U;
    g_requested_packet_count = 0UL;
    g_expected_app_packet_count = 0UL;
    g_current_packet_index = 0UL;
    g_packet_received_length = 0UL;
    g_nonfinal_packet_ready = 0U;
    g_host_session_active = 0U;
    bootloader_reset_start_matcher();

    rcu_periph_clock_enable(BOOT_UART_GPIO_CLOCK);
    rcu_periph_clock_enable(BOOT_UART_CLOCK);

    /* PA9 = USART0_TX push-pull alternate function, PA10 = floating input. */
    gpio_init(BOOT_UART_GPIO_PORT, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, BOOT_UART_TX_PIN);
    gpio_init(BOOT_UART_GPIO_PORT, GPIO_MODE_IN_FLOATING, GPIO_OSPEED_50MHZ, BOOT_UART_RX_PIN);

    usart_deinit(BOOT_UART_PERIPH);
    usart_baudrate_set(BOOT_UART_PERIPH, BOOT_UART_BAUDRATE);
    usart_word_length_set(BOOT_UART_PERIPH, USART_WL_8BIT);
    usart_stop_bit_set(BOOT_UART_PERIPH, USART_STB_1BIT);
    usart_parity_config(BOOT_UART_PERIPH, USART_PM_NONE);
    usart_receive_config(BOOT_UART_PERIPH, USART_RECEIVE_ENABLE);
    usart_transmit_config(BOOT_UART_PERIPH, USART_TRANSMIT_ENABLE);
    usart_enable(BOOT_UART_PERIPH);

    nvic_priority_group_set(BOOT_UART_IRQ_GROUP);
    nvic_irq_enable((uint8_t)BOOT_UART_IRQN, BOOT_UART_IRQ_PREEMPTION, BOOT_UART_IRQ_SUBPRIORITY);
    usart_interrupt_enable(BOOT_UART_PERIPH, USART_INT_RBNE);
}

void bootloader_prepare_session(void)
{
    /* Load the 44-byte metadata object from the start of the metadata page. */
    memset(&g_metadata, 0, sizeof(g_metadata));
    memcpy(&g_metadata, (const void *)(uintptr_t)METADATA_BASE_ADDRESS, sizeof(g_metadata));

    g_progress_tiles_drawn = 0UL;
    g_stay_iteration_count = 0UL;
    g_host_session_active = 0U;
    bootloader_clear_receive_state();
    g_current_packet_index = 0UL;

    if (bootloader_stay_requested() != 0) {
        /* The application asked to stay in the bootloader: ACK immediately. */
        bootloader_reset_start_matcher();
        g_bootloader_state = BOOT_STATE_ACTIVE;
        bootloader_send_ack();
    }
}

static int bootloader_poll_for_start_window(void)
{
    for (uint32_t retry_elapsed = 0UL;
         retry_elapsed < HOST_RETRY_WINDOW_MS;
         retry_elapsed += HOST_RETRY_POLL_INTERVAL_MS) {
        if (g_start_detected != 0U) {
            bootloader_accept_start();
            return 1;
        }
        delay_ms(HOST_RETRY_POLL_INTERVAL_MS);
    }
    if (g_start_detected != 0U) {
        bootloader_accept_start();
        return 1;
    }
    return 0;
}

static void bootloader_handle_wait_for_start(void)
{
    if (g_start_detected != 0U) {
        bootloader_accept_start();
        return;
    }

    if (g_progress_tiles_drawn < LCD_PROGRESS_TILE_COUNT) {
        g_progress_tiles_drawn++;
    } else {
        /*
         * Once all progress tiles are drawn, poll for "start" for a short
         * host-retry window before entering the exit state.  This allows a
         * host that is still retrying to enter the bootloader before the
         * application is launched.
         */

        bootloader_reset_receive_window();
        if (bootloader_poll_for_start_window() != 0) {
            return;
        }
        g_bootloader_state = BOOT_STATE_EXIT;
    }

    lcd_draw_progress_bar(g_progress_tiles_drawn, LCD_PROGRESS_TILE_COUNT);
    delay_ms(LCD_PROGRESS_STEP_DELAY_MS);

}

static void bootloader_handle_active(void)
{
    uint8_t command;

    /*
     * With the stay flag set, allow a bounded number of passes for a host to
     * start a session. Once the session is active, command 0x14 ends it.
     */
    if ((bootloader_stay_requested() != 0) && (g_host_session_active == 0U)) {
        g_stay_iteration_count++;
        if (g_stay_iteration_count > STAY_IN_BOOTLOADER_TIMEOUT_ITERATIONS) {
            g_bootloader_state = BOOT_STATE_EXIT;
            return;
        }
    } else {
        g_stay_iteration_count = 0UL;
    }

    command = bootloader_take_command_byte();
    if (command == 0U) {
        return;
    }

    switch (command) {
    case PROTOCOL_COMMAND_APP_AREA:
        g_host_session_active = 1U;
        g_bootloader_state = BOOT_STATE_ERASE_APP;
        break;

    case PROTOCOL_COMMAND_CALIBRATION:
        g_host_session_active = 1U;
        g_bootloader_state = BOOT_STATE_ERASE_CALIBRATION;
        break;

    case PROTOCOL_COMMAND_EXIT:
        g_host_session_active = 1U;
        g_bootloader_state = BOOT_STATE_EXIT;
        bootloader_send_ack();
        break;

    default:
        /* Unknown short commands are ignored. */
        break;
    }
}

static void bootloader_handle_erase_app(void)
{
    bootloader_clear_receive_state();
    g_current_packet_index = 0UL;

    lcd_draw_progress_bar(0UL, APP_ERASE_PAGE_COUNT);
    if (flash_driver_erase_application_with_progress(bootloader_show_flash_progress) != FLASH_DRIVER_OK) {
        /* No error code exists in the host protocol; fail closed and go idle. */
        bootloader_abort_transfer();
        return;
    }

    /*
     * Change the ISR-facing state before ACK so the count byte, which the host
     * may send immediately after receiving ACK, cannot be lost.
     */
    g_bootloader_state = BOOT_STATE_WAIT_APP_PACKET_COUNT;
    bootloader_send_ack();
}

static void bootloader_handle_wait_app_packet_count(void)
{
    uint32_t requested_count = bootloader_take_requested_packet_count();

    if (requested_count == 0UL) {
        return;
    }

    if (requested_count > PROTOCOL_APP_MAX_PACKET_COUNT) {
        /* Wait for a valid count so programming stays within the app region. */
        return;
    }

    g_expected_app_packet_count = requested_count;
    g_current_packet_index = 0UL;
    bootloader_reset_receive_window();
    g_bootloader_state = BOOT_STATE_RECEIVE_APP;
    bootloader_send_ack();
}

static void bootloader_append_application_crc(uint32_t packet_index, uint32_t length)
{
    uint32_t crc_value;

    /*
     * Packet zero starts a new CRC accumulator; later packets continue from
     * the value stored in the metadata object.
     */
    crc_value = (packet_index == 0UL) ? 0UL : g_metadata.firmware_crc;
    g_metadata.firmware_crc = metadata_crc_update(
        crc_value,
        bootloader_received_data(),
        length);
}

static int bootloader_program_app_packet(uint32_t length)
{
    uint32_t destination = APP_BASE_ADDRESS + (g_current_packet_index * PROTOCOL_PACKET_SIZE_BYTES);

    if ((length == 0UL) ||
        (length > PROTOCOL_PACKET_SIZE_BYTES) ||
        (destination + length > APP_END_ADDRESS_EXCLUSIVE)) {
        return 0;
    }

    if (flash_driver_program_bytes(
            destination,
            bootloader_received_data(),
            length) != FLASH_DRIVER_OK) {
        return 0;
    }

    bootloader_append_application_crc(g_current_packet_index, length);
    return 1;
}

static void bootloader_handle_receive_app(void)
{
    uint32_t length;
    boot_tail_state_t tail_state;

    if (g_nonfinal_packet_ready != 0U) {
        /* Full non-last 10 KiB packet: program immediately and ACK. */
        length = g_packet_received_length;
        if (bootloader_program_app_packet(length) == 0) {
            bootloader_abort_transfer();
            return;
        }

        g_nonfinal_packet_ready = 0U;
        g_current_packet_index++;
        g_packet_received_length = 0UL;
        /* Advance packet index and length before the ACK to receive the next packet safely. */
        bootloader_send_ack();
        return;
    }

    lcd_draw_progress_bar(g_current_packet_index, g_expected_app_packet_count);

    if (g_current_packet_index >= g_expected_app_packet_count) {
        return;
    }

    if ((g_current_packet_index + 1UL) != g_expected_app_packet_count) {
        /* Non-last packet is still arriving; the ISR will flag it when full. */
        return;
    }

    /* Last packet: commit once its non-zero length has been stable for 1 s. */
    tail_state = bootloader_wait_for_packet_end(&length, 0);
    if (tail_state == BOOT_TAIL_WAITING) {
        return;
    }
    if (bootloader_program_app_packet(length) == 0) {
        bootloader_abort_transfer();
        return;
    }

    /* Persist the metadata page with the updated CRC. */
    if (bootloader_write_metadata_page() == 0) {
        bootloader_abort_transfer();
        return;
    }

    g_current_packet_index++;
    lcd_draw_progress_bar(g_current_packet_index, g_expected_app_packet_count);
    bootloader_finish_receive();
}

static void bootloader_handle_erase_calibration(void)
{
    bootloader_clear_receive_state();

    lcd_draw_progress_bar(0UL, CALIBRATION_ERASE_PAGE_COUNT);
    if (flash_driver_erase_calibration_with_progress(bootloader_show_flash_progress) != FLASH_DRIVER_OK) {
        bootloader_abort_transfer();
        return;
    }

    g_bootloader_state = BOOT_STATE_WAIT_CALIBRATION_PACKET_COUNT;
    bootloader_send_ack();
}

static void bootloader_handle_wait_calibration_packet_count(void)
{
    if (bootloader_take_requested_packet_count() != PROTOCOL_CALIBRATION_PACKET_COUNT) {
        return;
    }

    bootloader_reset_receive_window();
    g_bootloader_state = BOOT_STATE_RECEIVE_CALIBRATION;
    bootloader_send_ack();
}

static void bootloader_handle_receive_calibration(void)
{
    uint32_t length;
    boot_tail_state_t tail_state;

    bootloader_show_calibration_receive_progress();

    /*
     * Calibration is always one 2 KiB page.  The host script sends exactly
     * 2048 bytes and no length, so the end is detected by 1 s of silence.
     */
    tail_state = bootloader_wait_for_packet_end(
        &length,
        bootloader_show_calibration_receive_progress);
    if (tail_state == BOOT_TAIL_WAITING) {
        return;
    }

    lcd_show_caption(LCD_CAPTION_WRITING_CAL);
    lcd_draw_progress_bar(0UL, length);
    if (flash_driver_program_bytes_with_progress(
            CALIBRATION_BASE_ADDRESS,
            bootloader_received_data(),
            length,
            bootloader_show_flash_progress) != FLASH_DRIVER_OK) {
        bootloader_abort_transfer();
        return;
    }

    bootloader_finish_receive();
}

static int bootloader_application_vectors_valid(uint32_t *stack_pointer, uint32_t *reset_vector)
{
    const uint32_t *vectors = (const uint32_t *)(uintptr_t)APP_BASE_ADDRESS;
    uint32_t initial_stack_pointer = vectors[0];
    uint32_t reset_handler = vectors[APP_RESET_VECTOR_OFFSET_BYTES / sizeof(uint32_t)];
    uint32_t reset_handler_address = reset_handler & ~CORTEX_M_THUMB_BIT;

    if ((initial_stack_pointer & APP_INITIAL_SP_VALID_MASK) !=
        APP_INITIAL_SP_VALID_VALUE) {
        return 0;
    }

    if ((initial_stack_pointer <= SRAM_BASE_ADDRESS) ||
        (initial_stack_pointer > SRAM_END_ADDRESS) ||
        ((initial_stack_pointer & (SRAM_STACK_ALIGNMENT_BYTES - 1UL)) != 0UL)) {
        return 0;
    }

    if ((reset_handler & CORTEX_M_THUMB_BIT) == 0UL) {
        return 0;
    }

    if ((reset_handler_address < APP_BASE_ADDRESS) ||
        (reset_handler_address > APP_LAST_VALID_ADDRESS)) {
        return 0;
    }

    *stack_pointer = initial_stack_pointer;
    *reset_vector = reset_handler;
    return 1;
}

static void bootloader_prepare_application_launch(void)
{
    /*
     * USART0 and its NVIC line remain configured for the application.  Drain
     * all already-received bytes and clear the latched pending bit so the
     * interrupt cannot fire before the application installs its own USART0
     * handler.
     */
    while (usart_flag_get(BOOT_UART_PERIPH, USART_FLAG_RBNE) != RESET) {
        (void)usart_data_receive(BOOT_UART_PERIPH);
    }
    NVIC_ClearPendingIRQ((IRQn_Type)BOOT_UART_IRQN);

    /*
     * Relocate the vector table to the application. This supports application
     * images whose startup code relies on the bootloader to set VTOR. The reset
     * handler is entered through its Thumb vector.
     */
    nvic_vector_table_set(NVIC_VECTTAB_FLASH, APP_VECTOR_TABLE_OFFSET_BYTES);
    __DSB();
    __ISB();
}

/*
 * Minimal launch helper with all preparation completed before the jump and no
 * stack frame. After __set_MSP(), GCC must emit MSR followed by a sibling BX;
 * a normal epilogue or saved return address would consume space below the new
 * MSP. Keeping the preparation in a separate function guarantees that code
 * shape.
 */
static void __attribute__((noinline, optimize("Os")))
bootloader_start_application(uint32_t stack_pointer, uint32_t reset_vector)
{
    void (*application_entry)(void) = (void (*)(void))(uintptr_t)reset_vector;

    /*
     * __set_MSP() is the official CMSIS intrinsic supplied with the GD32 SPL.
     * Keeping this helper non-inlined and size-optimised turns the trailing
     * C function-pointer call into a sibling call. This call uses BX and keeps
     * the new MSP intact for the application's reset handler. optimize("Os")
     * keeps that code shape even in debug builds.
     */
    __set_MSP(stack_pointer);
    application_entry();
}

static void bootloader_handle_exit(void)
{
    uint32_t stack_pointer;
    uint32_t reset_vector;

    /*
     * Clear the stay flag when present and rewrite the full metadata page.
     */
    if (bootloader_stay_requested() != 0) {
        g_metadata.bootloader_stay_flag = 0UL;
        if (bootloader_write_metadata_page() == 0) {
            /* Preserve the request and stay out of the application on failure. */
            g_metadata.bootloader_stay_flag = METADATA_STAY_IN_BOOTLOADER_MAGIC;
            bootloader_abort_transfer();
            return;
        }
    }

    if (bootloader_application_vectors_valid(&stack_pointer, &reset_vector) != 0) {
        bootloader_prepare_application_launch();
        bootloader_start_application(stack_pointer, reset_vector);
    }

    /*
     * If the application vectors are invalid, return to the wait state so a
     * blank or damaged application can be recovered over UART.
     */
    g_progress_tiles_drawn = LCD_PROGRESS_TILE_COUNT;
    g_bootloader_state = BOOT_STATE_WAIT_FOR_START;
}

void bootloader_run(void)
{
    for (;;) {
        switch (g_bootloader_state) {
        case BOOT_STATE_WAIT_FOR_START:
            lcd_show_caption(LCD_CAPTION_LOADING_APP);
            bootloader_handle_wait_for_start();
            break;
        case BOOT_STATE_ACTIVE:
            bootloader_handle_active();
            break;
        case BOOT_STATE_ERASE_APP:
            lcd_show_caption(LCD_CAPTION_ERASING_APP);
            bootloader_handle_erase_app();
            break;
        case BOOT_STATE_WAIT_APP_PACKET_COUNT:
            lcd_show_caption(LCD_CAPTION_WRITING_APP);
            lcd_draw_progress_bar(0UL, LCD_PROGRESS_TILE_COUNT);
            bootloader_handle_wait_app_packet_count();
            break;
        case BOOT_STATE_RECEIVE_APP:
            bootloader_handle_receive_app();
            break;
        case BOOT_STATE_ERASE_CALIBRATION:
            lcd_show_caption(LCD_CAPTION_ERASING_CAL);
            bootloader_handle_erase_calibration();
            break;
        case BOOT_STATE_WAIT_CALIBRATION_PACKET_COUNT:
            lcd_show_caption(LCD_CAPTION_RECEIVING_CAL);
            lcd_draw_progress_bar(0UL, CALIBRATION_SIZE_BYTES);
            bootloader_handle_wait_calibration_packet_count();
            break;
        case BOOT_STATE_RECEIVE_CALIBRATION:
            lcd_show_caption(LCD_CAPTION_RECEIVING_CAL);
            bootloader_handle_receive_calibration();
            break;
        case BOOT_STATE_EXIT:
            lcd_show_caption(LCD_CAPTION_LOADING_APP);
            lcd_draw_progress_bar(LCD_PROGRESS_TILE_COUNT, LCD_PROGRESS_TILE_COUNT);
            delay_ms(LCD_PROGRESS_STEP_DELAY_MS);
            bootloader_handle_exit();
            break;
        default:
            g_bootloader_state = BOOT_STATE_WAIT_FOR_START;
            break;
        }
    }
}
