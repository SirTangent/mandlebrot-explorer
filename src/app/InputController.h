#pragma once

#include <functional>

#include "math/Viewport.h"

namespace mex {

// Turns mouse gestures into viewport changes. Pure logic: takes client-space
// pixel coordinates and knows nothing about HWNDs.
class InputController {
public:
    void attach(Viewport* viewport, std::function<void()> onViewportChanged);

    void onMouseDown(int x, int y);
    void onMouseMove(int x, int y);
    void onMouseUp();
    void onWheel(int x, int y, int wheelDelta);

    bool isInteracting() const { return dragging_; }

private:
    void notifyChanged();

    Viewport* viewport_ = nullptr;
    std::function<void()> onViewportChanged_;
    bool dragging_ = false;
    int lastX_ = 0;
    int lastY_ = 0;
};

}  // namespace mex
