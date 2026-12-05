/*
 * drive.h - the motor drive: current sensing, protection, current control and the enable/fault state machine.
 *
 * One 100 kHz interrupt, triggered by the HPPASS SAR when the four leg currents and the bus voltage have been
 * sampled at the PWM centre, does everything: scaling, protection, the dq current controller and the new
 * duty cycles (applied at the next PWM period). The main loop only sequences enable/disable.
 *
 * For a two-winding stepper, winding 1 is legs A (+) / B (-) and winding 2 is legs C (+) / D (-). A winding's
 * current is the average of its two leg sensors, (iX - iY)/2; the sum (iX + iY)/2 is the common-mode current,
 * which must be zero and is used as a ground-fault check.
 *
 * Until the encoder is in, the field angle is commanded: hold a fixed electrical angle, or rotate at a given
 * electrical frequency (open loop, like a microstepping drive). Commands and parameters are plain globals so
 * they can be written from the debugger or PowerScope; telemetry is a plain global too.
 */
#ifndef DRIVE_H
#define DRIVE_H

#include <stdbool.h>
#include <stdint.h>

#include "drive_config.h"

typedef enum
{
    DRIVE_OFF = 0,          /* gates off, current offsets being tracked */
    DRIVE_PRECHARGE,        /* low-side gates on to charge the bootstraps */
    DRIVE_RUN,              /* PWM outputs connected, current loop active */
    DRIVE_FAULT             /* tripped: gates off until cleared */
} drive_state_t;

typedef enum
{
    DRIVE_MODE_VOLTAGE = 0, /* open-loop winding voltages (v_alpha_ref, v_beta_ref): polarity and R checks */
    DRIVE_MODE_CURRENT_HOLD,/* field oriented at a fixed electrical angle: holds the rotor, zero speed */
    DRIVE_MODE_CURRENT_RAMP,/* field oriented, angle rotating at freq_e_hz (open loop) */
    DRIVE_MODE_OPEN_LOOP    /* bring-up: modulation index ol_mod at ol_freq_hz, no current loop, NO PROTECTION (see below) */
} drive_mode_t;

/* fault flags (latched until cleared) */
#define DRIVE_FAULT_OVERCURRENT   (1u << 0)   /* a leg current exceeded i_leg_trip */
#define DRIVE_FAULT_COMMON_MODE   (1u << 1)   /* winding current not returning through the other leg */
#define DRIVE_FAULT_VBUS_LOW      (1u << 2)
#define DRIVE_FAULT_VBUS_HIGH     (1u << 3)
#define DRIVE_FAULT_ESTOP         (1u << 4)   /* emergency stop requested */
#define DRIVE_FAULT_ISR_OVERRUN   (1u << 5)   /* control interrupt did not finish within a period */
#define DRIVE_FAULT_TRACKING      (1u << 6)   /* current does not follow the reference (wrong polarity/open winding) */
#define DRIVE_FAULT_OFFSET        (1u << 7)   /* a current sensor offset is outside the plausible range */
#define DRIVE_FAULT_PARAMS        (1u << 8)   /* invalid model/limits */

/* Operator commands. */
typedef struct
{
    volatile bool     enable;           /* request drive on; clearing it turns the gates off */
    volatile bool     clear_fault;      /* rising edge clears faults (enable must be low) */
    volatile uint32_t mode;             /* drive_mode_t */
    volatile float    id_ref;           /* A, field axis */
    volatile float    iq_ref;           /* A, torque axis */
    volatile float    v_alpha_ref;      /* V, DRIVE_MODE_VOLTAGE */
    volatile float    v_beta_ref;
    volatile float    theta_e_turns;    /* electrical angle for hold, in turns (0..1) */
    volatile float    freq_e_hz;        /* electrical frequency for ramp, Hz */
    /* DRIVE_MODE_OPEN_LOOP: winding 1 = ol_mod*sin(phi), winding 2 = ol_mod*cos(phi), phi = 2*pi*ol_freq_hz*t + offset.
     * Applied directly, unslewed, as soon as written. ol_mod is the peak winding modulation (1 = full bus voltage, duty
     * 0..1), independent of Vbus. Every trip except the emergency stop is ignored in this mode, and enabling skips the
     * offset / parameter / Vbus checks. The operator is responsible. */
    volatile float    ol_mod;
    volatile float    ol_freq_hz;       /* may be negative */
    volatile float    ol_offset_turns;
} drive_cmd_t;

