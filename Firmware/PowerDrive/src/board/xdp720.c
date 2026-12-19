/*
 * xdp720.c - see xdp720.h
 */
#include "xdp720.h"

#include "cy_pdl.h"
#include "cybsp.h"

#include "i2c_bus.h"

/* PMBus commands used (datasheet Table 15) */
#define CMD_OPERATION            0x01u
#define CMD_CLEAR_FAULTS         0x03u
#define CMD_IOUT_OC_WARN_LIMIT   0x4Au
#define CMD_VIN_OV_FAULT_LIMIT   0x55u
#define CMD_VIN_OV_WARN_LIMIT    0x57u
#define CMD_VIN_UV_WARN_LIMIT    0x58u
#define CMD_VIN_UV_FAULT_LIMIT   0x59u
#define CMD_VOUT_UV_FAULT_LIMIT  0x44u       /* power-up default 0x05D1 = about 32 V: trips OUV on any lower bus */
#define CMD_STATUS_WORD          0x79u
#define CMD_READ_VIN             0x88u
#define CMD_READ_VOUT            0x8Bu
#define CMD_READ_IOUT            0x8Cu
#define CMD_READ_TEMPERATURE_1   0x8Du
#define CMD_READ_TEMPERATURE_2   0x8Eu
#define CMD_READ_PIN             0x97u
#define CMD_V_SNS_CFG            0xD4u
#define CMD_I_SNS_CFG_1          0xD5u
#define CMD_I_SNS_CFG_2          0xD6u
#define CMD_STATUS_FAULTS        0xE0u
#define CMD_STATUS_WARNS         0xE3u
#define CMD_TELEMETRY_AVG        0xE8u
#define CMD_READ_IOUT_PEAK       0xF0u

#define OPERATION_ON             0x80u       /* default; 0x00 = off (immediate) */

/* PMBus direct format: Y = (m*X + b) * 10^R  (datasheet Table 14). Currents and power are in "X" units that include the
 * IMON network: X = I[A] * gain[uA/A] * RIMON[kohm]  and  X = P[W] * gain * RIMON * 1e-3. */
#define V_M     4653.0f      /* R = -2 */
#define I_M     24668.0f     /* R = -4 */
#define P_M     4486.0f      /* R = -1 */
#define T1_M    54.0f        /* MOSFET temperature, R = -1 */
#define T1_B    22521.0f
#define T2_M    23.0f        /* controller temperature, R = -1 */
#define T2_B    6225.0f

#define POLL_INTERVAL_MS   5u

static uint8_t s_address = XDP720_DEFAULT_ADDRESS;
static bool s_present;
static xdp720_config_t s_cfg;
static xdp720_telemetry_t s_tel;
static uint32_t s_bus_errors;
static uint32_t s_last_poll_ms;
static unsigned s_next;

/* ---- bus ---- */

bool xdp720_read_word(uint8_t command, uint16_t *value)
{
    uint8_t rx[2];
    if (!s_present || !i2c_bus_transfer(s_address, &command, 1u, rx, sizeof rx))
    {
        if (s_present) { ++s_bus_errors; }
        return false;
    }
    *value = (uint16_t)(rx[0] | (rx[1] << 8));          /* PMBus words are little endian */
    return true;
}

bool xdp720_write_word(uint8_t command, uint16_t value)
{
    const uint8_t tx[3] = { command, (uint8_t)(value & 0xFFu), (uint8_t)(value >> 8) };
    if (!s_present || !i2c_bus_transfer(s_address, tx, sizeof tx, NULL, 0u))
    {
        if (s_present) { ++s_bus_errors; }
        return false;
    }
    return true;
}

static bool send_byte(uint8_t command)
{
    if (!s_present || !i2c_bus_transfer(s_address, &command, 1u, NULL, 0u))
    {
        if (s_present) { ++s_bus_errors; }
        return false;
    }
    return true;
}

/* replace the bits of mask in a configuration register */
static bool update_field(uint8_t command, uint16_t mask, uint16_t value)
{
    uint16_t reg;
    return xdp720_read_word(command, &reg) && xdp720_write_word(command, (uint16_t)((reg & ~mask) | (value & mask)));
}

