/*
 * Redox-W single-chip keyboard transmitter
 *
 * Scans the full 5 x 14 (70-key) matrix of the unified keyboard with a single
 * Core51822B / YJ-14015 (nRF51822) module: 5 shared rows + 14 columns,
 * all wired directly to the one MCU (no second chip, no inter-half links).
 *
 * To stay 100% compatible with the unmodified receiver and QMK redox/wireless:
 *   - pipe 0 sends the 5 row bytes of columns 0..6  (7 bits per row)
 *   - pipe 1 sends the 5 row bytes of columns 7..13 (7 bits per row)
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

/* Union of the original left {4, 42, 77} and right {25, 63, 33} tables,
 * identical to the receiver's channel table. */
static uint8_t channel_table[6] = {4, 25, 42, 63, 77, 33};

/* Physical column index 0..6 in each 7-column key block (inner -> outer on
 * the left block, outer -> inner on the right block, matching the original
 * left/right Gazell payload bit order):
 *   LEFT_LOCAL_COL[0]   = P0.10 (pad24, left block col0)
 *   LEFT_LOCAL_COL[6]   = P0.03 (pad17, left block col6)
 *   RIGHT_REMOTE_COL[0] = C08   (right block col0)
 *   RIGHT_REMOTE_COL[6] = C14   (right block col6)
 */
static const uint32_t LEFT_LOCAL_COL[HALF_COLUMNS] = {
    C07, C06, C05, C04, C03, C02, C01
};
static const uint32_t RIGHT_REMOTE_COL[HALF_COLUMNS] = {
    C08, C09, C10, C11, C12, C13, C14
};

/* Shared rows: left row0..row4 == right row0..row4 */
static const uint32_t ROW_PINS[ROWS] = { R01, R02, R03, R04, R05 };

static void gpio_config(void)
{
    for (uint8_t r = 0; r < ROWS; ++r) {
        nrf_gpio_cfg_sense_input(ROW_PINS[r], NRF_GPIO_PIN_PULLDOWN, NRF_GPIO_PIN_SENSE_HIGH);
    }

    for (uint8_t c = 0; c < HALF_COLUMNS; ++c) {
        nrf_gpio_cfg_output(LEFT_LOCAL_COL[c]);
        nrf_gpio_pin_clear(LEFT_LOCAL_COL[c]);
        nrf_gpio_cfg_output(RIGHT_REMOTE_COL[c]);
        nrf_gpio_pin_clear(RIGHT_REMOTE_COL[c]);
    }
}

/* Scan the two halves separately into 5 x 7-bit row bytes.
 * The two halves are mirrored: original COMPILE_LEFT scanned C01..C07 =
 * PCB col6 -> col0, while COMPILE_RIGHT scanned C01..C07 = PCB col0 -> col6.
 * Since each shift puts the most recently scanned column in bit0, we keep the
 * exact same scan direction for each half so the payload is bit-for-bit
 * identical to the original two-chip firmware:
 *   left  payload: bit0 = left PCB col0  (outer), bit6 = left PCB col6  (inner)
 *   right payload: bit0 = right PCB col6 (inner), bit6 = right PCB col0 (outer)
 */
static void read_keys(uint8_t *left_stat, uint8_t *right_stat)
{
    for (uint8_t r = 0; r < ROWS; ++r) {
        left_stat[r] = 0;
        right_stat[r] = 0;
    }

    for (int8_t i = HALF_COLUMNS - 1; i >= 0; --i) {
        /* Force one cycle gap between driving the column and sampling IN.
         * NRF_GPIO->OUTSET and NRF_GPIO->IN are volatile. */
        nrf_gpio_pin_set(LEFT_LOCAL_COL[i]);
        asm volatile("nop");
        uint32_t input = NRF_GPIO->IN;
        for (uint8_t r = 0; r < ROWS; ++r) {
            left_stat[r] = (uint8_t)((left_stat[r] << 1) | ((input >> ROW_PINS[r]) & 1));
        }
        nrf_gpio_pin_clear(LEFT_LOCAL_COL[i]);
    }

    for (uint8_t i = 0; i < HALF_COLUMNS; ++i) {
        nrf_gpio_pin_set(RIGHT_REMOTE_COL[i]);
        asm volatile("nop");
        uint32_t input = NRF_GPIO->IN;
        for (uint8_t r = 0; r < ROWS; ++r) {
            right_stat[r] = (uint8_t)((right_stat[r] << 1) | ((input >> ROW_PINS[r]) & 1));
        }
        nrf_gpio_pin_clear(RIGHT_REMOTE_COL[i]);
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
            for (uint8_t c = 0; c < HALF_COLUMNS; ++c) {
                nrf_gpio_pin_set(LEFT_LOCAL_COL[c]);
                nrf_gpio_pin_set(RIGHT_REMOTE_COL[c]);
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
            /* Receiver stores pipe 0 at matrix[2*r] and pipe 1 at matrix[2*r+1]. */
            nrf_gzll_add_packet_to_tx_fifo(0, &keys_snapshot[0], ROWS);
            nrf_gzll_add_packet_to_tx_fifo(1, &keys_snapshot[ROWS], ROWS);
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

    read_keys(&keys_buffer[0], &keys_buffer[ROWS]);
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
    nrf_gzll_init(NRF_GZLL_MODE_DEVICE);

    nrf_gzll_set_max_tx_attempts(100);
    nrf_gzll_set_timeslots_per_channel(4);
    nrf_gzll_set_channel_table(channel_table, 6);
    nrf_gzll_set_datarate(NRF_GZLL_DATARATE_1MBIT);
    nrf_gzll_set_timeslot_period(900);

    nrf_gzll_set_base_address_0(0x01020304);
    nrf_gzll_set_base_address_1(0x05060708);

    nrf_gzll_enable();

    lfclk_config();
    rtc_config();
    gpio_config();

    while (1) {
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
}

void nrf_gzll_device_tx_failed(uint32_t pipe, nrf_gzll_device_tx_info_t tx_info) {}

void nrf_gzll_host_rx_data_ready(uint32_t pipe, nrf_gzll_host_rx_info_t rx_info) {}
void nrf_gzll_disabled() {}
