// Unit tests for the hand-rolled arbitrary-precision type and the viewport math
// built on it (design §8). No test framework: bare-bones dependencies.

#include <cmath>
#include <cstdio>
#include <string>

#include "math/BigFloat.h"
#include "math/Viewport.h"

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool condition, const std::string& what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

void checkClose(double actual, double expected, double tolerance, const std::string& what) {
    ++g_checks;
    if (!(std::abs(actual - expected) <= tolerance)) {
        ++g_failures;
        std::printf("FAIL: %s (got %.20g, expected %.20g)\n", what.c_str(), actual, expected);
    }
}

using mex::BigFloat;

void testRoundTrip() {
    const double values[] = {0.0, 1.0, -1.0, 0.5, -0.25, 2.0, -0.75, 1.0 / 3.0, 3.14159265358979};
    for (double value : values) {
        const BigFloat big = BigFloat::fromDouble(value, 4);
        checkClose(big.toDouble(), value, 1e-15, "fromDouble/toDouble round trip");
    }
}

void testArithmetic() {
    const BigFloat a = BigFloat::fromDouble(0.75, 4);
    const BigFloat b = BigFloat::fromDouble(0.5, 4);

    checkClose((a + b).toDouble(), 1.25, 1e-18, "0.75 + 0.5");
    checkClose((a - b).toDouble(), 0.25, 1e-18, "0.75 - 0.5");
    checkClose((b - a).toDouble(), -0.25, 1e-18, "0.5 - 0.75");
    checkClose((a * b).toDouble(), 0.375, 1e-18, "0.75 * 0.5");

    const BigFloat negative = BigFloat::fromDouble(-1.5, 4);
    checkClose((negative * b).toDouble(), -0.75, 1e-18, "-1.5 * 0.5");
    checkClose((negative * negative).toDouble(), 2.25, 1e-18, "-1.5 squared");
    check((a - a).isZero(), "x - x is zero");
    check((a * BigFloat::fromDouble(0.0, 4)).isZero(), "x * 0 is zero");
}

void testExactness() {
    // Values that are exact in binary must stay exact through many operations.
    BigFloat accumulator = BigFloat::fromDouble(0.0, 6);
    const BigFloat eighth = BigFloat::fromDouble(0.125, 6);
    for (int i = 0; i < 1000; ++i) {
        accumulator += eighth;
    }
    checkClose(accumulator.toDouble(), 125.0, 0.0, "1000 exact additions of 0.125");

    for (int i = 0; i < 1000; ++i) {
        accumulator -= eighth;
    }
    check(accumulator.isZero(), "additions fully reversed by subtractions");
}

void testComparison() {
    const BigFloat a = BigFloat::fromDouble(0.5, 4);
    const BigFloat b = BigFloat::fromDouble(0.25, 4);
    const BigFloat negativeA = -a;

    check(a > b, "0.5 > 0.25");
    check(b < a, "0.25 < 0.5");
    check(negativeA < b, "-0.5 < 0.25");
    check(negativeA < BigFloat::fromDouble(0.0, 4), "-0.5 < 0");
    check(a.compare(BigFloat::fromDouble(0.5, 8)) == 0, "equal across differing precisions");
}

void testPrecisionChange() {
    BigFloat value = BigFloat::fromDouble(-0.75, 2);
    value.setLimbCount(8);
    checkClose(value.toDouble(), -0.75, 0.0, "value survives precision growth");
    check(value.limbCount() == 8, "limb count grew");

    value.setLimbCount(3);
    checkClose(value.toDouble(), -0.75, 0.0, "value survives precision shrink");
}

void testDecimalStrings() {
    const BigFloat value = BigFloat::fromString("-0.743643887037158704752191506114774", 8);
    checkClose(value.toDouble(), -0.743643887037158704752191506114774, 1e-16,
               "parse deep-zoom coordinate");

    const std::string printed = value.toString(33);
    check(printed.rfind("-0.743643887037158704752191506114774", 0) == 0,
          "round trip prints the same 33 digits, got " + printed);

    // Beyond what a double can hold: the extra digits must survive.
    const std::string longDigits =
        "0."
        "12345678901234567890123456789012345678901234567890"
        "12345678901234567890123456789012345678901234567890";
    const BigFloat wide = BigFloat::fromString(longDigits, 12);
    const std::string back = wide.toString(100);
    check(back == longDigits, "100-digit fraction round trips exactly, got " + back);

    checkClose(BigFloat::fromString("1.5e2", 4).toDouble(), 150.0, 1e-12, "e-notation positive");
    checkClose(BigFloat::fromString("2.5e-2", 6).toDouble(), 0.025, 1e-15, "e-notation negative");
    checkClose(BigFloat::fromString("42", 4).toDouble(), 42.0, 0.0, "integer only");
    check(BigFloat::fromString("", 4).isZero(), "empty string is zero");
}