/* ---- conversions ---- */

static float imon_gain(void)
{
    return s_cfg.imon_gain_high ? 18.2f : 9.1f;         /* uA/A */
}

static uint16_t code(float x, uint16_t lo, uint16_t hi)
{
    if (x < (float)lo) { return lo; }
    if (x > (float)hi) { return hi; }
    return (uint16_t)(x + 0.5f);
}

static uint16_t volts_to_code(float v)
{
    return code(V_M * v * 0.01f, 0u, 0xFFFu);
}

static uint16_t amps_to_code(float a)
{
    return code(I_M * a * imon_gain() * s_cfg.rimon_kohm * 1.0e-4f, 0u, 0xFFFu);
}

static float code_to_volts(uint16_t y)
{
    return (float)y * 100.0f / V_M;
}

static float code_to_amps(uint16_t y)
{
    return (float)y * 1.0e4f / (I_M * imon_gain() * s_cfg.rimon_kohm);
}

static float code_to_watts(uint16_t y)
{
    return (float)y * 10.0f / (P_M * imon_gain() * s_cfg.rimon_kohm * 1.0e-3f);
}

/* ---- API ---- */

void xdp720_config_defaults(xdp720_config_t *cfg)
{
    cfg->vin_ov_fault_v   = 58.0f;     /* below the 60 V absolute maximum (D-03) */
    cfg->vin_ov_warn_v    = 54.0f;
    cfg->vin_uv_fault_v   = 20.0f;     /* below the 24 V minimum bus (A-04) with margin for sag */
    cfg->vin_uv_warn_v    = 22.0f;
    cfg->vout_uv_fault_v  = 18.0f;     /* below the input UV limit, as the datasheet recommends (OUV vs UV latch-off) */
    cfg->iout_oc_warn_a   = 15.0f;     /* ceiling is 10.42 A, 20.83 A worst case (D-30) */
    cfg->sys_oc_fault_a   = 25.0f;
    cfg->local_oc_fault_a = 30.0f;
    cfg->soc_fault_a      = 44.0f;
    cfg->start_ilim       = 2u;        /* 50 %, the power-up default */
    cfg->rimon_kohm       = 2.0f;      /* datasheet example value: CONFIRM against the schematic */
    cfg->imon_gain_high   = true;
    cfg->ovin_v           = 70u;
}

bool xdp720_init(uint8_t address7)
{
    xdp720_config_defaults(&s_cfg);
    s_address = address7;
    s_present = i2c_bus_init() && i2c_bus_transfer(s_address, NULL, 0u, NULL, 0u);
    return s_present;
}

bool xdp720_configure(const xdp720_config_t *cfg)
{
    s_cfg = *cfg;

    const float imon_v_per_a = imon_gain() * cfg->rimon_kohm * 1.0e-3f;      /* volts at IMON per amp (gain in uA) */
    const uint16_t sys_oc   = code(cfg->sys_oc_fault_a * imon_v_per_a * 153.61445f, 40u, 207u);   /* recommended range */
    const uint16_t local_oc = code(cfg->local_oc_fault_a / 0.55f, 0u, 0x7Fu);
    const uint16_t soc      = code(cfg->soc_fault_a / 2.2f, 0u, 0x3Fu);
    const uint16_t ovin     = code(((float)cfg->ovin_v - 70.0f) / 5.0f, 0u, 3u);

    return xdp720_write_word(CMD_VIN_OV_FAULT_LIMIT, volts_to_code(cfg->vin_ov_fault_v))
        && xdp720_write_word(CMD_VIN_OV_WARN_LIMIT,  volts_to_code(cfg->vin_ov_warn_v))
        && xdp720_write_word(CMD_VIN_UV_FAULT_LIMIT, volts_to_code(cfg->vin_uv_fault_v))
        && xdp720_write_word(CMD_VIN_UV_WARN_LIMIT,  volts_to_code(cfg->vin_uv_warn_v))
        && xdp720_write_word(CMD_VOUT_UV_FAULT_LIMIT, volts_to_code(cfg->vout_uv_fault_v))
        && xdp720_write_word(CMD_IOUT_OC_WARN_LIMIT, amps_to_code(cfg->iout_oc_warn_a))
        && update_field(CMD_I_SNS_CFG_1, 0x7FFFu, (uint16_t)((sys_oc << 7) | local_oc))
        && update_field(CMD_I_SNS_CFG_2, 0x01FFu, (uint16_t)((soc << 3) | (cfg->start_ilim & 7u)))
        && update_field(CMD_V_SNS_CFG, 0x0030u, (uint16_t)(ovin << 4))
        && update_field(CMD_TELEMETRY_AVG, 1u << 10, cfg->imon_gain_high ? (1u << 10) : 0u);
}

