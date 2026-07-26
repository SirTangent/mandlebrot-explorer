#include "math/OrbitWorker.h"

namespace mex {

OrbitWorker::OrbitWorker(std::function<void()> onComplete)
    : onComplete_(std::move(onComplete)) {
    thread_ = std::jthread([this](std::stop_token stop) { threadMain(std::move(stop)); });
}

OrbitWorker::~OrbitWorker() {
    thread_.request_stop();
    wake_.notify_all();
    // ~jthread joins.
}

void OrbitWorker::submit(OrbitJob job) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_ = std::move(job);
    }
    wake_.notify_one();
}

bool OrbitWorker::take(ReferenceOrbit& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!result_) {
        return false;
    }
    out = std::move(*result_);
    result_.reset();
    return true;
}

bool OrbitWorker::busy() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return running_ || pending_.has_value();
}

void OrbitWorker::threadMain(std::stop_token stop) {
    // Without this the thread can sit in wait() through shutdown, because
    // request_stop by itself does not touch the condition variable.
    std::stop_callback wakeOnStop(stop, [this] { wake_.notify_all(); });

    while (!stop.stop_requested()) {
        OrbitJob job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [&] { return stop.stop_requested() || pending_.has_value(); });
            if (stop.stop_requested()) {
                return;
            }
            job = std::move(*pending_);
            pending_.reset();
            running_ = true;
        }

        // A newly submitted job means this one is already stale; abandoning it
        // is what keeps a deep zoom responsive while the user is still moving.
        ReferenceOrbit orbit = computeReferenceOrbit(job, [this, &stop] {
            if (stop.stop_requested()) {
                return true;
            }
            std::lock_guard<std::mutex> lock(mutex_);
            return pending_.has_value();
        });

        bool produced = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            running_ = false;
            if (orbit.usable()) {
                result_ = std::move(orbit);
                produced = true;
            }
        }
        if (produced && onComplete_) {
            onComplete_();
        }
    }
}

}  // namespace mex
