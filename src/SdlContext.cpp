#include "SdlContext.hpp"

#include <SDL3/SDL.h>
#include <SDL3_mixer/SDL_mixer.h>
#include <SDL3_net/SDL_net.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <cstdio>

namespace hackathon {

SdlContext::~SdlContext() {
    shutdown();
}

bool SdlContext::init() {
    if (sdlInitialized_ || ttfInitialized_ || mixerInitialized_ || netInitialized_) {
        std::fprintf(stderr, "SdlContext::init called twice\n");
        return false;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    sdlInitialized_ = true;

    if (!TTF_Init()) {
        std::fprintf(stderr, "TTF_Init failed: %s\n", SDL_GetError());
        shutdown();
        return false;
    }
    ttfInitialized_ = true;

    if (!MIX_Init()) {
        std::fprintf(stderr, "MIX_Init failed: %s\n", SDL_GetError());
        shutdown();
        return false;
    }
    mixerInitialized_ = true;

    if (!NET_Init()) {
        std::fprintf(stderr, "NET_Init failed: %s\n", SDL_GetError());
        shutdown();
        return false;
    }
    netInitialized_ = true;

    return true;
}

void SdlContext::shutdown() {
    if (netInitialized_) {
        NET_Quit();
        netInitialized_ = false;
    }
    if (mixerInitialized_) {
        MIX_Quit();
        mixerInitialized_ = false;
    }
    if (ttfInitialized_) {
        TTF_Quit();
        ttfInitialized_ = false;
    }
    if (sdlInitialized_) {
        SDL_Quit();
        sdlInitialized_ = false;
    }
}

}
