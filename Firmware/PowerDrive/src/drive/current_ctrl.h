/*
 * current_ctrl.h - model-based dq current controller (hardware independent).
 *
 * The motor winding is the integrator. With a model of the winding, the controller commands the voltage the
 * winding needs for the reference current and lets the inductance integrate the (small) remaining error:
 *
 *   vd = R*id_ref - we*L*iq_ref                 + Kp*(id_ref - id) + integral_d
 *   vq = R*iq_ref + we*L*id_ref + we*psi        + Kp*(iq_ref - iq) + integral_q
 *
 * Feed-forward uses the references (clean signals); only the P term sees measurement noise. There is a single
 * tuning constant, the current-loop bandwidth: Kp = L * 2*pi*bandwidth. This is a PI controller whose zero
 * cancels the winding pole, but with no integrator state that can wind up. The optional integrator (ki, off by
 * default) only mops up R and L model error; it is clamped and frozen while the voltage is saturated. R is
 * meant to be tracked online, see Design/04 section 12.5.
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
    float ts;           /* control period, s */
    /* derived */
    float kp;           /* V/A */
    /* state */
    float integral_d;
    float integral_q;
    bool  saturated;    /* last output was limited */
} current_ctrl_t;

typedef struct
{
    float id_ref, iq_ref;   /* A */
    float id, iq;           /* A, measured */
    float omega_e;          /* electrical speed, rad/s (0 when holding) */
    float v_limit;          /* maximum voltage vector magnitude, V */
} cc_input_t;

typedef struct
{
    float vd, vq;           /* V */
    bool  saturated;
} cc_output_t;

/* Set the model and tuning and recompute Kp. Safe to call while running (takes effect next step). */
void cc_configure(current_ctrl_t *cc, float r, float l, float psi, float bandwidth_hz, float ki, float ts);

void cc_reset(current_ctrl_t *cc);

void cc_step(current_ctrl_t *cc, const cc_input_t *in, cc_output_t *out);

#endif /* CURRENT_CTRL_H */
