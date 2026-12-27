"""Statistics of the analog drift source (source/core/dsp/DriftSource.h).

The drift is a uniform cubic B-spline through independent control points drawn uniformly from
[-1, 1], one new point per segment. This script derives the three numbers the C++ and its tests
rely on:

1. The RMS, exactly: sqrt(1/3 * mean over t of the sum of squared basis weights) = sqrt(151/945).
2. The normalised autocorrelation at lags of 0.5, 1, 2 and 4 segments, exactly (the overlap of the
   basis functions, averaged over the position within a segment).
3. The mean number of upward zero crossings per segment. The process is not Gaussian, so Rice's
   formula is only approximate (it gives 0.1877); the constant used is measured here by simulation
   over many segments, with its standard error, and the C++ test re-measures it.

Run: python3 tools/dsp/drift_bspline.py
"""

import numpy as np


def basis(t):
    return np.stack([(1 - t) ** 3 / 6, (3 * t**3 - 6 * t**2 + 4) / 6, (-3 * t**3 + 3 * t**2 + 3 * t + 1) / 6, t**3 / 6])


T_GRID = np.linspace(0.0, 1.0, 200001)[:-1]
POINT_VARIANCE = 1.0 / 3.0  # uniform on [-1, 1]


def autocorrelation(lag_segments):
    k = int(np.floor(lag_segments))
    f = lag_segments - k
    t2 = T_GRID + f
    carry = (t2 >= 1.0).astype(int)
    t2 = t2 - carry
    b1, b2 = basis(T_GRID), basis(t2)
    acc = 0.0
    for i in range(4):
        for j in range(4):
            acc = acc + (b1[i] * b2[j] * (i == (k + carry) + j)).mean()
    return POINT_VARIANCE * acc


def main():
    r0 = autocorrelation(0.0)
    print(f"RMS                     {np.sqrt(r0):.6f}  (sqrt(151/945) = {np.sqrt(151 / 945):.6f})")
    for lag in (0.5, 1.0, 2.0, 4.0):
        print(f"autocorrelation, lag {lag:<4} {autocorrelation(lag) / r0:.6f}")

    segment = 256
    weights = basis(np.arange(segment) / segment)
    rates = []
    for seed in range(8):
        points = np.random.default_rng(seed).uniform(-1.0, 1.0, 250_000)
        windows = np.lib.stride_tricks.sliding_window_view(points, 4)
        x = (windows @ weights).ravel()
        upward = np.count_nonzero((x[:-1] < 0.0) & (x[1:] >= 0.0))
        rates.append(upward / (len(x) / segment))
    rates = np.array(rates)
    print(f"upward crossings/segment {rates.mean():.5f} +- {rates.std(ddof=1) / np.sqrt(len(rates)):.5f} "
          f"(8 runs of 250k segments)")


if __name__ == "__main__":
    main()
