#include "Texture.hpp"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <cstdio>
#include <string>
#include <utility>

namespace hackathon {

Texture::~Texture() {
    destroy();
}

Texture::Texture(Texture&& other) noexcept
    : texture_(std::exchange(other.texture_, nullptr)),
      width_(std::exchange(other.width_, 0.0f)),
      height_(std::exchange(other.height_, 0.0f)) {}

Texture& Texture::operator=(Texture&& other) noexcept {
    if (this != &other) {
        destroy();
        texture_ = std::exchange(other.texture_, nullptr);
        width_ = std::exchange(other.width_, 0.0f);
        height_ = std::exchange(other.height_, 0.0f);
    }
    return *this;
}

bool Texture::load(SDL_Renderer* renderer, const std::filesystem::path& path) {
    if (renderer == nullptr) {
        std::fprintf(stderr, "Texture::load requires a valid renderer\n");
        return false;
    }

    destroy();

    const std::u8string utf8Path = path.u8string();
    const std::string pathString(reinterpret_cast<const char*>(utf8Path.c_str()),
                                 utf8Path.size());
    texture_ = IMG_LoadTexture(renderer, pathString.c_str());
    if (texture_ == nullptr) {
        std::fprintf(stderr, "IMG_LoadTexture failed for '%s': %s\n",
                     pathString.c_str(), SDL_GetError());
        return false;
    }

    if (!SDL_GetTextureSize(texture_, &width_, &height_)) {
        std::fprintf(stderr, "SDL_GetTextureSize failed for '%s': %s\n",
                     pathString.c_str(), SDL_GetError());
        destroy();
        return false;
    }

    if (!SDL_SetTextureBlendMode(texture_, SDL_BLENDMODE_BLEND)) {
        std::fprintf(stderr, "Warning: SDL_SetTextureBlendMode failed for '%s': %s\n",
                     pathString.c_str(), SDL_GetError());
    }

    return true;
}

bool Texture::loadFromSurface(SDL_Renderer* renderer, SDL_Surface* surface) {
    if (renderer == nullptr || surface == nullptr) {
        std::fprintf(stderr, "Texture::loadFromSurface requires valid inputs\n");
        return false;
    }

    destroy();

    texture_ = SDL_CreateTextureFromSurface(renderer, surface);
    if (texture_ == nullptr) {
        std::fprintf(stderr, "SDL_CreateTextureFromSurface failed: %s\n", SDL_GetError());
        return false;
    }

    if (!SDL_GetTextureSize(texture_, &width_, &height_)) {
        std::fprintf(stderr, "SDL_GetTextureSize failed: %s\n", SDL_GetError());
        destroy();
        return false;
    }

    if (!SDL_SetTextureBlendMode(texture_, SDL_BLENDMODE_BLEND)) {
        std::fprintf(stderr, "Warning: SDL_SetTextureBlendMode failed: %s\n", SDL_GetError());
    }

    return true;
}

void Texture::destroy() {
    if (texture_ != nullptr) {
        SDL_DestroyTexture(texture_);
        texture_ = nullptr;
    }
    width_ = 0.0f;
    height_ = 0.0f;
}

bool Texture::setBlendMode(SDL_BlendMode blendMode) const {
    if (texture_ == nullptr) {
        return false;
    }
    return SDL_SetTextureBlendMode(texture_, blendMode);
}

bool Texture::setColorMod(std::uint8_t r, std::uint8_t g, std::uint8_t b) const {
    if (texture_ == nullptr) {
        return false;
    }
    return SDL_SetTextureColorMod(texture_, r, g, b);
}

bool Texture::setAlphaMod(std::uint8_t a) const {
    if (texture_ == nullptr) {
        return false;
    }
    return SDL_SetTextureAlphaMod(texture_, a);
}

bool Texture::render(SDL_Renderer* renderer, const SDL_FRect& destination) const {
    if (renderer == nullptr || texture_ == nullptr) {
        return false;
    }
    return SDL_RenderTexture(renderer, texture_, nullptr, &destination);
}

bool Texture::render(SDL_Renderer* renderer,
                     const SDL_FRect& source,
                     const SDL_FRect& destination) const {
    if (renderer == nullptr || texture_ == nullptr) {
        return false;
    }
    return SDL_RenderTexture(renderer, texture_, &source, &destination);
}

bool Texture::render(SDL_Renderer* renderer, float x, float y) const {
    const SDL_FRect destination{x, y, width_, height_};
    return render(renderer, destination);
}

bool Texture::renderRotated(SDL_Renderer* renderer,
                            const SDL_FRect& destination,
                            double angleDegrees,
                            const SDL_FPoint* center,
                            SDL_FlipMode flip) const {
    if (renderer == nullptr || texture_ == nullptr) {
        return false;
    }
    return SDL_RenderTextureRotated(
        renderer, texture_, nullptr, &destination, angleDegrees, center, flip);
}

} // namespace hackathon
