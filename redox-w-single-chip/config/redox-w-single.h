#ifndef __REDOX_W_FIRMWARE_CONFIG_REDOX_W_SINGLE_H__
#define __REDOX_W_FIRMWARE_CONFIG_REDOX_W_SINGLE_H__

/*
 * Redox-W single-chip unified keyboard matrix configuration
 * --------------------------------------------------------
 * One Core51822B / YJ-14015 (nRF51822-compatible) module scans the complete
 * 5 x 14 (70-key) matrix of the one-piece keyboard directly via 19 GPIOs:
 *   - 5 rows,    R01..R05  -> QMK row0..row4 (top row -> bottom row)
 *   - 14 columns C01..C14  -> QMK col0..col13 (leftmost column -> rightmost)
 * No second MCU, no board-to-board wiring, no external pulldowns required.
 *
 * One 10-byte payload (5 rows x 2 bytes = 14 bits per row) is sent on a single
 * Gazell pipe 0; the Dongle receiver copies it straight into its 10-byte UART
 * matrix buffer, so the Pro Micro / QMK redox/wireless firmware needs NO changes.
 * See pinout_map.svg for the pad/row/column drawing.
 *
 * Hardware notes (verified against redox_rev1.sch/.net and the author's
 * Hackaday build log): the board has ONLY switches, 1N4148 diodes, a CR2032
 * holder, a power switch, one YJ-14015 footprint and one SWD header.
 * All diodes have K (pin 1) on row, A (pin 2) on switch/col; columns drive
 * high and rows are pulldown + sense-high inputs. The SWD header
 * (GND/SWDIO/SWCLK/VCC) is the only programming connector needed.
 *
 * Pin assignment (YJ-14015 pad -> nRF51822 P0.x -> matrix signal):
 *   row0 pad35 / P0.19 (R01)   col0  pad24 / P0.10 (C01)   col7  pad2  / P0.21 (C08)
 *   row1 pad34 / P0.18 (R02)   col1  pad23 / P0.09 (C02)   col8  pad3  / P0.22 (C09)
 *   row2 pad33 / P0.17 (R03)   col2  pad21 / P0.07 (C03)   col9  pad4  / P0.23 (C10)
 *   row3 pad28 / P0.14 (R04)   col3  pad20 / P0.06 (C04)   col10 pad5  / P0.24 (C11)
 *   row4 pad27 / P0.13 (R05)   col4  pad19 / P0.05 (C05)   col11 pad6  / P0.25 (C12)
 *                              col5  pad18 / P0.04 (C06)   col12 pad9  / P0.28 (C13)
 *                              col6  pad17 / P0.03 (C07)   col13 pad10 / P0.29 (C14)
 *   VCC pad12, GND pad1/pad11, SWDIO pad31, SWCLK pad32.
 *
 * Core51822B / YJ-14015 pad -> nRF51822 P0.x map (from redox_rev1.sch / .net):
 *   pad 1,11 = GND           pad 12 = VCC        pad 31 = SWDIO
 *   pad 2=P0.21  3=P0.22  4=P0.23  5=P0.24  6=P0.25  7=NC  8=NC
 *   pad 9=P0.28 10=P0.29 13=P0.30 14=P0.00 15=P0.01 16=P0.02
 *   pad17=P0.03 18=P0.04 19=P0.05 20=P0.06 21=P0.07 22=P0.08
 *   pad23=P0.09 24=P0.10 25=P0.11 26=P0.12 27=P0.13 28=P0.14
 *   pad29=P0.15 30=P0.16 32=SWCLK 33=P0.17 34=P0.18 35=P0.19
 *   pad36=P0.20
 */

/* Columns C01..C14 = QMK col0..col13, numbered left to right across the keyboard */
#define C01 10    /* P0.10, pad24, col0  (leftmost column)   */
#define C02 9     /* P0.09, pad23, col1                      */
#define C03 7     /* P0.07, pad21, col2                      */
#define C04 6     /* P0.06, pad20, col3                      */
#define C05 5     /* P0.05, pad19, col4                      */
#define C06 4     /* P0.04, pad18, col5                      */
#define C07 3     /* P0.03, pad17, col6                      */
#define C08 21    /* P0.21, pad2,  col7                      */
#define C09 22    /* P0.22, pad3,  col8                      */
#define C10 23    /* P0.23, pad4,  col9                      */
#define C11 24    /* P0.24, pad5,  col10                     */
#define C12 25    /* P0.25, pad6,  col11                     */
#define C13 28    /* P0.28, pad9,  col12                     */
#define C14 29    /* P0.29, pad10, col13 (rightmost column)  */

/* Rows R01..R05 = QMK row0..row4, numbered top to bottom */
#define R01 19    /* P0.19, pad35, row0 (top row)    */
#define R02 18    /* P0.18, pad34, row1              */
#define R03 17    /* P0.17, pad33, row2              */
#define R04 14    /* P0.14, pad28, row3              */
#define R05 13    /* P0.13, pad27, row4 (bottom row) */

#define COLUMNS 14
#define ROWS 5

/* Low frequency clock source for RTC1 key scan.
 * Use the internal 32 kHz RC oscillator: it starts in <1 ms on every cold boot
 * and SYSTEMOFF wake, avoiding the multi-second blocking wait for an external
 * 32.768 kHz crystal. Gazell's flywheel timer uses the 16 MHz HF crystal, so the
 * LF source only drives the 1 ms debounce tick and the 0.5 s inactivity timer,
 * where RC accuracy is more than sufficient. */
#define NRF_CLOCK_LFCLKSRC      {.source        = NRF_CLOCK_LF_SRC_RC,              \
                                 .rc_ctiv       = 16,                               \
                                 .rc_temp_ctiv  = 2,                                \
                                 .xtal_accuracy = NRF_CLOCK_LF_XTAL_ACCURACY_20_PPM}

#endif /* __REDOX_W_FIRMWARE_CONFIG_REDOX_W_SINGLE_H__ */
