#include "Timer.hpp"

#include <SDL3/SDL_timer.h>

#include <algorithm>

namespace hackathon {

namespace {
constexpr double kMaxDeltaSeconds = 0.25;
}

Timer::Timer()
    : frequency_(SDL_GetPerformanceFrequency()) {
    if (frequency_ == 0) {
        frequency_ = 1;
    }
}

void Timer::start() {
    startTicks_ = SDL_GetPerformanceCounter();
    lastFrameTicks_ = startTicks_;
    pausedTicks_ = 0;
    deltaSeconds_ = 0.0;
    fps_ = 0.0;
    running_ = true;
    paused_ = false;
}

void Timer::stop() {
    running_ = false;
    paused_ = false;
}

void Timer::pause() {
    if (running_ && !paused_) {
        pausedTicks_ = SDL_GetPerformanceCounter();
        paused_ = true;
    }
}

void Timer::unpause() {
    if (running_ && paused_) {
        const std::uint64_t now = SDL_GetPerformanceCounter();
        startTicks_ += now - pausedTicks_;
        lastFrameTicks_ = now;
        paused_ = false;
    }
}

void Timer::reset() {
    start();
}

double Timer::beginFrame() {
    const std::uint64_t now = SDL_GetPerformanceCounter();

    if (lastFrameTicks_ == 0 || now <= lastFrameTicks_) {
        lastFrameTicks_ = now;
        deltaSeconds_ = 0.0;
        return deltaSeconds_;
    }

    const double rawDelta =
        static_cast<double>(now - lastFrameTicks_) / static_cast<double>(frequency_);
    lastFrameTicks_ = now;

    if (rawDelta > 0.0) {
        const double instantFps = 1.0 / rawDelta;
        fps_ = fps_ <= 0.0 ? instantFps : (fps_ * 0.9 + instantFps * 0.1);
    }

    deltaSeconds_ = std::min(rawDelta, kMaxDeltaSeconds);
    return deltaSeconds_;
}

double Timer::elapsedSeconds() const {
    if (!running_) {
        return 0.0;
    }

    const std::uint64_t end = paused_ ? pausedTicks_ : SDL_GetPerformanceCounter();
    if (end <= startTicks_) {
        return 0.0;
    }

    return static_cast<double>(end - startTicks_) / static_cast<double>(frequency_);
}

double Timer::elapsedMilliseconds() const {
    return elapsedSeconds() * 1000.0;
}

}
