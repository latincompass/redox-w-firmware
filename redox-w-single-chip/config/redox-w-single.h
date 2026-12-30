#ifndef __REDOX_W_FIRMWARE_CONFIG_REDOX_W_SINGLE_H__
#define __REDOX_W_FIRMWARE_CONFIG_REDOX_W_SINGLE_H__

/*
 * Redox-W single-chip matrix configuration
 * ----------------------------------------
 * One Core51822B / YJ-14015 (nRF51822-compatible) module is mounted on the
 * LEFT half PCB (U_LEFT1) and scans the complete 5 x 14 (70-key) matrix.
 *
 * The RIGHT half PCB is passive: no MCU, no battery, no radio. Twelve wires
 * run between the two halves:
 *   - 5 shared row lines  (row0..row4, left and right same row tied together)
 *   - 7 remote column lines (col7..col13, driven from the left MCU's spare GPIO)
 * The left half's own 7 columns (col0..col6) stay local on the left PCB.
 *
 * The two halves are mirrored on the PCB, so each half keeps its original scan
 * direction (left: col6 -> col0, right: col0 -> col6), producing two 5-byte
 * payloads (7 bits per row) bit-for-bit identical to the dual-chip firmware:
 *   left half  -> Gazell pipe 0 (QMK matrix[2*r])
 *   right half -> Gazell pipe 1 (QMK matrix[2*r + 1])
 * The existing receiver and QMK redox/wireless firmware need NO changes.
 *
 * Hardware notes (verified against redox_rev1.sch/.net and the author's
 * Hackaday build log): the board has ONLY 35 switches, 35 1N4148 diodes,
 * 2 CR2032 holders, 2 power switches, 2 YJ-14015 footprints and 1 SWD header.
 * All diodes have K (pin 1) on row, A (pin 2) on switch/col, so the right half
 * is a purely passive matrix when its MCU is omitted -- no power, no polarity
 * change needed. The left MCU's SWD header (GND/SWDIO/SWCLK/VCC) is the only
 * programming connector needed.
 *
 * Inter-half wiring (12 signal lines; right half is passive, no MCU/power):
 *   Signal        Left MCU (U_LEFT1)          Right PCB (U_RIGHT1 footprint)
 *   row0          pad35 / P0.19 (R01)         pad2  (right row0 net)
 *   row1          pad34 / P0.18 (R02)         pad3  (right row1 net)
 *   row2          pad33 / P0.17 (R03)         pad4  (right row2 net)
 *   row3          pad28 / P0.14 (R04)         pad9  (right row3 net)
 *   row4          pad27 / P0.13 (R05)         pad10 (right row4 net)
 *   right col0    pad2  / P0.21 (C08)         pad13 (right col0 net)
 *   right col1    pad3  / P0.22 (C09)         pad14 (right col1 net)
 *   right col2    pad4  / P0.23 (C10)         pad16 (right col2 net)
 *   right col3    pad5  / P0.24 (C11)         pad17 (right col3 net)
 *   right col4    pad6  / P0.25 (C12)         pad18 (right col4 net)
 *   right col5    pad9  / P0.28 (C13)         pad19 (right col5 net)
 *   right col6    pad10 / P0.29 (C14)         pad20 (right col6 net)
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

/* Local columns of the left half (unchanged from original COMPILE_LEFT) */
#define C01 3     /* P0.03, pad17, col0 */
#define C02 4     /* P0.04, pad18, col1 */
#define C03 5     /* P0.05, pad19, col2 */
#define C04 6     /* P0.06, pad20, col3 */
#define C05 7     /* P0.07, pad21, col4 */
#define C06 9     /* P0.09, pad23, col5 */
#define C07 10    /* P0.10, pad24, col6 */

/* Remote columns of the right half, using previously idle GPIO on the left MCU */
#define C08 21    /* P0.21, pad2,  col7  (right col0) */
#define C09 22    /* P0.22, pad3,  col8  (right col1) */
#define C10 23    /* P0.23, pad4,  col9  (right col2) */
#define C11 24    /* P0.24, pad5,  col10 (right col3) */
#define C12 25    /* P0.25, pad6,  col11 (right col4) */
#define C13 28    /* P0.28, pad9,  col12 (right col5) */
#define C14 29    /* P0.29, pad10, col13 (right col6) */

/* Shared rows: left rowN and right rowN are wired together */
#define R01 19    /* P0.19, pad35, row0 */
#define R02 18    /* P0.18, pad34, row1 */
#define R03 17    /* P0.17, pad33, row2 */
#define R04 14    /* P0.14, pad28, row3 */
#define R05 13    /* P0.13, pad27, row4 */

#define COLUMNS 14
#define HALF_COLUMNS 7
#define ROWS 5

/* Low frequency clock source to be used by the SoftDevice */
#define NRF_CLOCK_LFCLKSRC      {.source        = NRF_CLOCK_LF_SRC_XTAL,            \
                                 .rc_ctiv       = 0,                                \
                                 .rc_temp_ctiv  = 0,                                \
                                 .xtal_accuracy = NRF_CLOCK_LF_XTAL_ACCURACY_20_PPM}

#endif /* __REDOX_W_FIRMWARE_CONFIG_REDOX_W_SINGLE_H__ */
