// Reference orbit and perturbation tests. No GPU involved: the delta recurrence
// and the rebasing rule are mirrored here in double, exactly as the compute
// shader runs them, and checked against plain direct iteration. That is what
// pins down the algorithm; the shader is then verified by rendering.
//
// Two things make the comparison sharper than it looks:
//
//  - Coordinates are exact binary fractions, so `reference + offset` is the same
//    double the direct path iterates. Feeding the two paths points that differ
//    by even one ulp would compare different pixels.
//  - Only points that escape well before the cap are required to match. The map
//    is chaotic on the boundary, so a point taking thousands of iterations is
//    genuinely sensitive to rounding, and perturbation rounds differently from
//    direct iteration -- more accurately, in fact. Demanding agreement there
//    would be testing the arithmetic's luck rather than the algorithm.

#include "math/ReferenceOrbit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int failures = 0;
int checks = 0;

void check(bool condition, const std::string& what) {
    ++checks;
    if (!condition) {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

void checkClose(double actual, double expected, double tolerance, const std::string& what) {
    ++checks;
    if (!(std::abs(actual - expected) <= tolerance)) {
        ++failures;
        std::printf("FAIL: %s (got %.17g, expected %.17g)\n", what.c_str(), actual, expected);
    }
}

constexpr double kBailout = 256.0;

// Escape counts below this are insensitive to rounding; above it the point is on
// the boundary and the two paths may legitimately disagree.
constexpr int kStableEscape = 200;

// Plain escape-time iteration, the milestone 2 path.
int directEscape(double cx, double cy, int maxIterations) {
    double zx = 0.0;
    double zy = 0.0;
    for (int n = 0; n < maxIterations; ++n) {
        const double xx = zx * zx;
        const double yy = zy * zy;
        if (xx + yy > kBailout) {
            return n;
        }
        zy = 2.0 * zx * zy + cy;
        zx = xx - yy + cx;
    }
    return maxIterations;
}

// The shader's loop, line for line: delta iteration against the orbit with
// Zhuoran rebasing, including the "ran out of orbit" restart.
int perturbedEscape(const mex::ReferenceOrbit& orbit, double dcx, double dcy, int maxIterations) {
    double dx = 0.0;
    double dy = 0.0;
    int reference = 0;

    for (int n = 0; n < maxIterations; ++n) {
        const double zx = orbit.points[static_cast<size_t>(reference) * 2];
        const double zy = orbit.points[static_cast<size_t>(reference) * 2 + 1];

        const double nextX = 2.0 * (zx * dx - zy * dy) + (dx * dx - dy * dy) + dcx;
        const double nextY = 2.0 * (zx * dy + zy * dx) + 2.0 * dx * dy + dcy;
        dx = nextX;
        dy = nextY;
        ++reference;

        const double fullX = orbit.points[static_cast<size_t>(reference) * 2] + dx;
        const double fullY = orbit.points[static_cast<size_t>(reference) * 2 + 1] + dy;
        const double magnitudeSquared = fullX * fullX + fullY * fullY;
        if (magnitudeSquared > kBailout) {
            return n + 1;
        }

        const double deltaSquared = dx * dx + dy * dy;
        if (magnitudeSquared < deltaSquared || reference >= orbit.length - 1) {
            dx = fullX;
            dy = fullY;
            reference = 0;
        }
    }
    return maxIterations;
}

mex::ReferenceOrbit orbitFromText(const char* real, const char* imag, int maxIterations,
                                  int limbs) {
    mex::OrbitJob job;
    job.centerX = mex::BigFloat::fromString(real, limbs);
    job.centerY = mex::BigFloat::fromString(imag, limbs);
    job.maxIterations = maxIterations;
    job.limbCount = limbs;
    return mex::computeReferenceOrbit(job);
}

// The reference is built from the exact double, so the direct path and the
// perturbed path are talking about the same point.
mex::ReferenceOrbit orbitFromDouble(double real, double imag, int maxIterations, int limbs) {
    mex::OrbitJob job;
    job.centerX = mex::BigFloat::fromDouble(real, limbs);
    job.centerY = mex::BigFloat::fromDouble(imag, limbs);
    job.maxIterations = maxIterations;
    job.limbCount = limbs;
    return mex::computeReferenceOrbit(job);
}

struct GridResult {
    int compared = 0;
    int stable = 0;
    int mismatches = 0;
    int maxStableEscape = 0;
};

// Samples a grid around the reference and compares both paths. `step` must be a
// power of two, and small enough that reference + k*step stays exact.
GridResult compareGrid(const mex::ReferenceOrbit& orbit, double refX, double refY, double step,
                       int radius, int maxIterations) {
    GridResult result;
    for (int gy = -radius; gy <= radius; ++gy) {
        for (int gx = -radius; gx <= radius; ++gx) {
            const double dcx = static_cast<double>(gx) * step;
            const double dcy = static_cast<double>(gy) * step;
            const int direct = directEscape(refX + dcx, refY + dcy, maxIterations);
            const int perturbed = perturbedEscape(orbit, dcx, dcy, maxIterations);
            ++result.compared;
            if (direct >= kStableEscape) {
                continue;
            }
            ++result.stable;
            result.maxStableEscape = std::max(result.maxStableEscape, direct);
            if (direct != perturbed) {
                ++result.mismatches;
                if (result.mismatches <= 3) {
                    std::printf("  mismatch at (%d,%d): direct %d, perturbed %d\n", gx, gy, direct,
                                perturbed);
                }
            }
        }
    }
    return result;
}

void testOrbitValues() {
    // C = -1 gives the period-2 cycle 0, -1, 0, -1, ...
    const mex::ReferenceOrbit orbit = orbitFromText("-1", "0", 8, 2);
    check(orbit.length == 9, "orbit of C=-1 runs to the cap");
    check(!orbit.escaped, "C=-1 does not escape");
    checkClose(orbit.points[0], 0.0, 0.0, "Z_0 is zero");
    checkClose(orbit.points[2], -1.0, 0.0, "Z_1 == C");
    checkClose(orbit.points[4], 0.0, 0.0, "Z_2 == 0");
    checkClose(orbit.points[6], -1.0, 0.0, "Z_3 == -1");

    // C = 0.5 escapes; the orbit must stop rather than run to the cap.
    const mex::ReferenceOrbit escaping = orbitFromText("0.5", "0", 1000, 2);
    check(escaping.escaped, "C=0.5 escapes");
    check(escaping.length < 1000, "an escaping reference stops early");
    check(escaping.length >= 2, "even a short orbit keeps Z_0 and Z_1");

    // Fractional values have to survive the round trip into double.
    const mex::ReferenceOrbit quarter = orbitFromText("0.25", "0", 4, 2);
    checkClose(quarter.points[2], 0.25, 0.0, "Z_1 of C=0.25");
    checkClose(quarter.points[4], 0.3125, 0.0, "Z_2 of C=0.25 is 0.25^2 + 0.25");
}

void testPerturbationMatchesDirect() {
    // A coarse grid straddling the period-2 bulb: the corners escape in a few
    // iterations, the centre never does, so both loop exits are covered. The
    // deltas here are enormous by perturbation standards, which is exactly what
    // makes it a good test of rebasing -- it has to fire constantly and still
    // land on the right answer.
    const double refX = -0.75;
    const double refY = 0.0;
    const mex::ReferenceOrbit orbit = orbitFromDouble(refX, refY, 4000, 4);
    check(orbit.usable(), "reference orbit is usable");

    const GridResult result = compareGrid(orbit, refX, refY, 0x1p-4, 8, 4000);
    std::printf("  bulb grid: %d points, %d stable, max escape %d\n", result.compared,
                result.stable, result.maxStableEscape);
    check(result.compared == 289, "compared the whole sample grid");
    check(result.stable >= 40, "a good share of the grid escapes before the cap");
    check(result.stable < result.compared, "and a good share does not, so both exits are used");
    check(result.maxStableEscape >= 10, "the sample is not trivially fast-escaping");
    check(result.mismatches == 0, "perturbed escape counts match direct iteration");
}

void testPerturbationInsideStructure() {
    // A second grid in the seahorse valley, at a scale where the structure is
    // fine enough to produce a spread of escape counts.
    const double refX = -0.7436438870371587;
    const double refY = 0.13182590420531197;
    const mex::ReferenceOrbit orbit = orbitFromDouble(refX, refY, 4000, 6);
    check(orbit.usable(), "seahorse reference orbit is usable");

    const GridResult result = compareGrid(orbit, refX, refY, 0x1p-12, 8, 4000);
    std::printf("  seahorse grid: %d points, %d stable, max escape %d\n", result.compared,
                result.stable, result.maxStableEscape);
    check(result.stable >= 10, "the seahorse grid has stable points to compare");
    check(result.mismatches == 0, "perturbation matches direct iteration in the valley");
}

void testRebasingWithTruncatedOrbit() {
    // A reference that escapes almost immediately leaves the shader indexing past
    // the end of the orbit unless rebasing restarts it (design review §10 P2).
    const mex::ReferenceOrbit orbit = orbitFromDouble(0.5, 0.5, 2000, 3);
    check(orbit.escaped, "C=0.5+0.5i escapes");
    check(orbit.length < 20, "the truncated orbit really is short");

    const GridResult result = compareGrid(orbit, 0.5, 0.5, 0x1p-20, 4, 2000);
    check(result.mismatches == 0, "a truncated reference still gives the right escape counts");
    check(result.stable == result.compared, "every point near 0.5+0.5i escapes quickly");

    // The hard case: a pixel that never escapes, iterating against an orbit only
    // a few entries long. Without the "ran out of orbit" rebase this reads past
    // the end; with it, the loop has to reach the cap.
    const mex::ReferenceOrbit shortOrbit = orbitFromDouble(1.5, 0.0, 500, 3);
    check(shortOrbit.escaped, "C=1.5 escapes");
    check(shortOrbit.length <= 6, "C=1.5 escapes in a handful of iterations");
    const int capped = perturbedEscape(shortOrbit, -2.25, 0.0, 500);  // c = -0.75, interior
    check(capped == 500, "an interior pixel reaches the cap against a short orbit");
    check(directEscape(-0.75, 0.0, 500) == 500, "c = -0.75 really is interior");
}

// Runs the delta recurrence for a fixed number of steps and returns |delta|,
// with no early exit. Used to show that a tiny dc actually propagates instead of
// being flushed away.
double deltaAfter(const mex::ReferenceOrbit& orbit, double dcx, double dcy, int iterations) {
    double dx = 0.0;
    double dy = 0.0;
    int reference = 0;

    for (int n = 0; n < iterations; ++n) {
        const double zx = orbit.points[static_cast<size_t>(reference) * 2];
        const double zy = orbit.points[static_cast<size_t>(reference) * 2 + 1];

        const double nextX = 2.0 * (zx * dx - zy * dy) + (dx * dx - dy * dy) + dcx;
        const double nextY = 2.0 * (zx * dy + zy * dx) + 2.0 * dx * dy + dcy;
        dx = nextX;
        dy = nextY;
        ++reference;

        const double fullX = orbit.points[static_cast<size_t>(reference) * 2] + dx;
        const double fullY = orbit.points[static_cast<size_t>(reference) * 2 + 1] + dy;
        const double magnitudeSquared = fullX * fullX + fullY * fullY;
        const double deltaSquared = dx * dx + dy * dy;
        if (magnitudeSquared < deltaSquared || reference >= orbit.length - 1) {
            dx = fullX;
            dy = fullY;
            reference = 0;
        }
    }
    return std::sqrt(dx * dx + dy * dy);
}

void testDeepZoomDeltas() {
    // The claim perturbation makes: an offset far below anything an absolute
    // double coordinate could address is an ordinary double as a delta, and it
    // still influences the iteration. If it were being flushed to zero, pixels
    // one view-width apart would compute identically -- which is precisely the
    // failure the direct path shows past about 1e13.
    const mex::ReferenceOrbit orbit =
        orbitFromText("-0.743643887037158704752191506114774",
                      "0.131825904205311970493132056385139", 4000, 8);
    check(orbit.usable(), "deep reference orbit is usable");
    check(orbit.limbCount == 8, "deep orbit keeps the requested precision");

    // A view at 1e100 magnification is about 1e-100 across, so these are two
    // pixels of such a view.
    const double a = deltaAfter(orbit, 1.0e-100, 0.0, 500);
    const double b = deltaAfter(orbit, 2.0e-100, 0.0, 500);
    std::printf("  1e-100 pixels: |delta| %.6e vs %.6e\n", a, b);
    check(a > 0.0, "a 1e-100 offset survives 500 iterations");
    check(a != b, "two pixels 1e-100 apart do not collapse onto the same value");

    // How deep the delta actually reaches. Not the 1e-308 the exponent range
    // suggests: 2*Z_n*delta_n underflows whenever the reference orbit passes
    // near zero, which is exactly what a deep-zoom reference does, so the floor
    // arrives earlier and depends on the location and the iteration count.
    // Rescaled deltas or an extended exponent would push it back out; both are
    // out of scope for v1.
    int deepest = 0;
    for (int exponent = 20; exponent <= 300; exponent += 10) {
        const double scale = std::pow(10.0, -exponent);
        const double one = deltaAfter(orbit, scale, 0.0, 500);
        const double two = deltaAfter(orbit, 2.0 * scale, 0.0, 500);
        if (one <= 0.0 || one == two) {
            break;
        }
        deepest = exponent;
    }
    std::printf("  deltas stay distinct down to 1e-%d (500 iterations)\n", deepest);
    check(deepest >= 100, "the delta path reaches at least 1e-100, the design target");

    // Escape counts do vary once the offsets are large enough to cross real
    // structure, which confirms the grid above was not merely uniform.
    std::vector<int> counts;
    for (int gx = -8; gx <= 8; ++gx) {
        counts.push_back(perturbedEscape(orbit, static_cast<double>(gx) * 1e-4, 0.0, 4000));
    }
    const int lowest = *std::min_element(counts.begin(), counts.end());
    const int highest = *std::max_element(counts.begin(), counts.end());
    std::printf("  1e-4 offsets: escape counts %d..%d\n", lowest, highest);
    check(highest > lowest, "escape counts vary across the sampled offsets");
}

// Samples what a real view at `magnification` would send to the shader: dc
// spanning the half-width of a 1056x777 window, against a reference of the
// precision the viewport would have asked for.
//
// The iteration caps below are not arbitrary. Perturbation removes the precision
// ceiling, but the depth a location can be *seen* at is then set by how long its
// orbit takes to separate: this reference needs a few thousand iterations at
// 1e13 and tens of thousands at 1e30. Render it with the old default of 512 and
// every pixel hits the cap, which is a flat black frame, not a bug.
void testViewScaleHasStructure(double magnification, int limbs, int maxIterations, int radius) {
    const mex::ReferenceOrbit orbit =
        orbitFromText("-0.743643887037158704752191506114774",
                      "0.131825904205311970493132056385139", maxIterations, limbs);
    check(orbit.usable(), "view-scale reference orbit is usable");

    const double unit = 2.5 / (magnification * 777.0);
    const double halfWidth = 528.0 * unit;

    int lowest = maxIterations;
    int highest = 0;
    for (int gy = -radius; gy <= radius; ++gy) {
        for (int gx = -radius; gx <= radius; ++gx) {
            const double dcx = static_cast<double>(gx) * halfWidth / radius;
            const double dcy = static_cast<double>(gy) * halfWidth / radius;
            const int escape = perturbedEscape(orbit, dcx, dcy, maxIterations);
            lowest = std::min(lowest, escape);
            highest = std::max(highest, escape);
        }
    }
    std::printf("  view %.0e (%d limbs, %d iterations): escape counts %d..%d\n", magnification,
                limbs, maxIterations, lowest, highest);
    check(highest > lowest,
          "a view at this depth resolves structure rather than one flat colour");
}

}  // namespace

int main() {
    testOrbitValues();
    testPerturbationMatchesDirect();
    testPerturbationInsideStructure();
    testRebasingWithTruncatedOrbit();
    testDeepZoomDeltas();
    // The reference is quoted to 33 digits, so it names a point only down to
    // about 1e33. Past that the trailing digits are zeros rather than a real
    // location, and the view lands somewhere featureless however long it
    // iterates -- a deeper test needs a centre quoted to matching precision.
    // testDeepZoomDeltas covers the arithmetic below that depth.
    testViewScaleHasStructure(1e7, 3, 1000, 4);
    testViewScaleHasStructure(1e13, 3, 20000, 4);
    testViewScaleHasStructure(1e30, 4, 100000, 4);

    std::printf("%d checks, %d failure(s)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