void xdp720_poll(uint32_t now_ms)
{
    if (!s_present || (uint32_t)(now_ms - s_last_poll_ms) < POLL_INTERVAL_MS)
    {
        return;
    }
    s_last_poll_ms = now_ms;

    uint16_t y;
    switch (s_next)
    {
    case 0: if (xdp720_read_word(CMD_READ_VIN, &y))           { s_tel.vin_v = code_to_volts(y); } break;
    case 1: if (xdp720_read_word(CMD_READ_VOUT, &y))          { s_tel.vout_v = code_to_volts(y); } break;
    case 2: if (xdp720_read_word(CMD_READ_IOUT, &y))          { s_tel.iout_a = code_to_amps(y); } break;
    case 3: if (xdp720_read_word(CMD_READ_PIN, &y))           { s_tel.pin_w = code_to_watts(y); } break;
    case 4: if (xdp720_read_word(CMD_READ_TEMPERATURE_1, &y)) { s_tel.temp_mosfet_c = ((float)y * 10.0f - T1_B) / T1_M; } break;
    case 5: if (xdp720_read_word(CMD_READ_TEMPERATURE_2, &y)) { s_tel.temp_controller_c = ((float)y * 10.0f - T2_B) / T2_M; } break;
    case 6: if (xdp720_read_word(CMD_STATUS_WORD, &y))        { s_tel.status_word = y; } break;
    case 7: if (xdp720_read_word(CMD_STATUS_FAULTS, &y))      { s_tel.faults = y; } break;
    default: if (xdp720_read_word(CMD_STATUS_WARNS, &y))      { s_tel.warnings = y; } s_next = 0u; return;
    }
    ++s_next;
}

const xdp720_telemetry_t *xdp720_telemetry(void)
{
    return &s_tel;
}

bool xdp720_present(void)
{
    return s_present;
}

uint32_t xdp720_bus_errors(void)
{
    return s_bus_errors;
}

bool xdp720_fault_pin_active(void)
{
    return Cy_GPIO_Read(PIN_EFUSE_FAULT_PORT, PIN_EFUSE_FAULT_PIN) == 0u;      /* active low */
}

bool xdp720_power_good(void)
{
    return Cy_GPIO_Read(PIN_EFUSE_PGOOD_PORT, PIN_EFUSE_PGOOD_PIN) != 0u;
}

bool xdp720_clear_faults(void)
{
    return send_byte(CMD_CLEAR_FAULTS);
}

bool xdp720_set_output(bool on)
{
    const uint8_t tx[2] = { CMD_OPERATION, on ? OPERATION_ON : 0x00u };
    if (!s_present || !i2c_bus_transfer(s_address, tx, sizeof tx, NULL, 0u))
    {
        if (s_present) { ++s_bus_errors; }
        return false;
    }
    return true;
}

bool xdp720_set_uv_limits(float fault_v, float warn_v)
{
    /* Volatile (not OTP). Bring-up use: lets the switch close from a low bench supply. */
    return xdp720_write_word(CMD_VIN_UV_FAULT_LIMIT, volts_to_code(fault_v))
        && xdp720_write_word(CMD_VIN_UV_WARN_LIMIT,  volts_to_code(warn_v))
        && xdp720_write_word(CMD_VOUT_UV_FAULT_LIMIT, volts_to_code(fault_v * 0.5f));
}

bool xdp720_read_iout_peak(float *amps)
{
    uint16_t y;
    if (!xdp720_read_word(CMD_READ_IOUT_PEAK, &y))
    {
        return false;
    }
    *amps = code_to_amps(y);
    return true;
}
