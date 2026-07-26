#include "math/ReferenceOrbit.h"

#include <algorithm>

namespace mex {
namespace {

// |Z|^2 past this and the reference has escaped; nothing after it is useful as a
// reference. Deliberately the plain escape radius, not the smooth-colouring
// bailout: pixels near the reference get their own, larger bailout on the GPU,
// and a short orbit is handled there by rebasing.
constexpr double kReferenceBailout = 4.0;

// Iterations between cancellation polls. Each one takes a lock, so it is not
// free; a thousand is short enough to abandon a stale job promptly even when a
// single step is expensive at high limb counts.
constexpr int kStopCheckInterval = 1024;

}  // namespace

ReferenceOrbit computeReferenceOrbit(const OrbitJob& job,
                                     const std::function<bool()>& shouldStop) {
    const int limbs = std::max(job.limbCount, BigFloat::kMinLimbs);

    ReferenceOrbit orbit;
    orbit.centerX = job.centerX;
    orbit.centerY = job.centerY;
    orbit.centerX.setLimbCount(limbs);
    orbit.centerY.setLimbCount(limbs);
    orbit.limbCount = limbs;
    orbit.maxIterations = job.maxIterations;
    orbit.generation = job.generation;

    const BigFloat& cx = orbit.centerX;
    const BigFloat& cy = orbit.centerY;
    const BigFloat bailout = BigFloat::fromDouble(kReferenceBailout, limbs);

    BigFloat zx(limbs);  // Z_0 = 0
    BigFloat zy(limbs);

    const int cap = std::max(job.maxIterations, 1);
    orbit.points.reserve(static_cast<size_t>(cap + 1) * 2);

    for (int n = 0; n <= cap; ++n) {
        orbit.points.push_back(zx.toDouble());
        orbit.points.push_back(zy.toDouble());

        if (shouldStop && (n % kStopCheckInterval) == 0 && shouldStop()) {
            return ReferenceOrbit{};
        }

        BigFloat xx = zx * zx;
        BigFloat yy = zy * zy;
        if ((xx + yy) > bailout) {
            orbit.escaped = true;
            break;
        }

        // Z <- Z^2 + C, written to reuse the two squares above.
        BigFloat nextY = zx * zy;
        nextY += nextY;
        nextY += cy;

        BigFloat nextX = std::move(xx);
        nextX -= yy;
        nextX += cx;

        zx = std::move(nextX);
        zy = std::move(nextY);
    }

    orbit.length = static_cast<int>(orbit.points.size() / 2);
    return orbit;
}

}  // namespace mex
