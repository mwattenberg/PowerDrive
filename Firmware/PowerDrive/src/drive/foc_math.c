/*
 * foc_math.c - see foc_math.h
 */
#include "foc_math.h"

#include <math.h>

#include "drive_config.h"

#define TABLE_SIZE   (1u << SINE_TABLE_BITS)
#define FRAC_BITS    (32u - SINE_TABLE_BITS)
#define FRAC_MASK    ((1u << FRAC_BITS) - 1u)
#define TWO_PI_F     6.28318530717958647692f

/* one extra entry so interpolation across the wrap needs no special case */
static float s_sine[TABLE_SIZE + 1u];

void foc_init(void)
{
    for (uint32_t i = 0; i <= TABLE_SIZE; ++i)
    {
        s_sine[i] = sinf(TWO_PI_F * (float)i / (float)TABLE_SIZE);
    }
}

static inline float table_lookup(uint32_t phase)
{
    const uint32_t idx = phase >> FRAC_BITS;
    const float frac = (float)(phase & FRAC_MASK) * (1.0f / (float)(1u << FRAC_BITS));
    const float a = s_sine[idx];
    const float b = s_sine[idx + 1u];
    return a + (b - a) * frac;
}

void foc_sincos(uint32_t phase, float *sin_out, float *cos_out)
{
    *sin_out = table_lookup(phase);
    *cos_out = table_lookup(phase + 0x40000000u);       /* cos(x) = sin(x + 90 degrees) */
}
