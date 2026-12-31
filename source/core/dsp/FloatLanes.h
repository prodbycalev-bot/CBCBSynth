#pragma once

#include "DspMath.h"

#include <xsimd/xsimd.hpp>

namespace relic::dsp
{

/** Four floats processed together: SSE2 on x86_64, NEON on arm64 (ADR-008, lanes of 4). */
using FloatLanes = xsimd::make_sized_batch_t<float, 4>;

/** fastTanh() on four values at once: the same fit, clamp and order of operations. */
[[nodiscard]] inline FloatLanes fastTanh(FloatLanes x) noexcept
{
    const auto c = xsimd::clip(x, FloatLanes(-kFastTanhClamp), FloatLanes(kFastTanhClamp));
    const auto y = c * c;
    const auto p = 1.0f + y * (FastTanhFit::kP1 + y * (FastTanhFit::kP2 + y * FastTanhFit::kP3));
    const auto q = 1.0f + y * (FastTanhFit::kQ1 + y * (FastTanhFit::kQ2 + y * FastTanhFit::kQ3));
    return c * p / q;
}

} // namespace relic::dsp
