/*
 * bringup.c - see bringup.h
 */
#include "bringup.h"

#include "eeprom.h"
#include "cy_pdl.h"
#include "tli49012.h"
#include "xdp720.h"
#include "../drive/drive.h"

#define ENC_INTERVAL_MS   1u
#define ENC_FAIL_LIMIT    5u        /* consecutive failed frames before jl_enc_ok drops */

volatile float    jl_enc_angle_deg, jl_enc_rpm, jl_enc_theta_e_turns, jl_cmd_theta_e_turns, jl_enc_temp_raw;
volatile uint32_t jl_enc_angle_counts, jl_enc_status, jl_enc_ok, jl_enc_mag_ok, jl_enc_vec_len;
volatile uint32_t jl_enc_frames, jl_enc_crc_errors, jl_enc_timeouts, jl_enc_frame_errors, jl_enc_clear_status;

volatile uint32_t jl_efuse_present, jl_efuse_pgood, jl_efuse_fault_pin;
volatile float    jl_efuse_vin_v, jl_efuse_vout_v, jl_efuse_iout_a, jl_efuse_pin_w, jl_efuse_temp_mosfet_c, jl_efuse_temp_ctrl_c;
volatile uint32_t jl_adc_raw[16];     /* raw HPPASS SAR results, channel 0..15 */
volatile float    jl_efuse_uv_fault_v;
volatile uint32_t jl_efuse_uv_result;
volatile uint32_t jl_efuse_status_word, jl_efuse_warnings, jl_efuse_bus_errors, jl_efuse_clear_faults;

/* EEPROM self-test (write 1 to jl_eeprom_run_test): 70 bytes across two page boundaries at 0x1F00 (unused by nvm.c),
 * read back and compared, plus a check that the 8 bit alias of that address (0x0000) did not change.
 * jl_eeprom_test: 0 idle, 1 pass, 2 no ACK, 3 write failed, 4 read failed, 5 mismatch, 6 address aliasing. */
volatile uint32_t jl_eeprom_run_test, jl_eeprom_test, jl_eeprom_mismatch_index, jl_eeprom_test_count, jl_eeprom_rx_first, jl_eeprom_tx_first;

#define EE_TEST_ADDR  0x1F00u
#define EE_TEST_LEN   70u

static void eeprom_selftest(void)
{
    uint8_t tx[EE_TEST_LEN], rx[EE_TEST_LEN], alias_before[8], alias_after[8];
    ++jl_eeprom_test_count;
    if (!eeprom_present()) { jl_eeprom_test = 2u; return; }
    if (!eeprom_read(0x0000u, alias_before, sizeof alias_before)) { jl_eeprom_test = 4u; return; }
    for (unsigned i = 0; i < EE_TEST_LEN; i++) { tx[i] = (uint8_t)(0xA5u ^ (i * 7u) ^ (uint8_t)jl_eeprom_test_count); }
    if (!eeprom_write(EE_TEST_ADDR, tx, sizeof tx)) { jl_eeprom_test = 3u; return; }
    if (!eeprom_read(EE_TEST_ADDR, rx, sizeof rx)) { jl_eeprom_test = 4u; return; }
    jl_eeprom_rx_first = (uint32_t)rx[0] | ((uint32_t)rx[1] << 8) | ((uint32_t)rx[2] << 16) | ((uint32_t)rx[3] << 24);
    jl_eeprom_tx_first = (uint32_t)tx[0] | ((uint32_t)tx[1] << 8) | ((uint32_t)tx[2] << 16) | ((uint32_t)tx[3] << 24);
    for (unsigned i = 0; i < EE_TEST_LEN; i++)
    {
        if (rx[i] != tx[i]) { jl_eeprom_mismatch_index = i; jl_eeprom_test = 5u; return; }
    }
    if (!eeprom_read(0x0000u, alias_after, sizeof alias_after)) { jl_eeprom_test = 4u; return; }
    for (unsigned i = 0; i < sizeof alias_after; i++)
    {
        if (alias_after[i] != alias_before[i]) { jl_eeprom_test = 6u; return; }
    }
    jl_eeprom_test = 1u;
}

static uint32_t s_last_enc_ms;
static unsigned s_slot;
static unsigned s_fail;

