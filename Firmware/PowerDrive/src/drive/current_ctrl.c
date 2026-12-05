/*
 * current_ctrl.c - see current_ctrl.h
 */
#include "current_ctrl.h"

#include <math.h>

#define TWO_PI_F 6.28318530717958647692f

void cc_configure(current_ctrl_t *cc, float r, float l, float psi, float bandwidth_hz, float ki, float ts)
{
    cc->r = r;
    cc->l = l;
    cc->psi = psi;
    cc->bandwidth_hz = bandwidth_hz;
    cc->ki = ki;
    cc->ts = ts;
    cc->kp = l * TWO_PI_F * bandwidth_hz;
}

void cc_reset(current_ctrl_t *cc)
{
    cc->integral_d = 0.0f;
    cc->integral_q = 0.0f;
    cc->saturated = false;
}

void cc_step(current_ctrl_t *cc, const cc_input_t *in, cc_output_t *out)
{
    const float err_d = in->id_ref - in->id;
    const float err_q = in->iq_ref - in->iq;
    const float we = in->omega_e;
    const float s = in->sin_e;
    const float c = in->cos_e;

    /* optional integrator in the field frame: clamp it, and don't integrate while a winding is saturated */
    if (cc->ki > 0.0f && !cc->saturated)
    {
        const float clamp = 0.25f * in->v_limit;
        float id_i = cc->integral_d + cc->ki * err_d * cc->ts;
        float iq_i = cc->integral_q + cc->ki * err_q * cc->ts;
        if (id_i > clamp) { id_i = clamp; } else if (id_i < -clamp) { id_i = -clamp; }
        if (iq_i > clamp) { iq_i = clamp; } else if (iq_i < -clamp) { iq_i = -clamp; }
        cc->integral_d = id_i;
        cc->integral_q = iq_i;
    }

    /* references per winding (inverse Park of the field-frame references) */
    const float ia = in->id_ref * c - in->iq_ref * s;
    const float ib = in->id_ref * s + in->iq_ref * c;
    out->i_ref[0] = ia;
    out->i_ref[1] = ib;

    /* model feed-forward: resistive drop, cross coupling (L di/dt of the rotating reference) and back-EMF,
     * plus the integral trim rotated to the windings */
    out->v_ff[0] = cc->r * ia - we * cc->l * ib - we * cc->psi * s + (cc->integral_d * c - cc->integral_q * s);
    out->v_ff[1] = cc->r * ib + we * cc->l * ia + we * cc->psi * c + (cc->integral_d * s + cc->integral_q * c);
}
