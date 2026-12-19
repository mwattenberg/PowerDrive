/*
 * bringup.h - board peripherals as PowerBench scalars: position sensor (TLI49012) and input eFuse (XDP720).
 *
 * PowerBench / J-Link can only read and write plain scalar globals, so the readings of both devices are mirrored here
 * (like the drive's jl_* variables, see drive.h). bringup_poll() runs from the main loop: it reads the sensor about once per
 * millisecond (angle every other slot), cycles the slower registers, runs xdp720_poll() and refreshes the mirrors.
 *
 * Commissioning with PowerBench (watch together with jl_i_w1 / jl_i_w2 / jl_vbus_v from drive.h):
 *   1. jl_efuse_present, jl_efuse_vin_v ~ supply, jl_efuse_pgood = 1, jl_efuse_faults = 0, jl_efuse_bus_errors = 0.
 *   2. jl_enc_ok = 1, jl_enc_crc_errors not rising; jl_enc_mag_ok = 1 (magnet present); clear a power-up RST with
 *      jl_enc_clear_status = 1.
 *   3. Open loop: jl_mode = 3, jl_ol_mod small, jl_ol_freq_hz = 0, jl_ol_offset_turns sweeps the field angle: at zero
 *      frequency jl_i_w1 / jl_i_w2 are DC (check sign and R), the rotor aligns, jl_enc_angle_deg follows it.
 *   4. Raise jl_ol_freq_hz slowly: jl_enc_rpm must equal 60 * f / pole pairs, jl_enc_theta_e_turns must track
 *      jl_cmd_theta_e_turns at a constant lag that grows with load; the difference is the commutation offset.
 */
#ifndef BRINGUP_H
#define BRINGUP_H

#include <stdint.h>

/* ---- position sensor ---- */
extern volatile float    jl_enc_angle_deg;        /* mechanical angle 0..360 */
extern volatile float    jl_enc_rpm;              /* mechanical speed, signed */
extern volatile float    jl_enc_theta_e_turns;    /* electrical angle 0..1 = frac(angle turns * pole pairs), raw, no offset */
extern volatile float    jl_cmd_theta_e_turns;    /* commanded electrical angle 0..1, to compare with the line above */
extern volatile uint32_t jl_enc_angle_counts;     /* raw 16 bit angle */
extern volatile uint32_t jl_enc_status;           /* device status byte, TLI49012_ST_* */
extern volatile uint32_t jl_enc_ok;               /* 1 while the last frames were good */
extern volatile uint32_t jl_enc_mag_ok;           /* 1 = field strength inside the thresholds */
extern volatile uint32_t jl_enc_vec_len;          /* raw field strength */
extern volatile float    jl_enc_temp_raw;         /* raw temperature register (scaling not applied) */
extern volatile uint32_t jl_enc_frames, jl_enc_crc_errors, jl_enc_timeouts, jl_enc_frame_errors;
extern volatile uint32_t jl_enc_clear_status;     /* command: write 1, the main loop clears the sensor status and resets it to 0 */

/* ---- input eFuse ---- */
extern volatile uint32_t jl_efuse_present;        /* 1 if the XDP720 answered at start-up */
extern volatile uint32_t jl_efuse_pgood;          /* PWRGD pin */
extern volatile uint32_t jl_efuse_fault_pin;      /* FAULT pin, 1 = asserted */
extern volatile float    jl_efuse_vin_v, jl_efuse_vout_v, jl_efuse_iout_a, jl_efuse_pin_w;
extern volatile float    jl_efuse_temp_mosfet_c, jl_efuse_temp_ctrl_c;
extern volatile uint32_t jl_efuse_status_word, jl_efuse_warnings;
extern volatile uint32_t jl_efuse_bus_errors;
extern volatile uint32_t jl_efuse_clear_faults;   /* command: write 1 to send CLEAR_FAULTS, reset to 0 by the main loop */
extern volatile uint32_t jl_adc_raw[16];          /* raw SAR results per channel */
extern volatile float    jl_efuse_uv_fault_v;     /* bench: set > 0 to program that UV fault limit (warn = 0), then OFF/ON + CLEAR_FAULTS */
extern volatile uint32_t jl_efuse_uv_result;      /* 0 idle, 1 applied, 2 bus error */
/* jl_efuse_faults (STATUS_FAULTS) is defined with the drive mirrors in drive.h */

/* ---- EEPROM self-test (see bringup.c) ---- */
extern volatile uint32_t jl_eeprom_run_test;     /* command: write 1 to run, reset to 0 by the main loop */
extern volatile uint32_t jl_eeprom_test;         /* 0 idle, 1 pass, 2 no ACK, 3 write failed, 4 read failed, 5 mismatch, 6 aliasing */
extern volatile uint32_t jl_eeprom_mismatch_index, jl_eeprom_test_count;

void bringup_poll(uint32_t now_ms);

#endif /* BRINGUP_H */
