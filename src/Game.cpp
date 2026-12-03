#include "Game.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>

namespace hackathon {

namespace {
constexpr const char* kPlaceholderTexture = "placeholder";
constexpr float kTextureMargin = 0.85f;
}

Game::~Game() {
    shutdown();
}

bool Game::init(const char* title, int width, int height) {
    if (window_ != nullptr || renderer_ != nullptr) {
        std::fprintf(stderr, "Game::init called twice\n");
        return false;
    }

    if (!sdl_.init()) {
        return false;
    }

    window_ = SDL_CreateWindow(title, width, height,
                               SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (window_ == nullptr) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        shutdown();
        return false;
    }

    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (renderer_ == nullptr) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        shutdown();
        return false;
    }

    if (!SDL_SetRenderVSync(renderer_, 1)) {
        std::fprintf(stderr, "Warning: SDL_SetRenderVSync failed: %s\n", SDL_GetError());
    }

    if (!assets_.init(renderer_)) {
        shutdown();
        return false;
    }

    if (!assets_.loadAll()) {
        shutdown();
        return false;
    }

    timer_.start();
    running_ = true;
    return true;
}

void Game::run() {
    while (running_) {
        const double deltaSeconds = timer_.beginFrame();
        pollEvents();
        if (!running_) {
            break;
        }
        update(deltaSeconds);
        render();
    }
}

void Game::shutdown() {
    running_ = false;
    timer_.stop();
    assets_.shutdown();

    if (renderer_ != nullptr) {
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }

    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }

    sdl_.shutdown();
}

void Game::pollEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        handleEvent(event);
    }
}

void Game::handleEvent(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            running_ = false;
            break;
        case SDL_EVENT_KEY_DOWN:
            if (event.key.key == SDLK_ESCAPE) {
                running_ = false;
            }
            break;
        default:
            break;
    }
}

void Game::update(double deltaSeconds) {
    (void)deltaSeconds;
}

void Game::render() {
    SDL_SetRenderDrawColor(renderer_, 24, 28, 38, 255);
    SDL_RenderClear(renderer_);

    const Texture* texture = assets_.getTexture(kPlaceholderTexture);
    if (texture != nullptr && texture->valid() && texture->width() > 0.0f &&
        texture->height() > 0.0f) {
        int outputWidth = 0;
        int outputHeight = 0;
        if (SDL_GetRenderOutputSize(renderer_, &outputWidth, &outputHeight)) {
            const float maxWidth =
                static_cast<float>(outputWidth) * kTextureMargin;
            const float maxHeight =
                static_cast<float>(outputHeight) * kTextureMargin;
            const float scale = std::min(maxWidth / texture->width(),
                                         maxHeight / texture->height());
            const float destinationWidth = texture->width() * scale;
            const float destinationHeight = texture->height() * scale;
            const SDL_FRect destination{
                (static_cast<float>(outputWidth) - destinationWidth) * 0.5f,
                (static_cast<float>(outputHeight) - destinationHeight) * 0.5f,
                destinationWidth,
                destinationHeight,
            };
            texture->render(renderer_, destination);
        }
    }

    SDL_RenderPresent(renderer_);
}

}
