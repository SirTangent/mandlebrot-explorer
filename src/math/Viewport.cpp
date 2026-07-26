#include "math/Viewport.h"

#include <algorithm>
#include <cmath>

namespace mex {

Viewport::Viewport() {
    reset();
}

void Viewport::reset() {
    centerX_ = BigFloat::fromDouble(-0.75, BigFloat::kMinLimbs);
    centerY_ = BigFloat::fromDouble(0.0, BigFloat::kMinLimbs);
    log2HalfHeight_ = std::log2(kDefaultHalfHeight);
    maxIterations_ = 512;
    ++generation_;
}

void Viewport::setPixelSize(uint32_t width, uint32_t height) {
    width_ = std::max(width, 1u);
    height_ = std::max(height, 1u);
    ++generation_;
}

double Viewport::unitsPerPixel() const {
    return std::exp2(log2HalfHeight_ + 1.0) / static_cast<double>(height_);
}

double Viewport::magnification() const {
    return std::exp2(std::log2(kDefaultHalfHeight) - log2HalfHeight_);
}

int Viewport::requiredPrecisionBits() const {
    const double bits = std::max(0.0, -std::log2(unitsPerPixel()));
    return static_cast<int>(std::ceil(bits)) + 64;
}

int Viewport::requiredDecimalDigits() const {
    const double bits = std::max(0.0, -std::log2(unitsPerPixel()));
    // log2(10); plus a few digits so the printed value round-trips back to the
    // same pixel rather than its neighbour.
    return static_cast<int>(std::ceil(bits / 3.321928094887362)) + 4;
}

int Viewport::requiredLimbs() const {
    // One limb for the integer part, the rest for fraction.
    return 1 + (requiredPrecisionBits() + BigFloat::kBitsPerLimb - 1) / BigFloat::kBitsPerLimb;
}

void Viewport::ensurePrecision() {
    const int limbs = std::max(requiredLimbs(), BigFloat::kMinLimbs);
    if (centerX_.limbCount() < limbs) {
        centerX_.setLimbCount(limbs);
    }
    if (centerY_.limbCount() < limbs) {
        centerY_.setLimbCount(limbs);
    }
}

void Viewport::shiftCenter(double deltaReal, double deltaImag) {
    ensurePrecision();
    if (deltaReal != 0.0) {
        centerX_ += BigFloat::fromDouble(deltaReal, centerX_.limbCount());
    }
    if (deltaImag != 0.0) {
        centerY_ += BigFloat::fromDouble(deltaImag, centerY_.limbCount());
    }
}

void Viewport::panByPixels(double deltaX, double deltaY) {
    if (deltaX == 0.0 && deltaY == 0.0) {
        return;
    }
    const double unit = unitsPerPixel();
    // Content follows the cursor, so the view moves the opposite way in real and
    // the same way in imaginary (screen y grows downward).
    shiftCenter(-deltaX * unit, deltaY * unit);
    ++generation_;
}

void Viewport::zoomAtPixel(double pixelX, double pixelY, double steps) {
    if (steps == 0.0) {
        return;
    }
    const double unit = unitsPerPixel();
    const double offsetReal = (pixelX - static_cast<double>(width_) * 0.5 + 0.5) * unit;
    const double offsetImag = -(pixelY - static_cast<double>(height_) * 0.5 + 0.5) * unit;

    const double newLog2HalfHeight = log2HalfHeight_ - steps * kLog2ZoomPerStep;
    const double factor = std::exp2(newLog2HalfHeight - log2HalfHeight_);

    // Hold the complex point under the cursor still while the scale changes.
    log2HalfHeight_ = newLog2HalfHeight;
    shiftCenter(offsetReal * (1.0 - factor), offsetImag * (1.0 - factor));
    ++generation_;
}

void Viewport::setCenter(std::string_view realText, std::string_view imagText) {
    const int limbs = std::max(requiredLimbs(), BigFloat::kMinLimbs);
    centerX_ = BigFloat::fromString(realText, limbs);
    centerY_ = BigFloat::fromString(imagText, limbs);
    ++generation_;
}

void Viewport::setMagnification(double magnification) {
    if (magnification <= 0.0) {
        return;
    }
    log2HalfHeight_ = std::log2(kDefaultHalfHeight) - std::log2(magnification);
    ensurePrecision();
    ++generation_;
}

void Viewport::setMaxIterations(int iterations) {
    maxIterations_ = std::clamp(iterations, 32, 1000000);
    ++generation_;
}

}  // namespace mex
