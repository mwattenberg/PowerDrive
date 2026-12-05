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

    /* model feed-forward: resistive drop, cross coupling and back-EMF */
    const float ff_d = cc->r * in->id_ref - we * cc->l * in->iq_ref;
    const float ff_q = cc->r * in->iq_ref + we * cc->l * in->id_ref + we * cc->psi;

    float vd = ff_d + cc->kp * err_d + cc->integral_d;
    float vq = ff_q + cc->kp * err_q + cc->integral_q;

    /* limit the voltage vector to what the bus can deliver */
    bool sat = false;
    const float mag2 = vd * vd + vq * vq;
    const float lim2 = in->v_limit * in->v_limit;
    if (mag2 > lim2 && mag2 > 0.0f)
    {
        const float scale = in->v_limit / sqrtf(mag2);
        vd *= scale;
        vq *= scale;
        sat = true;
    }

    /* optional integrator: clamp it, and don't integrate further while the output is saturated */
    if (cc->ki > 0.0f && !sat)
    {
        const float clamp = 0.25f * in->v_limit;
        float id_i = cc->integral_d + cc->ki * err_d * cc->ts;
        float iq_i = cc->integral_q + cc->ki * err_q * cc->ts;
        if (id_i > clamp) { id_i = clamp; } else if (id_i < -clamp) { id_i = -clamp; }
        if (iq_i > clamp) { iq_i = clamp; } else if (iq_i < -clamp) { iq_i = -clamp; }
        cc->integral_d = id_i;
        cc->integral_q = iq_i;
    }

    cc->saturated = sat;
    out->vd = vd;
    out->vq = vq;
    out->saturated = sat;
}
