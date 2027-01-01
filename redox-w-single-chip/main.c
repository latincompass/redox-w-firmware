/*
 * Redox-W single-chip unified keyboard transmitter
 *
 * Scans the full 5 x 14 (70-key) matrix of the one-piece keyboard with a single
 * Core51822B / YJ-14015 (nRF51822) module: 5 rows + 14 columns, all wired
 * directly to the one MCU (no second chip, no board-to-board wiring).
 *
 * Pure unified protocol:
 *   - one Gazell pipe (pipe 0), base_address_0 only
 *   - one 10-byte payload: for each row r, byte[2*r] = cols 0..6,
 *     byte[2*r+1] = cols 7..13. This is exactly the 10-byte matrix that
 *     QMK redox/wireless reconstructs from UART as
 *     row = uart[2*r] | (uart[2*r+1] << 7).
 *   - the Dongle receiver copies this payload straight to its UART buffer.
 */

#include "redox-w-single.h"
#include "nrf_drv_config.h"
#include "nrf_gzll.h"
#include "nrf_gpio.h"
#include "nrf_delay.h"
#include "nrf_drv_clock.h"
#include "nrf_drv_rtc.h"
#include "nrf51_bitfields.h"
#include "nrf51.h"

/*****************************************************************************/
/** Configuration */
/*****************************************************************************/

const nrf_drv_rtc_t rtc = NRF_DRV_RTC_INSTANCE(1);

static uint8_t ack_payload[NRF_GZLL_CONST_MAX_PAYLOAD_LENGTH];

/* Debounce time (1 ms per tick) */
#define DEBOUNCE 5
/* Go to sleep after 500 ticks (0.5 s) of inactivity */
#define INACTIVITY_THRESHOLD 500
/* Automatic retransmissions when a packet fails to get an ACK (e.g. cold
 * start out-of-sync or a brief CR2032 voltage sag during +TX). */
#define MAX_TX_FAILURE_RETRIES 20

/* Latest stable 10-byte matrix, also used for automatic retry. */
static uint8_t keys_latest[2 * ROWS] = {0};
static volatile bool tx_need_send = false;
static volatile bool tx_retry_pending = false;
static uint8_t tx_failure_count = 0;

/* Gazell channel table, identical to the Dongle receiver's channel table. */
#define CHANNEL_TABLE_SIZE 6
#define TIMESLOTS_PER_CHANNEL 2
static uint8_t channel_table[CHANNEL_TABLE_SIZE] = {4, 25, 42, 63, 77, 33};

/* Physical column pins indexed by QMK column 0..13 (leftmost -> rightmost):
 *   COL_PINS[0]  = C01 = P0.10 (pad24, QMK col0,  leftmost column)
 *   COL_PINS[13] = C14 = P0.29 (pad10, QMK col13, rightmost column)
 */
static const uint32_t COL_PINS[COLUMNS] = {
    C01, C02, C03, C04, C05, C06, C07,
    C08, C09, C10, C11, C12, C13, C14
};

/* Shared rows: row0..row4 */
static const uint32_t ROW_PINS[ROWS] = { R01, R02, R03, R04, R05 };

static void gpio_config(void)
{
    for (uint8_t r = 0; r < ROWS; ++r) {
        nrf_gpio_cfg_sense_input(ROW_PINS[r], NRF_GPIO_PIN_PULLDOWN, NRF_GPIO_PIN_SENSE_HIGH);
    }

    for (uint8_t c = 0; c < COLUMNS; ++c) {
        nrf_gpio_cfg_output(COL_PINS[c]);
        nrf_gpio_pin_clear(COL_PINS[c]);
    }
}

/* Scan all 14 columns into one 10-byte matrix buffer:
 *   keys_buffer[2*r]     = bits 0..6  -> QMK columns 0..6
 *   keys_buffer[2*r + 1] = bits 0..6  -> QMK columns 7..13
 * Scanning COL_PINS[13] down to COL_PINS[0] with shift-left puts QMK col c
 * in bit c of a 14-bit row, so the low byte is col0..6 and the high byte is
 * col7..13, matching QMK's uart[2*r] | (uart[2*r+1] << 7) exactly.
 */
