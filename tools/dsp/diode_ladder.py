"""Linear analysis of the diode ladder (source/core/dsp/DiodeLadderFilter.h).

Equal sections, p = s / wc, node voltages v1..v4 and input u:

    p v1 = u  - 2 v1 + v2
    p v2 = v1 - 2 v2 + v3
    p v3 = v2 - 2 v3 + v4
    p v4 = v3 - v4

Back-substituting from the last node gives u = D(p) v4, so the open loop is 1 / D(p). This prints
D, its poles, the frequency where its phase crosses -180 degrees (w0 = sqrt(10/7) in closed form,
from Im D(jw) = 10 w - 7 w^3) and the resonance at which the loop gain reaches one there
(k = -D(j w0) = 901/49).

Run: python3 tools/dsp/diode_ladder.py
"""

import numpy as np
from numpy.polynomial import polynomial as P


def main():
    p_plus_1 = np.array([1.0, 1.0])
    p_plus_2 = np.array([2.0, 1.0])
    v4 = np.array([1.0])
    v3 = p_plus_1
    v2 = P.polysub(P.polymul(p_plus_2, v3), v4)
    v1 = P.polysub(P.polymul(p_plus_2, v2), v3)
    d = P.polysub(P.polymul(p_plus_2, v1), v2)

    print("D(p), p^0..p^4:", d)
    print("poles (x wc):", np.sort(np.roots(d[::-1]).real))

    w0 = np.sqrt(10.0 / 7.0)
    d_w0 = P.polyval(1j * w0, d)
    print(f"w0 = sqrt(10/7) = {w0:.16f}; D(j w0) = {d_w0.real:.12f} {d_w0.imag:+.1e}j")
    print(f"critical resonance = {-d_w0.real:.12f} (901/49 = {901 / 49:.12f})")
    print(f"open-loop gain at w0 = {20 * np.log10(1 / abs(d_w0)):.3f} dB; DC gain 1/(1+k) at threshold = "
          f"{20 * np.log10(1 / (1 + 901 / 49)):.2f} dB")


if __name__ == "__main__":
    main()