void testDeepPrecision() {
    // Add a value far below double resolution and confirm it is not swallowed.
    const int limbs = 8;  // 448 fractional bits
    BigFloat center = BigFloat::fromString("-0.5", limbs);
    const BigFloat tiny = BigFloat::fromString("1e-60", limbs);

    center += tiny;
    const std::string text = center.toString(70);
    check(text.rfind("-0.4999999999999999999999999999999999999999999999999999999999", 0) == 0,
          "1e-60 changes the 60th digit, got " + text);

    center -= tiny;
    checkClose(center.toDouble(), -0.5, 0.0, "tiny offset reverses exactly");
}

void testViewport() {
    mex::Viewport viewport;
    viewport.setPixelSize(1000, 800);

    checkClose(viewport.magnification(), 1.0, 1e-12, "default magnification is 1");
    checkClose(viewport.centerX().toDouble(), -0.75, 1e-15, "default centre real");

    // Pixel centres sit at half-integers, so the exact middle of a 1000x800 view
    // falls between pixels 499 and 500. Zooming there must not move the centre.
    const double centreX = 1000.0 * 0.5 - 0.5;
    const double centreY = 800.0 * 0.5 - 0.5;
    viewport.zoomAtPixel(centreX, centreY, 1.0);
    checkClose(viewport.centerX().toDouble(), -0.75, 1e-15, "centre-pixel zoom holds real");
    checkClose(viewport.centerY().toDouble(), 0.0, 1e-15, "centre-pixel zoom holds imag");
    checkClose(viewport.magnification(), std::exp2(mex::Viewport::kLog2ZoomPerStep), 1e-12,
               "one zoom step");

    // Zooming on an off-centre pixel keeps the complex point under it fixed.
    viewport.reset();
    viewport.setPixelSize(1000, 800);
    const double targetPixelX = 700.0;
    const double targetPixelY = 300.0;
    const double unitBefore = viewport.unitsPerPixel();
    const double pointReal =
        viewport.centerX().toDouble() + (targetPixelX - 500.0 + 0.5) * unitBefore;
    const double pointImag =
        viewport.centerY().toDouble() - (targetPixelY - 400.0 + 0.5) * unitBefore;

    viewport.zoomAtPixel(targetPixelX, targetPixelY, 4.0);

    const double unitAfter = viewport.unitsPerPixel();
    const double realAfter =
        viewport.centerX().toDouble() + (targetPixelX - 500.0 + 0.5) * unitAfter;
    const double imagAfter =
        viewport.centerY().toDouble() - (targetPixelY - 400.0 + 0.5) * unitAfter;
    checkClose(realAfter, pointReal, 1e-14, "zoom anchor holds real");
    checkClose(imagAfter, pointImag, 1e-14, "zoom anchor holds imaginary");

    // Panning must be reversible.
    viewport.reset();
    viewport.setPixelSize(1000, 800);
    const double beforePan = viewport.centerX().toDouble();
    viewport.panByPixels(120.0, -45.0);
    viewport.panByPixels(-120.0, 45.0);
    checkClose(viewport.centerX().toDouble(), beforePan, 1e-18, "pan round trip");
    checkClose(viewport.centerY().toDouble(), 0.0, 1e-18, "pan round trip imaginary");
}

void testPrecisionGrowth() {
    mex::Viewport viewport;
    viewport.setPixelSize(1000, 800);

    const int limbsAtStart = viewport.requiredLimbs();
    viewport.setMagnification(1e30);
    const int limbsDeep = viewport.requiredLimbs();
    check(limbsDeep > limbsAtStart, "precision requirement grows with magnification");

    // At 1e30 magnification the centre must still resolve a single pixel.
    viewport.setCenter("-0.743643887037158704752191506114774",
                       "0.131825904205311970493132056385139");
    const double unit = viewport.unitsPerPixel();
    mex::BigFloat centre = viewport.centerX();
    const mex::BigFloat onePixel = mex::BigFloat::fromDouble(unit, centre.limbCount());
    const mex::BigFloat moved = centre + onePixel;
    check(moved.compare(centre) != 0, "one pixel is representable at 1e30 magnification");
}

}  // namespace

int main() {
    testRoundTrip();
    testArithmetic();
    testExactness();
    testComparison();
    testPrecisionChange();
    testDecimalStrings();
    testDeepPrecision();
    testViewport();
    testPrecisionGrowth();

    std::printf("%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
