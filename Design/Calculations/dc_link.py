"""
PowerDrive - DC-link bulk capacitor RMS ripple current and ESR loss (calc D1,
part of D3).

Source: J.W. Kolar and S.D. Round, "Analytical calculation of the RMS current
stress on the DC-link capacitor of voltage-PWM converter systems," IEE
Proc.-Electr. Power Appl., Vol. 153, No. 4, July 2006.
Design/Datasheets/Kolar_DClink_RMS_current_2006.pdf

Equation (32) (p.539): for a 3-phase inverter driving a PM AC machine at
near-unity power factor, the worst-case DC-link-capacitor current stress
(the inverter-side ripple contribution, I_C,rms,1) reduces to

    I_C,rms,1 ~= I_N,rms / sqrt(2)

where I_N,rms is the RMS value of the (fundamental) inverter output phase
current. This is exact at the boundary case cos(phi)~=1 and is close across
most of the modulation-index range in that regime (see the paper's Fig. 5a) -
it is what the paper itself recommends "as a basis for the capacitor
dimensioning" for this machine type, not a rough approximation.

SCOPE: eq (32) is derived for a 3-phase 2-level VSI where all three legs
share one DC-link current waveform (Fig. 3 in the paper) - it already
represents the combined ripple from all 3 phases, not a per-leg figure.
It assumes sinusoidal phase currents (BLDC/PMSM motoring on legs A-C).
It does NOT cover:
  - leg D in brake-chopper mode (non-sinusoidal, chopped current into a
    resistor - a different derivation, see calc group G)
  - 4-phase stepper mode (2-phase quadrature drive, different pulse
    geometry than the 3-phase space-vector case this paper analyses)
  - the input-rectifier-side ripple contribution I_L,ac,rms (eq 25/26 in
    the paper) - not applicable here since PowerDrive has no AC-mains
    rectifier stage; VBUS is assumed to already be a well-decoupled DC
    source. If that assumption changes, add I_L,ac,rms back in quadrature.

Run directly: python dc_link.py
"""

import math

I_PHASE_RMS = 10.0     # A, confirmed design point (A-01, revised down from 20A - D-20),
                        # BLDC motoring on legs A-C
N_CAPS_PARALLEL = 2    # user's target - "don't over-provision"
ESR_PER_CAP = 0.100    # Ohm, assumed per cap


def dc_link_ripple_current(i_phase_rms):
    """Kolar eq (32): I_C,rms,1 = I_N,rms / sqrt(2), 3-phase PM-machine,
    near-unity PF, worst-case-basis figure. Combined ripple from all 3
    motoring legs (A-C) sharing one DC-link - not per-leg."""
    return i_phase_rms / math.sqrt(2)


def report():
    i_c_rms = dc_link_ripple_current(I_PHASE_RMS)

    print("=" * 78)
    print("DC-link capacitor RMS ripple current (Kolar eq. 32)")
    print("=" * 78)
    print(f"  I_phase,rms (A-01)         = {I_PHASE_RMS:.1f} A")
    print(f"  I_C,rms,1 = I_phase,rms/sqrt(2) = {i_c_rms:.2f} A")
    print("  (combined ripple from legs A-C motoring together; excludes leg D")
    print("   brake-chopper mode and does not apply as-is to stepper mode)")

    print()
    print("=" * 78)
    print(f"Sharing across {N_CAPS_PARALLEL} caps in parallel, "
          f"{ESR_PER_CAP*1e3:.0f} mOhm ESR each")
    print("=" * 78)
    i_per_cap = i_c_rms / N_CAPS_PARALLEL
    p_per_cap = i_per_cap ** 2 * ESR_PER_CAP
    p_total = p_per_cap * N_CAPS_PARALLEL
    print(f"  I per cap (equal split, equal ESR assumed) = {i_per_cap:.2f} A RMS")
    print(f"  P dissipated per cap (I^2 * ESR)            = {p_per_cap:.2f} W")
    print(f"  P dissipated, bank total                    = {p_total:.2f} W")

    print()
    print("FLAG: %.1f W of self-heating in a single electrolytic is substantial."
          % p_per_cap)
    print("Typical small/medium snap-in or radial 105 degC electrolytics are")
    print("usually rated for a fraction of %.1f A RMS ripple current before" % i_per_cap)
    print("thermal limits are hit - this is a real capacitor SELECTION")
    print("constraint (D3), not just an ESR-loss number. Do not lock in")
    print("'2 caps' until a real candidate part's datasheet ripple-current")
    print("rating (at ~100 kHz, at the actual ambient/case temp) is checked")
    print(f"against the required {i_per_cap:.2f} A RMS per cap. If it doesn't clear,")
    print("the options are: more caps in parallel, a lower-ESR/higher-ripple-")
    print("rated part (often larger can size), or both - 'not over-provisioned'")
    print("has to be verified against a real part, not assumed from ESR alone.")

    print()
    print("Sensitivity - caps needed to keep per-cap dissipation at or under")
    print("a few illustrative targets (ESR fixed at %.0f mOhm/cap):" % (ESR_PER_CAP * 1e3))
    for p_target in (1.0, 2.0, 3.0):
        # i_c_rms is fixed (total ripple); with N caps sharing equally,
        # p_per_cap = (i_c_rms/N)^2 * ESR  =>  N = i_c_rms * sqrt(ESR/p_target)
        n_needed = i_c_rms * math.sqrt(ESR_PER_CAP / p_target)
        print(f"  <= {p_target:.1f} W/cap  ->  N >= {n_needed:.2f}  "
              f"(round up to {math.ceil(n_needed)} caps)")


if __name__ == "__main__":
    report()
