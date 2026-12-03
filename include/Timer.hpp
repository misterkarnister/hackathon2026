#pragma once

#include <cstdint>

namespace hackathon {

class Timer {
public:
    Timer();

    void start();
    void stop();
    void pause();
    void unpause();
    void reset();

    double beginFrame();
    [[nodiscard]] double deltaSeconds() const { return deltaSeconds_; }
    [[nodiscard]] double fps() const { return fps_; }
    [[nodiscard]] double elapsedSeconds() const;
    [[nodiscard]] double elapsedMilliseconds() const;
    [[nodiscard]] bool isRunning() const { return running_; }
    [[nodiscard]] bool isPaused() const { return paused_; }

private:
    std::uint64_t frequency_ = 0;
    std::uint64_t startTicks_ = 0;
    std::uint64_t pausedTicks_ = 0;
    std::uint64_t lastFrameTicks_ = 0;
    double deltaSeconds_ = 0.0;
    double fps_ = 0.0;
    bool running_ = false;
    bool paused_ = false;
};

}
