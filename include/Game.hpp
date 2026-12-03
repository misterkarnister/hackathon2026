#pragma once

#include "AssetManager.hpp"
#include "SdlContext.hpp"
#include "Timer.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_video.h>

namespace hackathon {

class Game {
public:
    Game() = default;
    ~Game();

    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    bool init(const char* title, int width, int height);
    void run();
    void shutdown();

private:
    void pollEvents();
    void handleEvent(const SDL_Event& event);
    void update(double deltaSeconds);
    void render();

    SdlContext sdl_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    AssetManager assets_;
    Timer timer_;
    bool running_ = false;
};

}
