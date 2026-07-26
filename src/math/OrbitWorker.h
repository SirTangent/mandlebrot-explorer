#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

#include "math/ReferenceOrbit.h"

namespace mex {

// Runs reference-orbit computation off the message pump -- the one CPU task long
// enough to stall it (design §9). Exactly one job at a time; submitting a new
// one abandons whatever is running, because a pan or zoom has already made it
// stale.
//
// `onComplete` fires on the worker thread and must do nothing but wake the main
// thread, which then calls take(). Keeping it that narrow is what lets every
// piece of application state stay single-threaded.
class OrbitWorker {
public:
    explicit OrbitWorker(std::function<void()> onComplete);
    ~OrbitWorker();

    OrbitWorker(const OrbitWorker&) = delete;
    OrbitWorker& operator=(const OrbitWorker&) = delete;

    void submit(OrbitJob job);

    // Moves a finished orbit out. False when nothing is waiting.
    bool take(ReferenceOrbit& out);

    bool busy() const;

private:
    void threadMain(std::stop_token stop);

    std::function<void()> onComplete_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<OrbitJob> pending_;
    std::optional<ReferenceOrbit> result_;
    bool running_ = false;

    // Declared last so the thread starts only once the rest is initialised, and
    // is joined first on destruction.
    std::jthread thread_;
};

}  // namespace mex
