"""
+3V3 second-stage ferrite-bead post-filter (U17 TDF10A01BG, 5 V -> 3.3 V, chain 48 V -> 5 V -> 3.3 V).

Topology after TI's low-noise buck tutorial (TPS543620, 74279221100 bead with
47 uF / 50 mOhm damping leg):

    SW -> L7 4.7uH (WE-LQS 4018, 74404042047) -> 3V3_BUCK (C67, C68 2x22uF; FB divider R114/R115 senses HERE)
                  -> FB1 74279221100 -> +3.3V (R28 50m + C12 47uF damping leg, C38, C39 2x22uF)

FB stays before the bead: TDF10A01 is internally compensated, so the TI trick of
cutting loop gain 6 dB (C_RAMP) to keep the bead inside the loop is not available.
DC error of sensing before the bead = 3 mOhm x I_load (0.3 mV at 100 mA).

U17 RT/MODE = 27.4k -> 1 MHz FCCM (was GND -> 550 kHz PFM). In PFM the part
sleeps/bursts below ~100 mA, which puts ripple at low, load-dependent
frequencies the bead filter cannot reach (and its ~200 kHz peak could amplify).

Effective (DC-biased at 3.3 V) capacitance assumptions:
  22 uF 25 V 0805 -> 15 uF; 47 uF 10 V 1206 -> 28 uF; downstream MCU decoupling ~3 uF.
Bead modelled as its low-current inductance 13 nH + 3 mOhm (conservative: ignores
the bead's resistive region, which only adds attenuation above ~10 MHz).
"""
import numpy as np

L_BEAD, R_BEAD = 13e-9, 3e-3
C22_EFF, C47_EFF, C_DOWNSTREAM = 15e-6, 28e-6, 3e-6
R_DAMP = 0.05
F_SW = 1.0e6


def zc(c, esr=3e-3, esl=0.5e-9, s=None):
    return esr + s * esl + 1 / (s * c)


def transfer(f, r_damp=R_DAMP):
    s = 2j * np.pi * f
    y = (1 / zc(C22_EFF, s=s) * 2 + 1 / zc(C_DOWNSTREAM, s=s)
         + 1 / zc(C47_EFF, esr=3e-3 + r_damp, s=s))
    zp = 1 / y
    return zp / (zp + R_BEAD + s * L_BEAD)


def main():
    f = np.logspace(3, 8, 4000)
    print("3V3 bead post-filter, |V(+3.3V)/V(3V3_BUCK)|")
    for rd in (0.0, 0.02, 0.05, 0.1):
        m = 20 * np.log10(abs(transfer(f, rd)))
        i = int(np.argmax(m))
        at = lambda F: 20 * np.log10(abs(transfer(np.array([F]), rd)[0]))
        print(f"  R_damp={rd*1e3:5.0f} mOhm: peak {m[i]:+5.1f} dB @ {f[i]/1e3:4.0f} kHz | "
              f"f_sw {at(F_SW):+6.1f} dB | 2f_sw {at(2*F_SW):+6.1f} dB | "
              f"5 MHz {at(5e6):+6.1f} dB | 20 MHz {at(20e6):+6.1f} dB")
    print(f"  DC drop across bead at 100 mA: {R_BEAD*0.1*1e3:.2f} mV (outside the loop)")


if __name__ == "__main__":
    main()
