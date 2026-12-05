/*
 * foc_math.h - transforms for a two-winding (2-phase) machine, hardware independent.
 *
 * Windings alpha and beta are 90 electrical degrees apart. The rotor flux is along d:
 *   id =  ia*cos + ib*sin        va = vd*cos - vq*sin
 *   iq = -ia*sin + ib*cos        vb = vd*sin + vq*cos
 *
 * Electrical angle is carried as a 32 bit phase: 2^32 counts = one electrical revolution, so it wraps for
 * free and loses no precision at high speed.
 */
#ifndef FOC_MATH_H
#define FOC_MATH_H

#include <stdint.h>

/* Fill the sine table. Call once at start-up before foc_sincos(). */
void foc_init(void);

/* sin and cos of a 32 bit phase (linear interpolation in a 512 entry table, error below 2e-5). */
void foc_sincos(uint32_t phase, float *sin_out, float *cos_out);

/* Phase increment per control period for an electrical frequency in Hz. */
static inline uint32_t foc_phase_step(float freq_hz, float ts_s)
{
    /* signed so that negative frequencies rotate backwards; converting through int32 wraps correctly */
    return (uint32_t)(int32_t)(freq_hz * ts_s * 4294967296.0f);
}

/* Turns (0..1, may be outside) to phase. */
static inline uint32_t foc_phase_from_turns(float turns)
{
    const float frac = turns - (float)(int32_t)turns;     /* keep the fractional part */
    return (uint32_t)(int32_t)(frac * 2147483648.0f) << 1;
}

static inline void foc_park(float ia, float ib, float s, float c, float *id, float *iq)
{
    *id = ia * c + ib * s;
    *iq = -ia * s + ib * c;
}

static inline void foc_inv_park(float vd, float vq, float s, float c, float *va, float *vb)
{
    *va = vd * c - vq * s;
    *vb = vd * s + vq * c;
}

#endif /* FOC_MATH_H */
