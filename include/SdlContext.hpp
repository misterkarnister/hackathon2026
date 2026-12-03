#pragma once

namespace hackathon {

class SdlContext {
public:
    SdlContext() = default;
    ~SdlContext();

    SdlContext(const SdlContext&) = delete;
    SdlContext& operator=(const SdlContext&) = delete;

    bool init();
    void shutdown();

private:
    bool sdlInitialized_ = false;
    bool ttfInitialized_ = false;
    bool mixerInitialized_ = false;
    bool netInitialized_ = false;
};

}