static void read_keys(uint8_t *keys_buffer)
{
    uint16_t row_bits[ROWS] = {0};

    for (int8_t c = COLUMNS - 1; c >= 0; --c) {
        /* Force one cycle gap between driving the column and sampling IN.
         * NRF_GPIO->OUTSET and NRF_GPIO->IN are volatile. */
        nrf_gpio_pin_set(COL_PINS[c]);
        asm volatile("nop");
        uint32_t input = NRF_GPIO->IN;
        for (uint8_t r = 0; r < ROWS; ++r) {
            row_bits[r] = (uint16_t)((row_bits[r] << 1) | ((input >> ROW_PINS[r]) & 1));
        }
        nrf_gpio_pin_clear(COL_PINS[c]);
    }

    for (uint8_t r = 0; r < ROWS; ++r) {
        keys_buffer[2 * r]     = (uint8_t)(row_bits[r] & 0x7F);
        keys_buffer[2 * r + 1] = (uint8_t)((row_bits[r] >> 7) & 0x7F);
    }
}

static bool compare_keys(const uint8_t *first, const uint8_t *second, uint32_t size)
{
    for (uint32_t i = 0; i < size; ++i) {
        if (first[i] != second[i]) {
            return false;
        }
    }
    return true;
}

static bool empty_keys(const uint8_t *keys_buffer)
{
    for (uint8_t i = 0; i < 2 * ROWS; ++i) {
        if (keys_buffer[i]) {
            return false;
        }
    }
    return true;
}

static void handle_inactivity(const uint8_t *keys_buffer)
{
    static uint32_t inactivity_ticks = 0;

    if (empty_keys(keys_buffer)) {
        inactivity_ticks++;
        if (inactivity_ticks > INACTIVITY_THRESHOLD) {
            nrf_drv_rtc_disable(&rtc);
            /* Leave all columns driven high so a key press can wake the
             * pulldown+sense-high row inputs from SYSTEMOFF. */
            for (uint8_t c = 0; c < COLUMNS; ++c) {
                nrf_gpio_pin_set(COL_PINS[c]);
            }
            inactivity_ticks = 0;
            NRF_POWER->SYSTEMOFF = 1;
        }
    } else {
        inactivity_ticks = 0;
    }
}

static void handle_send(const uint8_t *keys_buffer)
{
    static uint8_t keys_snapshot[2 * ROWS] = {0};
    static uint32_t debounce_ticks = 0;

    if (compare_keys(keys_buffer, keys_snapshot, 2 * ROWS)) {
        debounce_ticks++;
        if (debounce_ticks == DEBOUNCE) {
            /* Single 10-byte payload on pipe 0; receiver copies it straight
             * into its 10-byte matrix buffer for the UART poll from QMK.
             * Queue it from the main loop so a busy TX FIFO never loses it. */
            for (uint8_t k = 0; k < 2 * ROWS; ++k) {
                keys_latest[k] = keys_snapshot[k];
            }
            tx_need_send = true;
            tx_failure_count = 0;
            debounce_ticks = 0;
        }
    } else {
        debounce_ticks = 0;
        for (uint8_t k = 0; k < 2 * ROWS; ++k) {
            keys_snapshot[k] = keys_buffer[k];
        }
    }
}

/* 1000 Hz debounce sampling */
static void tick(nrf_drv_rtc_int_type_t int_type)
{
    uint8_t keys_buffer[2 * ROWS];

    read_keys(keys_buffer);
    handle_inactivity(keys_buffer);
    handle_send(keys_buffer);
}

static void lfclk_config(void)
{
    nrf_drv_clock_init();
    nrf_drv_clock_lfclk_request(NULL);
}

