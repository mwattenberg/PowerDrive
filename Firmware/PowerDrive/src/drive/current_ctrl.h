/*
 * current_ctrl.h - cascaded current control for a two-winding machine (hardware independent).
 *
 * The winding is the integrator. With a model of the winding (R, L, rotor flux psi) the voltage it needs for the
 * reference current is known; the controller applies that and lets the inductance integrate the small remaining
 * error. The work is split in two so that the part that must run fast is tiny:
 *
 *   outer loop  cc_step()   (field-oriented, runs at the slow rate)
 *       Park of the measured currents, slewed dq references, optional dq integral trim, inverse Park, and the
 *       model feed-forward of each winding:
 *         v_ff_alpha = R*i_alpha_ref - we*L*i_beta_ref  - we*psi*sin(theta)
 *         v_ff_beta  = R*i_beta_ref  + we*L*i_alpha_ref + we*psi*cos(theta)
 *       Output: one current reference and one feed-forward voltage per winding.
 *
 *   inner loop  wc_step()   (one per winding, runs at the fast rate, no transforms)
 *       v = v_ff + Kp*(i_ref - i), limited to what that winding's bridge can deliver.
 *       The windings are independent H-bridges, so each is limited on its own.
 *
 * There is a single tuning constant, the bandwidth: Kp = L * 2*pi*bandwidth. This is a PI controller whose zero
 * cancels the winding pole, with no integrator state in the fast path. The optional integrator (ki, off by
 * default) lives in the outer loop, only mops up R and L model error, is clamped, and is frozen while the voltage
 * is saturated. R is meant to be tracked online, see Design/04 section 12.5.
 */
#ifndef CURRENT_CTRL_H
#define CURRENT_CTRL_H

#include <stdbool.h>

typedef struct
{
    /* model */
    float r;            /* winding resistance, ohm */
    float l;            /* winding inductance, henry */
    float psi;          /* rotor flux linkage amplitude, V*s/rad (electrical) */
    /* tuning */
    float bandwidth_hz; /* closed-loop current bandwidth, the only tuning constant */
    float ki;           /* optional integral gain, V/(A*s); 0 = pure model feed-forward + P */
    float ts;           /* outer loop period, s */
    /* derived */
    float kp;           /* V/A, used by the inner loops */
    /* state */
    float integral_d;
    float integral_q;
    bool  saturated;    /* an inner loop was limited in the last step (set by the caller) */
} current_ctrl_t;

typedef struct
{
    float id_ref, iq_ref;   /* A, already slewed */
    float id, iq;           /* A, measured */
    float omega_e;          /* electrical speed, rad/s (0 when holding) */
    float sin_e, cos_e;     /* of the electrical angle */
    float v_limit;          /* maximum voltage of one winding, V (sets the integrator clamp) */
} cc_input_t;

typedef struct
{
    float i_ref[2];         /* A, winding 1 (alpha) and winding 2 (beta) */
    float v_ff[2];          /* V, feed-forward voltage per winding (model + integral trim) */
} cc_output_t;

/* Set the model and tuning and recompute Kp. Safe to call while running (takes effect next step). */
void cc_configure(current_ctrl_t *cc, float r, float l, float psi, float bandwidth_hz, float ki, float ts);

void cc_reset(current_ctrl_t *cc);

/* Outer loop step. */
void cc_step(current_ctrl_t *cc, const cc_input_t *in, cc_output_t *out);

/* Inner loop step for one winding: voltage to apply, limited to +-v_limit; sets *sat when it limited. */
static inline float wc_step(float kp, float i_ref, float i, float v_ff, float v_limit, bool *sat)
{
    float v = v_ff + kp * (i_ref - i);
    if (v > v_limit)       { v = v_limit;  *sat = true; }
    else if (v < -v_limit) { v = -v_limit; *sat = true; }
    return v;
}

#endif /* CURRENT_CTRL_H */