/* Parameters: model, tuning, limits, calibration. Conservative defaults for first bring-up. */
typedef struct
{
    /* motor model */
    volatile float r_ohm;               /* winding resistance */
    volatile float l_henry;             /* winding inductance */
    volatile float psi_vs_per_rad;      /* rotor flux linkage amplitude (electrical rad) */
    volatile float pole_pairs;
    /* current loop */
    volatile float bandwidth_hz;        /* the single tuning constant: Kp = L * 2*pi*bandwidth */
    volatile float ki;                  /* optional integral, 0 = off */
    volatile float i_slew_a_per_s;      /* reference slew limit */
    volatile float freq_slew_hz_per_s;  /* ramp frequency slew limit */
    volatile float v_slew_v_per_s;      /* voltage-mode slew limit */
    /* limits and protection */
    volatile float i_limit_a;           /* maximum winding current reference */
    volatile float i_leg_trip_a;        /* any leg above this trips */
    volatile float i_cm_trip_a;         /* common-mode current above this trips */
    volatile float vbus_min_v;
    volatile float vbus_max_v;          /* the FETs are 40 V parts: stay well below for bring-up */
    volatile float precharge_ms;
    /* current sensing calibration */
    volatile float i_amps_per_count[DRIVE_NUM_LEGS];
    volatile float i_sign[DRIVE_NUM_LEGS];      /* +1 or -1 per leg to make positive current flow out of the leg */
} drive_params_t;

typedef struct
{
    volatile uint32_t state;            /* drive_state_t */
    volatile uint32_t faults;
    volatile uint32_t block_reason;     /* why enable was ignored: a DRIVE_FAULT_* flag or 0 */
    volatile uint32_t isr_count;
    volatile uint32_t isr_cycles;       /* CPU cycles used by the last fast (per-winding) interrupt */
    volatile uint32_t isr_cycles_max;
    volatile uint32_t isr_overruns;
    volatile uint32_t isr_busy_cycles;  /* running sum of the CPU cycles spent in the fast interrupts (wraps) */
    volatile uint32_t slow_cycles;      /* CPU cycles of the last slow (field-oriented) loop run, without the fast interrupts that preempted it */
    volatile uint32_t slow_cycles_max;
    volatile uint32_t slow_busy_cycles; /* running sum for the slow loop (wraps) */
    volatile float    cpu_load_pct;     /* control interrupts' share of the CPU, % (1 ms window, see drive_poll) */
    volatile bool     offsets_valid;
    volatile uint16_t raw_leg[DRIVE_NUM_LEGS];
    volatile uint16_t raw_vbus;
    volatile float    offset_counts[DRIVE_NUM_LEGS];
    volatile float    i_leg[DRIVE_NUM_LEGS];    /* A, positive out of the leg */
    volatile float    i_w1, i_w2;               /* winding currents (alpha, beta), A */
    volatile float    i_cm1, i_cm2;             /* common-mode currents, A */
    volatile float    vbus_v;
    volatile float    id, iq;                   /* measured dq currents, A */
    volatile float    id_ref, iq_ref;           /* slewed references actually used, A */
    volatile float    vd, vq;                   /* controller output, V */
    volatile float    v_alpha, v_beta;          /* winding voltage commands, V */
    volatile float    duty[DRIVE_NUM_LEGS];     /* high-side duty per leg */
    volatile float    freq_e_hz;                /* slewed electrical frequency, Hz */
    volatile uint32_t phase;                    /* electrical angle, 2^32 = 1 turn */
    volatile bool     saturated;
} drive_telemetry_t;

/* Scalar mirrors for PowerBench / J-Link: it can only read and write plain scalar globals, not struct members. The jl_*
 * command variables are copied into g_drive_cmd by drive_poll() (so g_drive_cmd itself is overwritten), the jl_* status
 * variables are copies of the telemetry. Write jl_mode = 3 (OPEN_LOOP), jl_ol_mod, jl_ol_freq_hz, then jl_enable = 1. */
extern volatile bool     jl_enable, jl_clear_fault;
extern volatile uint32_t jl_mode;
extern volatile float    jl_ol_mod, jl_ol_freq_hz, jl_ol_offset_turns;
extern volatile float    jl_id_ref, jl_iq_ref, jl_freq_e_hz, jl_theta_e_turns, jl_v_alpha_ref, jl_v_beta_ref;
extern volatile uint32_t jl_state, jl_faults, jl_block_reason;
extern volatile float    jl_i_w1, jl_i_w2, jl_vbus_v, jl_cpu_load_pct;
extern volatile uint32_t jl_period_count, jl_fast_busy_cycles, jl_slow_busy_cycles, jl_fast_cycles_max, jl_slow_cycles_max, jl_overruns;

extern drive_cmd_t        g_drive_cmd;
extern drive_params_t     g_drive_params;
extern drive_telemetry_t  g_drive;

/* Start the PWM, the ADC interrupt and the controller. Call after the clocks and motion clock are up. */
void drive_init(void);

/* Main-loop sequencing: enable, precharge, disable, fault clear, parameter updates. */
void drive_poll(void);

/* Gates off now, latched as a fault. Safe from any context, repeatedly. */
void drive_emergency_stop(void);

#endif /* DRIVE_H */
