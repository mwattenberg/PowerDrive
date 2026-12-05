/*
 * tli49012.h - Infineon TLI49012-E0001 magnetic angle sensor (position encoder) on SPI.
 *
 * Written from the datasheet (Rev 1.00, Design/Datasheets/TLI49012-E0001.pdf, chapter 4.5.1) before the board is
 * available: NOTHING HERE HAS RUN AGAINST REAL SILICON YET.
 *
 *   - Bus: SCB0 as SPI master (P9.0 SCLK, P9.1 nCS, P9.2 MOSI, P9.3 MISO), generated in design.modus: mode 1
 *     (CPOL 0, CPHA 1), MSB first, 16 bit data frames, 5 Mbit/s (the sensor allows 10).
 *   - One transfer is 32 bit = two 16 bit words with nCS held low. MOSI: address[7:1] R/W data[15:0] CRC8, MISO:
 *     status[7:0] data[15:0] CRC8. Both CRCs are SAE J1850 (poly 0x1D, seed 0xFF, final XOR 0xFF) and are checked here.
 *     The in-frame scheme is used: the read data comes back in the same frame as the request.
 *   - Blocking, about 7 us per frame, not reentrant: use it from one context only (main loop or the slow loop).
 *
 * Register addresses, scaling and in-frame capability come from the user manual (infineon-tlx49012-usermanual-en.pdf,
 * chapter 8).
 */
#ifndef TLI49012_H
#define TLI49012_H

#include <stdbool.h>
#include <stdint.h>

/* Register addresses (7 bit, user manual chapter 8.2). All of these allow the in-frame read used here. */
#define TLI49012_REG_STAT_DEVICE 0x00u   /* same bits as the status byte of every response */
#define TLI49012_REG_ANGLE_SYNC  0x0Au   /* angle latched by the IFE pin: 14 bit in [15:2], bit 1 = more than one trigger */
#define TLI49012_REG_VEL_SYNC    0x0Bu   /* velocity latched by the IFE pin, same layout */
#define TLI49012_REG_ANGLE       0x0Cu   /* angle_pred: predicted (latency compensated) angle, 16 bit: used for commutation */
#define TLI49012_REG_VELOCITY    0x0Eu   /* angle_vel: velocity, signed 16 bit */
#define TLI49012_REG_ANGLE_LUT   0x0Fu   /* angle_reg: LUT compensated angle without the prediction */
#define TLI49012_REG_VEC_LEN     0x15u   /* vec_len3: field strength (magnet distance check) */
#define TLI49012_REG_TEMPERATURE 0x25u   /* t_lin: linearised temperature */

/* Device status byte (datasheet 4.5.1.1.6), first byte of every response */
#define TLI49012_ST_OFC     (1u << 7)   /* a frame was corrupted; stays set until cleared */
#define TLI49012_ST_LFOK    (1u << 6)   /* 0 = last MOSI frame was corrupted (inverted sense: 1 = ok) */
#define TLI49012_ST_DIAG    (1u << 5)   /* some diagnosis bit set (details in the diagnosis register) */
#define TLI49012_ST_MAG     (1u << 4)   /* magnetic field outside the min/max thresholds: magnet lost or too far */
#define TLI49012_ST_SUP     (1u << 3)   /* supply in the extended range (warning) */
#define TLI49012_ST_RST     (1u << 2)   /* the sensor reset (set after every power-up) */
#define TLI49012_ST_OT      (1u << 1)   /* over-temperature warning */
#define TLI49012_ST_CAL     (1u << 0)   /* system self-calibration active (read only) */

typedef struct
{
    uint8_t  status;            /* status byte of the last good response */
    uint32_t frames;            /* frames exchanged */
    uint32_t crc_errors;        /* responses whose CRC did not match (also how the sensor flags an invalid read) */
    uint32_t timeouts;          /* the SPI hardware did not deliver the words */
    uint32_t frame_errors;      /* good response, but OFC set or LFOK clear: the sensor saw a corrupted request */
} tli49012_stats_t;

/* Start the SPI master. Returns false if the peripheral could not be initialised. */
bool tli49012_init(void);

/* Read a 16 bit register (in-frame). clear_status is a mask of device status bits to clear in this transaction (0 = none,
 * 0xFF = all clearable ones; clearing the diagnosis bit also clears the diagnosis register). Returns false on a CRC
 * error or timeout; *data is then untouched. */
bool tli49012_read_register(uint8_t reg, uint16_t *data, uint8_t clear_status);

/* Write a 16 bit register (in-frame). The sensor returns the old value, discarded here. Same return rules. */
bool tli49012_write_register(uint8_t reg, uint16_t data);

/* Predicted angle, 0..65535 = 0..360 degrees (unsigned form of formula 3 in the manual). */
bool tli49012_read_angle(uint16_t *counts);

/* Angular velocity as signed counts and in rpm: rpm = counts * 60 * 40e6 / 2^28 = counts / 0.1118 (manual formula 4, the
 * sensor's range is +-45000 rpm). rpm may be NULL. */
bool tli49012_read_velocity(int16_t *counts, float *rpm);

/* Status byte and error counters. */
const tli49012_stats_t *tli49012_stats(void);

/* The CRC used on both directions, exposed for tests: SAE J1850 over len bytes. */
uint8_t tli49012_crc8(const uint8_t *data, unsigned len);

/*
 * Bring-up checklist (first power-up of the real board):
 *  1. Scope nCS, SCLK, MOSI, MISO: SCLK idles low, MISO driven during the frame, 32 clocks per frame, 5 MHz.
 *  2. Read the angle with the shaft turned by hand: it must run 0..65535 smoothly and wrap once per revolution; reverse
 *     the rotation direction in the sensor configuration if the sign is wrong for the motor.
 *  3. Read any register: crc_errors must stay 0. A constant 0x00 or 0xFF response means wiring or mode; a CRC error on a
 *     valid-looking response means the MISO sampling (EnableLateMisoSample) or the clock rate.
 *  4. After power-up the status shows RST: clear it once (clear_status = 0xFF) and check it stays clear.
 *  5. Not implemented: next-frame access and the extended address range (LUT programming, burst access), the IFE pin
 *     angle synchronisation (latches angle and velocity at a trigger, would tie the sample to the PWM), writing the
 *     configuration (interface select, direction, filter, hysteresis, magnet thresholds) and NVM programming.
 */

#endif /* TLI49012_H */
