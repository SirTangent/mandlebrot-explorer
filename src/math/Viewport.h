#pragma once

#include <cstdint>
#include <string>

#include "math/BigFloat.h"

namespace mex {

// The region of the complex plane on screen. The centre is arbitrary precision
// so zooming stays exact far past what a double can address; the scale stays a
// double because only its exponent matters.
class Viewport {
public:
    static constexpr double kDefaultHalfHeight = 1.25;
    static constexpr double kLog2ZoomPerStep = 0.5;  // One wheel notch ~= 1.41x.

    Viewport();

    void setPixelSize(uint32_t width, uint32_t height);
    void reset();

    void panByPixels(double deltaX, double deltaY);
    void zoomAtPixel(double pixelX, double pixelY, double steps);

    void setCenter(std::string_view realText, std::string_view imagText);
    void setMagnification(double magnification);
    void setMaxIterations(int iterations);

    const BigFloat& centerX() const { return centerX_; }
    const BigFloat& centerY() const { return centerY_; }
    int maxIterations() const { return maxIterations_; }
    uint64_t generation() const { return generation_; }

    // Complex-plane units covered by one pixel.
    double unitsPerPixel() const;
    // How far in the view has zoomed relative to the default framing.
    double magnification() const;

    // Fractional bits the centre needs so that one pixel is still resolvable,
    // plus guard bits (design §2).
    int requiredPrecisionBits() const;
    int requiredLimbs() const;

    // Decimal fraction digits needed to name the centre unambiguously at the
    // current scale. Five digits identify a region the size of the whole set at
    // deep zoom, so anything user-visible has to ask (design review §10 P2).
    int requiredDecimalDigits() const;

    std::string centerXString(int fractionDigits) const { return centerX_.toString(fractionDigits); }
    std::string centerYString(int fractionDigits) const { return centerY_.toString(fractionDigits); }

private:
    void ensurePrecision();
    void shiftCenter(double deltaReal, double deltaImag);

    BigFloat centerX_;
    BigFloat centerY_;
    double log2HalfHeight_ = 0.0;
    uint32_t width_ = 1;
    uint32_t height_ = 1;
    int maxIterations_ = 512;
    uint64_t generation_ = 1;
};

}  // namespace mex
