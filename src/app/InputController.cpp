#include "app/InputController.h"

namespace mex {
namespace {

// One notch of a standard wheel.
constexpr double kWheelDetent = 120.0;

}  // namespace

void InputController::attach(Viewport* viewport, std::function<void()> onViewportChanged) {
    viewport_ = viewport;
    onViewportChanged_ = std::move(onViewportChanged);
}

void InputController::notifyChanged() {
    if (onViewportChanged_) {
        onViewportChanged_();
    }
}

void InputController::onMouseDown(int x, int y) {
    dragging_ = true;
    lastX_ = x;
    lastY_ = y;
}

void InputController::onMouseMove(int x, int y) {
    if (!dragging_ || !viewport_) {
        return;
    }
    const int deltaX = x - lastX_;
    const int deltaY = y - lastY_;
    lastX_ = x;
    lastY_ = y;
    if (deltaX == 0 && deltaY == 0) {
        return;
    }
    viewport_->panByPixels(static_cast<double>(deltaX), static_cast<double>(deltaY));
    notifyChanged();
}

void InputController::onMouseUp() {
    dragging_ = false;
}

void InputController::onWheel(int x, int y, int wheelDelta) {
    if (!viewport_ || wheelDelta == 0) {
        return;
    }
    const double steps = static_cast<double>(wheelDelta) / kWheelDetent;
    viewport_->zoomAtPixel(static_cast<double>(x), static_cast<double>(y), steps);
    notifyChanged();
}

}  // namespace mex
