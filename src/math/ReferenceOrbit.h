#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "math/BigFloat.h"

namespace mex {

// What the worker is asked to compute.
struct OrbitJob {
    BigFloat centerX;
    BigFloat centerY;
    int maxIterations = 0;
    int limbCount = BigFloat::kMinLimbs;
    uint64_t generation = 0;
};

// The reference orbit Z_n, rounded to double for the GPU. Interleaved x, y so it
// uploads straight into a dvec2 array.
//
// This is the whole point of perturbation: Z_n is computed once, on the CPU, at
// whatever precision the zoom demands, and every pixel then iterates only its
// small offset from it -- which a double represents with full relative precision
// however deep the zoom goes (design §2).
struct ReferenceOrbit {
    std::vector<double> points;
    BigFloat centerX;
    BigFloat centerY;
    int length = 0;         // Stored Z_n count, i.e. points.size() / 2.
    int maxIterations = 0;  // The cap it was computed for.
    int limbCount = 0;
    bool escaped = false;  // Reference left the bailout radius before the cap.
    uint64_t generation = 0;

    // Two points is the minimum the shader can iterate against: Z_0 and Z_1.
    bool usable() const { return length >= 2; }
};

// Iterates Z_{n+1} = Z_n^2 + C at full precision. Strictly sequential -- no
// amount of threads makes one orbit faster (design §9) -- so `shouldStop` is
// polled periodically to let a stale job be abandoned. Returns an orbit with
// length 0 when that happens.
ReferenceOrbit computeReferenceOrbit(const OrbitJob& job,
                                     const std::function<bool()>& shouldStop = {});

}  // namespace mex