static void enc_poll(void)
{
    bool ok = true;

    if (jl_enc_clear_status != 0u)
    {
        uint16_t dummy;
        ok = tli49012_read_register(TLI49012_REG_STAT_DEVICE, &dummy, 0xFFu);
        jl_enc_clear_status = 0u;
    }
    else if ((s_slot & 1u) == 0u)
    {
        uint16_t counts;
        ok = tli49012_read_angle(&counts);
        if (ok)
        {
            jl_enc_angle_counts = counts;
            jl_enc_angle_deg = (float)counts * (360.0f / 65536.0f);
            const uint32_t turns_e = (uint32_t)((float)counts * g_drive_params.pole_pairs);    /* counts * pole pairs mod 65536 */
            jl_enc_theta_e_turns = (float)(turns_e & 0xFFFFu) * (1.0f / 65536.0f);
        }
    }
    else
    {
        uint16_t raw;
        switch ((s_slot >> 1) & 3u)
        {
        case 0:
        {
            int16_t counts;
            float rpm;
            ok = tli49012_read_velocity(&counts, &rpm);
            if (ok) { jl_enc_rpm = rpm; }
            break;
        }
        case 1:
            ok = tli49012_read_register(TLI49012_REG_VEC_LEN, &raw, 0u);
            if (ok) { jl_enc_vec_len = raw; }
            break;
        case 2:
            ok = tli49012_read_register(TLI49012_REG_TEMPERATURE, &raw, 0u);
            if (ok) { jl_enc_temp_raw = (float)(int16_t)raw; }
            break;
        default:
            ok = tli49012_read_register(TLI49012_REG_STAT_DEVICE, &raw, 0u);
            break;
        }
    }
    ++s_slot;

    s_fail = ok ? 0u : s_fail + 1u;
    jl_enc_ok = (s_fail < ENC_FAIL_LIMIT) ? 1u : 0u;

    const tli49012_stats_t *st = tli49012_stats();
    jl_enc_status = st->status;
    jl_enc_mag_ok = ((st->status & TLI49012_ST_MAG) == 0u) ? 1u : 0u;
    jl_enc_frames = st->frames;
    jl_enc_crc_errors = st->crc_errors;
    jl_enc_timeouts = st->timeouts;
    jl_enc_frame_errors = st->frame_errors;
}

void bringup_poll(uint32_t now_ms)
{
    if (jl_eeprom_run_test != 0u)
    {
        jl_eeprom_run_test = 0u;
        eeprom_selftest();
    }
    if ((uint32_t)(now_ms - s_last_enc_ms) >= ENC_INTERVAL_MS)
    {
        s_last_enc_ms = now_ms;
        enc_poll();
    }

    xdp720_poll(now_ms);
    if (jl_efuse_clear_faults != 0u)
    {
        (void)xdp720_clear_faults();
        jl_efuse_clear_faults = 0u;
    }

    for (uint32_t c = 0u; c < 16u; c++)
    {
        jl_adc_raw[c] = (uint32_t)Cy_HPPASS_SAR_Result_ChannelRead((uint8_t)c);
    }

    if (jl_efuse_uv_fault_v > 0.0f)
    {
        const bool ok = xdp720_set_uv_limits(jl_efuse_uv_fault_v, 0.0f)
                     && xdp720_clear_faults()
                     && xdp720_set_output(false)
                     && xdp720_set_output(true);
        jl_efuse_uv_result = ok ? 1u : 2u;
        jl_efuse_uv_fault_v = 0.0f;
    }

    const xdp720_telemetry_t *t = xdp720_telemetry();
    jl_efuse_present = xdp720_present() ? 1u : 0u;
    jl_efuse_pgood = xdp720_power_good() ? 1u : 0u;
    jl_efuse_fault_pin = xdp720_fault_pin_active() ? 1u : 0u;
    jl_efuse_vin_v = t->vin_v;
    jl_efuse_vout_v = t->vout_v;
    jl_efuse_iout_a = t->iout_a;
    jl_efuse_pin_w = t->pin_w;
    jl_efuse_temp_mosfet_c = t->temp_mosfet_c;
    jl_efuse_temp_ctrl_c = t->temp_controller_c;
    jl_efuse_status_word = t->status_word;
    jl_efuse_warnings = t->warnings;
    jl_efuse_bus_errors = xdp720_bus_errors();
    jl_cmd_theta_e_turns = drive_phase_turns();
}
