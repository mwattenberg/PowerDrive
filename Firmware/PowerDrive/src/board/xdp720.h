/*
 * xdp720.h - Infineon XDP720 20 A digital eFuse (U1) on the internal I2C bus, spoken as PMBus.
 *
 * Written from the preliminary datasheet (v0.98, Design/Datasheets/XDP720.pdf) before the part was available:
 * NOTHING HERE HAS RUN AGAINST REAL SILICON YET. Bring-up checklist at the bottom of this file.
 *
 *   - Bus: SCB2 (P7.0 SCL / P7.1 SDA), shared with the EEPROM through i2c_bus. Main-loop context only.
 *   - Address: 7-bit 0x10 (ADDR pin open: PRIMARY device, PMBUS_CFG default).
 *   - Hardware pins: FAULT (P7.2, GPO0 default, active low) and PWRGD (P7.3, high = MOSFET fully on, no fault).
 *   - All values are real-world units (V, A, W, degC). The datasheet's PMBus "direct format" coefficients are applied
 *     inside. Current and power scale with the IMON resistor (RIMON) and gain, see xdp720_config_t.
 *   - Faults latch in the eFuse until CLEAR_FAULTS (xdp720_clear_faults) or an EN toggle.
 *
 * Usage: xdp720_init() once, optionally xdp720_configure(), then xdp720_poll() from the main loop; read the result
 * with xdp720_telemetry().
 */
#ifndef XDP720_H
#define XDP720_H

#include <stdbool.h>
#include <stdint.h>

#define XDP720_DEFAULT_ADDRESS   0x10u

/* STATUS_WORD (standard PMBus layout, default 0x0840 = PGOOD# and OFF) */
#define XDP720_SW_VOUT           (1u << 15)
#define XDP720_SW_IOUT           (1u << 14)
#define XDP720_SW_INPUT          (1u << 13)
#define XDP720_SW_MFR            (1u << 12)
#define XDP720_SW_PGOOD_N        (1u << 11)   /* power not good */
#define XDP720_SW_OTHER          (1u << 9)
#define XDP720_SW_OFF            (1u << 6)    /* MOSFET not delivering power */
#define XDP720_SW_VOUT_OV        (1u << 5)
#define XDP720_SW_IOUT_OC        (1u << 4)
#define XDP720_SW_VIN_UV         (1u << 3)
#define XDP720_SW_TEMP           (1u << 2)
#define XDP720_SW_CML            (1u << 1)    /* communication / memory / logic: a bad command reached the device */

typedef struct
{
    /* Input / output voltage limits (volts). Faults turn the MOSFET off, warnings only raise a status bit. */
    float vin_ov_fault_v;
    float vin_ov_warn_v;
    float vin_uv_fault_v;
    float vin_uv_warn_v;
    float vout_uv_fault_v;      /* output undervoltage fault; keep below vin_uv_fault_v (datasheet 3.12.1.3) */

    /* Current limits at the MOSFET (amps). */
    float iout_oc_warn_a;       /* warning only */
    float sys_oc_fault_a;       /* system overcurrent: compared on IMON, deglitched (SOAD_TMR, default 2 ms) */
    float local_oc_fault_a;     /* backup overcurrent, 0.55 A steps, max 69.85 A */
    float soc_fault_a;          /* severe overcurrent (fast short-circuit comparator), 2.2 A steps, max 138.6 A */
    uint8_t start_ilim;         /* START_ILIM code 0..7: 0 = 100 %, 1 = 75 %, 2 = 50 % (default), 3 = 25 %, 4 = 15 %,
                                 * 5 = 12.5 %, 6 = 9 %, 7 = 5 % of the maximum start-up current */

    /* IMON: the current monitor pin sources gain * I into RIMON. Both are needed to convert every current and power
     * value. imon_gain_high selects 18.2 uA/A (default) instead of 9.1 uA/A. */
    float rimon_kohm;
    bool  imon_gain_high;

    /* On-chip input overvoltage backup limit (primary device): 70, 75, 80 or 85 V. */
    uint8_t ovin_v;
} xdp720_config_t;

