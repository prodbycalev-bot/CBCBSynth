#!/usr/bin/env python3
"""Fits the rational tanh used by relic::dsp::fastTanh (source/core/dsp/DspMath.h).

    tanh(x) ~ x * P(x^2) / Q(x^2) for |x| < kClamp, and +/-1 beyond it

P and Q are cubic in x^2 with P(0) = Q(0) = 1, so the slope at zero is exactly 1 and the
relative error near zero is tiny: the ladders divide tanh(drive * z) by drive, and drive goes down
to 0.01. The coefficients minimise the largest absolute error over [0, kClamp] (Loeb's linearised
least squares with Lawson re-weighting, which approaches the minimax fit). Run it to reproduce the
constants and the error figures quoted in DspMath.h:

    python3 tools/dsp/fit_tanh.py
"""
import numpy as np

DEGREE = 3  # P and Q, in x^2


def fit(clamp, iterations=400):
    x = np.linspace(1e-6, clamp, 40001)
    y = x * x
    t = np.tanh(x)
    weights = np.ones_like(x)
    q_previous = np.ones_like(x)
    best = None
    for _ in range(iterations):
        a = np.hstack([(x * y**i)[:, None] for i in range(1, DEGREE + 1)]
                      + [(-t * y**j)[:, None] for j in range(1, DEGREE + 1)])
        scale = (weights / q_previous)[:, None]
        solution, *_ = np.linalg.lstsq(a * scale, (t - x) * scale[:, 0], rcond=None)
        p = np.concatenate([[1.0], solution[:DEGREE]])
        q = np.concatenate([[1.0], solution[DEGREE:]])
        q_values = np.polyval(q[::-1], y)
        error = np.abs(x * np.polyval(p[::-1], y) / q_values - t)
        if best is None or error.max() < best[0]:
            best = (error.max(), p.copy(), q.copy())
        weights = weights * np.sqrt(error / error.max()) + 1e-12
        weights /= weights.max()
        q_previous = np.abs(q_values)
    return best


def evaluate(p, q, clamp):
    x = np.linspace(0.0, 20.0, 4000001)
    y = np.minimum(x, clamp) ** 2
    approx = np.minimum(x, clamp) * np.polyval(p[::-1], y) / np.polyval(q[::-1], y)
    error = np.abs(approx - np.tanh(x))
    near_zero = (x > 0) & (x < 0.1)
    relative = (error[near_zero] / np.tanh(x[near_zero])).max()
    return error.max(), relative, bool(np.all(np.diff(approx) >= 0)), approx.max()


if __name__ == "__main__":
    results = []
    for clamp in (6.0, 6.5, 7.0, 7.5, 8.0):
        _, p, q = fit(clamp)
        worst, relative, monotonic, peak = evaluate(p, q, clamp)
        results.append((worst, clamp, p, q, relative, monotonic, peak))
        print(f"clamp {clamp}: worst {worst:.3e}, relative near 0 {relative:.2e}, "
              f"monotonic {monotonic}, largest value {peak:.9f}")
    worst, clamp, p, q, relative, monotonic, peak = min(r for r in results if r[5] and r[6] <= 1.0)
    print(f"\nchosen clamp {clamp}: worst absolute error {worst:.3e}")
    print("p =", ", ".join(f"{v:.17g}" for v in p))
    print("q =", ", ".join(f"{v:.17g}" for v in q))