static void rtc_config(void)
{
    nrf_drv_rtc_init(&rtc, NULL, tick);
    nrf_drv_rtc_tick_enable(&rtc, true);
    nrf_drv_rtc_enable(&rtc);
}

int main(void)
{
    /* Start LFCLK (internal RC) first so RTC1 can scan immediately after any
     * cold boot or SYSTEMOFF wake-up; no multi-second crystal startup wait. */
    lfclk_config();

    nrf_gzll_init(NRF_GZLL_MODE_DEVICE);

    /* Fast out-of-sync acquisition per Nordic Gazell guide:
     *   out_of_sync_timeslots = channel_table_size * host_timeslots_per_channel
     *   = 6 * 2 = 12 -> one full sweep = 6*12*900us = 64.8 ms.
     * CR2032-friendly burst: 80 attempts (~72 ms, ~1.1 sweeps) keeps the
     * high-current TX burst short so battery voltage recovers between
     * attempts; failed packets are automatically re-queued from the main
     * loop (up to MAX_TX_FAILURE_RETRIES) instead of being dropped. */
    nrf_gzll_set_max_tx_attempts(80);
    nrf_gzll_set_timeslots_per_channel(TIMESLOTS_PER_CHANNEL);
    nrf_gzll_set_timeslots_per_channel_when_device_out_of_sync(CHANNEL_TABLE_SIZE * TIMESLOTS_PER_CHANNEL);
    nrf_gzll_set_sync_lifetime(3 * CHANNEL_TABLE_SIZE * TIMESLOTS_PER_CHANNEL);
    nrf_gzll_set_channel_table(channel_table, CHANNEL_TABLE_SIZE);
    nrf_gzll_set_datarate(NRF_GZLL_DATARATE_1MBIT);
    nrf_gzll_set_timeslot_period(900);
    /* 0 dBm instead of +4 dBm: ~10 mA vs ~16 mA peak. An aged CR2032 at
     * 2.6 V open-circuit sags badly under +4 dBm TX and can drop below the
     * 16 MHz crystal / radio PLL operating margin. */
    nrf_gzll_set_tx_power(NRF_GZLL_TX_POWER_0_DBM);

    /* Only pipe 0 is used in the unified protocol. */
    nrf_gzll_set_base_address_0(0x01020304);
    nrf_gzll_set_base_address_1(0x05060708); /* unused, kept for Gazell default */

    nrf_gzll_enable();

    rtc_config();
    gpio_config();

    while (1) {
        if (tx_need_send || tx_retry_pending) {
            if (nrf_gzll_add_packet_to_tx_fifo(0, keys_latest, 2 * ROWS)) {
                tx_need_send = false;
                tx_retry_pending = false;
            } else {
                /* TX FIFO full: let Gazell drain it, then try again. */
                nrf_delay_ms(2);
            }
        }
        __SEV();
        __WFE();
        __WFE();
    }
}

/*****************************************************************************/
/** Gazell callback function definitions */
/*****************************************************************************/

void nrf_gzll_device_tx_success(uint32_t pipe, nrf_gzll_device_tx_info_t tx_info)
{
    uint32_t ack_payload_length = NRF_GZLL_CONST_MAX_PAYLOAD_LENGTH;

    if (tx_info.payload_received_in_ack) {
        nrf_gzll_fetch_packet_from_rx_fifo(pipe, ack_payload, &ack_payload_length);
    }
    tx_retry_pending = false;
    tx_failure_count = 0;
}

void nrf_gzll_device_tx_failed(uint32_t pipe, nrf_gzll_device_tx_info_t tx_info)
{
    /* Re-send the latest matrix on the next main-loop iteration so that a
     * failed first packet after battery power-on does not require the user to
     * press another key to establish sync. */
    if (tx_failure_count < MAX_TX_FAILURE_RETRIES) {
        tx_failure_count++;
        tx_retry_pending = true;
    }
}

void nrf_gzll_host_rx_data_ready(uint32_t pipe, nrf_gzll_host_rx_info_t rx_info) {}
void nrf_gzll_disabled() {}