typedef struct
{
    float    vin_v;
    float    vout_v;
    float    iout_a;
    float    pin_w;
    float    temp_mosfet_c;
    float    temp_controller_c;
    uint16_t status_word;       /* XDP720_SW_* */
    uint16_t faults;            /* STATUS_FAULTS (0xE0), bit layout per datasheet 3.12.1 */
    uint16_t warnings;          /* STATUS_WARNS (0xE3), bit layout per datasheet 3.12.4 */
} xdp720_telemetry_t;

/* Proposed limits for this board (bus 24..48 V nominal, 60 V absolute maximum, DC-link current ceiling 10.42 A with
 * 20.83 A worst case). A starting point for review (requirements OQ-32), not a validated protection design. */
void xdp720_config_defaults(xdp720_config_t *cfg);

/* Start the bus and look for the device (address acknowledge). Returns false if it does not answer; every other
 * call is then a no-op returning false. */
bool xdp720_init(uint8_t address7);

/* Program the limits above (read-modify-write of the configuration registers, volatile memory only: it is lost at
 * power-down, so call it after every start). Stores cfg for the unit conversions. Returns false on a bus error.
 * Do it while the MOSFET is off or at least not carrying load; changing comparator settings on the fly is not
 * recommended by the datasheet. */
bool xdp720_configure(const xdp720_config_t *cfg);

/* Main loop. Reads one telemetry register per call, round robin, at most one every few milliseconds, so the blocking
 * time per call stays short. A full set takes a few tens of milliseconds. now_ms is a free-running millisecond clock. */
void xdp720_poll(uint32_t now_ms);

/* Latest values (each updated as its register is read). */
const xdp720_telemetry_t *xdp720_telemetry(void);

/* True if the device answered at xdp720_init() (false on a bare kit without the eFuse). */
bool xdp720_present(void);

/* Bus transactions that failed since start; a rising count with a present device means a wiring or bus problem. */
uint32_t xdp720_bus_errors(void);

/* Hardware pins (no bus traffic). */
bool xdp720_fault_pin_active(void);
bool xdp720_power_good(void);

/* Clear latched faults and warnings (PMBus CLEAR_FAULTS). The eFuse then retries per its RETRY setting. */
bool xdp720_clear_faults(void);

/* Turn the MOSFET off or on through OPERATION (in conjunction with the EN pin). */
bool xdp720_set_output(bool on);

/* Set the input undervoltage fault and warning limits (volatile). For bench bring-up from a low supply. */
bool xdp720_set_uv_limits(float fault_v, float warn_v);

/* Peak MOSFET current since the last call (the eFuse clears it on read). */
bool xdp720_read_iout_peak(float *amps);

/* Raw word access for bring-up and the PMBus commands not wrapped above. */
bool xdp720_read_word(uint8_t command, uint16_t *value);
bool xdp720_write_word(uint8_t command, uint16_t value);

/*
 * Bring-up checklist (first power-up of the real board):
 *  1. Scope SDA/SCL with the part powered: address 0x10 must be acknowledged (ADDR open; pull-ups on the board).
 *  2. xdp720_read_word(0x79) must read 0x0840 (PGOOD# and OFF) before enable, MFR_MODEL (0x9A) reads "XDP720".
 *  3. Confirm RIMON on the schematic and put it in xdp720_config_t.rimon_kohm, otherwise current and power are wrong
 *     (voltage and temperature are independent of it). Compare READ_IOUT with a bench meter at a known load.
 *  4. Not implemented, wait for the real part: PEC (CRC-8) on transfers, READ_EIN energy (block read), peak/valley of
 *     the other quantities, SMBALERT/ARA handling, GPO and fault enable/mask configuration, timers (SOA_TMR,
 *     RETRY, UV throttle), the secondary (parallel device) limits, and OTP programming (WRITE_OTP burns the
 *     configuration permanently, so it stays manual).
 *  5. The configuration register bit positions used here come from the electrical-characteristics table of the
 *     preliminary datasheet (I_SNS_CFG1[6:0] local OC, [14:7] system OC; I_SNS_CFG2[2:0] start-up, [8:3] SOC;
 *     V_SNS_CFG[5:4] OVIN; TELEMETRY_AVG[10] IMON gain). Read each back after configuring and check it.
 */

#endif /* XDP720_H */
